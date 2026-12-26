// voice.h - one synth voice: three oscillators, a filter with its own envelope, and a level that follows the string.
// SPDX-License-Identifier: MIT
#pragma once
#include "dsp/math.h"
#include "dsp/svf.h"
#include <cmath>
#include <cstdint>

namespace g2s {

enum Wave { kSaw = 0, kSquare, kPulse, kTriangle, kSine, kSuper, kOrgan, kNoise, kNumWaves };

// Everything the voices need to know about the panel, worked out once per 64-sample slice.
struct VoiceSettings
{
    int   wave[3] = {0, 0, 0};
    float ratio[3] = {1, 1, 1}, gain[3] = {1, 0, 0};
    float width = 0.5f;                                             // pulse width, LFO included
    float pitchMod = 1.0f;                                          // LFO vibrato as a ratio
    float glide = 1.0f, attack = 1.0f, release = 0.1f;              // one-pole amounts per slice
    float dynamics = 0.7f, spread = 0.0f;
    int   filter = 0;                                               // LP24, LP12, BP, HP
    float cutoffSt = 100.0f, reso = 0.2f, envSt = 0.0f, keyTrack = 0.0f;    // cutoff as a MIDI note number
    float envAttack = 1.0f, envDecay = 0.1f;
};

struct SineTable
{
    float t[1025];
    SineTable() { for (int i = 0; i <= 1024; ++i) t[i] = std::sin(6.2831853f * (float)i / 1024.0f); }
    float operator()(float phase) const                             // phase in [0, 1)
    { const float x = phase * 1024.0f; const int i = (int)x & 1023; return t[i] + (t[i + 1] - t[i]) * (x - (float)(int)x); }
};
inline const SineTable& sineTable() { static const SineTable s; return s; }

class SynthVoice
{
public:
    bool  active = false, held = false;
    int   slot = -1;                                                // the tracker voice it follows, or -1
    float level = 0.0f;                                             // the string's level
    float env = 0.0f;                                               // loudness now

    void prepare(float sr) { sr_ = sr; f1_.setSampleRate(sr); f2_.setSampleRate(sr); kill(); }
    void kill() { active = held = false; slot = -1; env = fenv_ = 0.0f; f1_.reset(); f2_.reset(); }

    void start(int trackerSlot, float hz, float lvl, int index)
    {
        const bool wasOff = !active;
        slot = trackerSlot; level = lvl; target_ = hz; pan_ = kPan[index % 6];
        if (wasOff)
        {
            hz_ = hz; env = 0.0f; f1_.reset(); f2_.reset(); seed_ = 0x9e3779b9u * (uint32_t)(index + 1);
            for (int o = 0; o < 3; ++o) for (int k = 0; k < 4; ++k) phase_[o][k] = (float)k * 0.27f;
        }
        active = held = true;
        pick();
    }
    void pick() { rising_ = true; }
    void follow(float hz, float lvl) { target_ = hz; level = lvl; }
    void slideFrom(float hz) { hz_ = hz; }
    void let() { held = false; slot = -1; }
    float hz() const { return target_; }

    // Adds one slice of n (<= 64) samples to l / r.
    void render(const VoiceSettings& s, float* l, float* r, int n)
    {
        if (!active) return;
        hz_ += s.glide * (target_ - hz_);

        // Loudness: between "always full" and "exactly as loud as the string".
        const float want = held ? 0.30f * std::pow(std::min(1.5f, std::max(level, 1.0e-4f) / 0.30f), s.dynamics) : 0.0f;
        const float from = env;
        env += (held ? (want > env ? s.attack : std::max(s.release, 0.05f)) : s.release) * (want - env);
        if (!held && env < 2.0e-5f) { kill(); return; }

        if (rising_) { fenv_ += s.envAttack * (1.05f - fenv_); if (fenv_ >= 1.0f) { fenv_ = 1.0f; rising_ = false; } }
        else fenv_ -= s.envDecay * fenv_;

        const float note = 69.0f + 12.0f * std::log2(std::max(20.0f, hz_) / 440.0f);
        const float cutSt = s.cutoffSt + s.envSt * fenv_ + s.keyTrack * (note - 60.0f);
        const float cut = std::min(18000.0f, std::max(20.0f, 440.0f * std::pow(2.0f, (cutSt - 69.0f) / 12.0f)));
        f1_.set(cut, s.reso);
        const bool steep = s.filter == 0;
        if (steep) f2_.set(cut, 0.25f);

        float mix[64] = {0.0f};
        for (int o = 0; o < 3; ++o)
            if (s.gain[o] > 0.0005f) oscillator(o, s, hz_ * s.ratio[o] * s.pitchMod / sr_, mix, n);

        const float p = pan_ * s.spread, gl = std::sqrt(0.5f * (1.0f - p)), gr = std::sqrt(0.5f * (1.0f + p));
        const float step = (env - from) / (float)n;
        float e = from;
        const mpc::dsp::SVF::Mode mode = s.filter <= 1 ? mpc::dsp::SVF::Mode::Lowpass
                                       : s.filter == 2 ? mpc::dsp::SVF::Mode::Bandpass : mpc::dsp::SVF::Mode::Highpass;
        for (int i = 0; i < n; ++i)
        {
            e += step;
            float x = f1_.process(mpc::dsp::softClip(mix[i] * e), mode);
            if (steep) x = f2_.process(x, mpc::dsp::SVF::Mode::Lowpass);
            l[i] += x * gl; r[i] += x * gr;
        }
    }

private:
    static float blep(float t, float dt)
    {
        if (t < dt) { t /= dt; return t + t - t * t - 1.0f; }
        if (t > 1.0f - dt) { t = (t - 1.0f) / dt; return t * t + t + t + 1.0f; }
        return 0.0f;
    }

    void oscillator(int o, const VoiceSettings& s, float dt, float* out, int n)
    {
        const float g = s.gain[o];
        while (dt > 0.42f) dt *= 0.5f;
        float ph = phase_[o][0];
        const SineTable& sine = sineTable();
        switch (s.wave[o])
        {
            case kSaw:
                for (int i = 0; i < n; ++i) { out[i] += g * (2.0f * ph - 1.0f - blep(ph, dt)); ph += dt; if (ph >= 1.0f) ph -= 1.0f; }
                break;
            case kSquare: case kPulse:
            {
                const float w = s.wave[o] == kSquare ? 0.5f : s.width, dc = 2.0f * w - 1.0f;
                for (int i = 0; i < n; ++i)
                {
                    float q = ph + 1.0f - w; if (q >= 1.0f) q -= 1.0f;
                    out[i] += 0.8f * g * ((ph < w ? 1.0f : -1.0f) + blep(ph, dt) - blep(q, dt) - dc);
                    ph += dt; if (ph >= 1.0f) ph -= 1.0f;
                }
                break;
            }
            case kTriangle:
                for (int i = 0; i < n; ++i) { out[i] += 1.2f * g * (4.0f * std::fabs(ph - 0.5f) - 1.0f); ph += dt; if (ph >= 1.0f) ph -= 1.0f; }
                break;
            case kSine:
                for (int i = 0; i < n; ++i) { out[i] += 1.3f * g * sine(ph); ph += dt; if (ph >= 1.0f) ph -= 1.0f; }
                break;
            case kSuper:
            {
                static const float spreadOf[4] = { 0.9945f, 1.0062f, 1.0f, 1.0117f };
                for (int k = 0; k < 4; ++k)
                {
                    float q = phase_[o][k]; const float d = std::min(0.45f, dt * spreadOf[k]);
                    for (int i = 0; i < n; ++i) { out[i] += 0.5f * g * (2.0f * q - 1.0f - blep(q, d)); q += d; if (q >= 1.0f) q -= 1.0f; }
                    phase_[o][k] = q;
                }
                return;
            }
            case kOrgan:                                            // drawbars 16', 8', 5 1/3', 4', 2'
            {
                static const float mult[5] = { 0.5f, 1.0f, 1.5f, 2.0f, 4.0f }, amp[5] = { 0.45f, 0.6f, 0.3f, 0.35f, 0.2f };
                float q = phase_[o][1];                             // one cycle = two of the note
                const float d = dt * 0.5f;
                int bars = 0; while (bars < 5 && dt * mult[bars] < 0.45f) ++bars;
                for (int i = 0; i < n; ++i)
                {
                    float y = 0.0f;
                    for (int b = 0; b < bars; ++b) { float x = q * mult[b] * 2.0f; x -= (float)(int)x; y += amp[b] * sine(x); }
                    out[i] += g * y; q += d; if (q >= 1.0f) q -= 1.0f;
                }
                phase_[o][1] = q;
                return;
            }
            default:                                                // noise tuned to the note
            {
                const float c = std::min(0.9f, dt * 12.0f);
                for (int i = 0; i < n; ++i)
                {
                    seed_ = seed_ * 1664525u + 1013904223u;
                    noise_ += c * ((float)(int32_t)seed_ * 4.6566e-10f - noise_);
                    out[i] += 1.4f * g * noise_ / std::sqrt(c + 0.05f);
                }
                return;
            }
        }
        phase_[o][0] = ph;
    }

    static constexpr float kPan[6] = { -0.35f, 0.35f, -0.75f, 0.75f, -1.0f, 1.0f };
    float sr_ = 44100.0f, hz_ = 110.0f, target_ = 110.0f, fenv_ = 0.0f, pan_ = 0.0f, noise_ = 0.0f;
    float phase_[3][4] = {};
    uint32_t seed_ = 1;
    bool  rising_ = false;
    mpc::dsp::SVF f1_, f2_;
};

} // namespace g2s
