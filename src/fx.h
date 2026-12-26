// fx.h - Guitar2Synth's effects: vowel filter, distortion, chorus, delay and reverb. All stereo.
// Buffers are allocated in prepare(); processing is realtime safe.
// SPDX-License-Identifier: MIT
#pragma once
#include "dsp/math.h"
#include "dsp/svf.h"
#include <algorithm>
#include <cmath>
#include <vector>

namespace g2s {

struct Ring
{
    std::vector<float> b; int mask = 0, w = 0;
    void init(int minLen) { int n = 4; while (n < minLen + 4) n <<= 1; b.assign((size_t)n, 0.0f); mask = n - 1; w = 0; }
    void clear() { std::fill(b.begin(), b.end(), 0.0f); }
    void write(float x) { b[(size_t)w] = x; w = (w + 1) & mask; }
    float at(int d) const { return b[(size_t)((w - d) & mask)]; }               // 1 = the last sample written
    float read(float d) const { const int i = (int)d; const float f = d - (float)i; const float a = at(i); return a + (at(i + 1) - a) * f; }
};

// Three resonances morphing A E I O U.
class Talk
{
public:
    void prepare(float sr) { for (auto& c : f_) for (auto& f : c) { f.setSampleRate(sr); f.reset(); } }
    void set(float vowel)
    {
        static const float form[5][3] = { { 730, 1090, 2440 }, { 530, 1840, 2480 }, { 270, 2290, 3010 }, { 570, 840, 2410 }, { 300, 870, 2240 } };
        const float v = mpc::dsp::clamp(vowel, 0.0f, 1.0f) * 3.999f; const int i = (int)v; const float t = v - (float)i;
        for (int k = 0; k < 3; ++k) { const float hz = form[i][k] + (form[i + 1][k] - form[i][k]) * t; for (auto& c : f_) c[k].set(hz, 0.94f); }
    }
    void process(float* l, float* r, int n, float amount)
    {
        static const float g[3] = { 0.42f, 0.30f, 0.16f };
        float* io[2] = { l, r };
        for (int c = 0; c < 2; ++c) for (int i = 0; i < n; ++i)
        {
            const float x = io[c][i]; float y = 0.0f;
            for (int k = 0; k < 3; ++k) y += g[k] * f_[c][k].process(x, mpc::dsp::SVF::Mode::Bandpass);
            io[c][i] = x + (y - x) * amount;
        }
    }
private:
    mpc::dsp::SVF f_[2][3];
};

// Five distortions, run at twice the sample rate to keep the harsh fold-back down.
class Drive
{
public:
    void reset() { for (auto& c : c_) c = Ch(); }
    void process(float* l, float* r, int n, int type, float amount, float tone, float mix)
    {
        if (mix <= 0.0f) return;
        static const float top[5] = { 14.0f, 40.0f, 160.0f, 9.0f, 3.0f };
        const float pre = 1.0f + amount * amount * (top[type] - 1.0f);
        static const float trim[5] = { 0.45f, 0.40f, 0.30f, 0.40f, 0.50f };
        const float post = 0.5f + (trim[type] - 0.5f) * std::min(1.0f, 2.0f * amount), rest = type == 4 ? 0.0f : shape(0.0f, type);
        const float c = 0.04f + 0.9f * tone * tone;
        const float levels = 48.0f / (1.0f + 11.0f * amount);
        const int   hold = 1 + (int)(amount * 14.0f);
        float* io[2] = { l, r };
        for (int ch = 0; ch < 2; ++ch)
        {
            Ch& s = c_[ch];
            for (int i = 0; i < n; ++i)
            {
                const float x = io[ch][i]; float y;
                if (type == 4)
                {
                    if (++s.count >= hold) { s.count = 0; s.held = std::floor(mpc::dsp::clamp(x * pre * 2.0f, -1.0f, 1.0f) * levels + 0.5f) / levels; }
                    y = s.held;
                }
                else { y = 0.5f * (shape(0.5f * (x + s.last) * pre * 2.0f, type) + shape(x * pre * 2.0f, type)) - rest; s.last = x; }
                s.dc += 0.0008f * (y - s.dc);                       // the asymmetric shapes leave an offset
                s.lp += c * (y - s.dc - s.lp);
                io[ch][i] = x + (s.lp * post - x) * mix;
            }
        }
    }
private:
    struct Ch { float last = 0, dc = 0, lp = 0, held = 0; int count = 0; };
    static float shape(float x, int type)
    {
        switch (type)
        {
            case 0:  return mpc::dsp::fastTanh(x);
            case 1:  return mpc::dsp::fastTanh(x + 0.35f + 0.25f * std::fabs(mpc::dsp::fastTanh(x)));     // tube
            case 2:  return mpc::dsp::clamp(x, -0.85f, 1.0f);                                             // fuzz
            default: { float t = x * 0.25f + 0.25f; t -= std::floor(t); return 4.0f * std::fabs(t - 0.5f) - 1.0f; }  // fold
        }
    }
    Ch c_[2];
};

class Chorus
{
public:
    void prepare(float sr) { sr_ = sr; l_.init((int)(0.04f * sr)); r_.init((int)(0.04f * sr)); phase_ = 0; }
    void reset() { l_.clear(); r_.clear(); }
    void process(float* l, float* r, int n, float rate, float depth, float mix)
    {
        const float inc = rate / sr_, base = 0.009f * sr_, d = depth * 0.0055f * sr_;
        const float wet = mix * 0.75f, dry = 1.0f - 0.35f * mix;
        for (int i = 0; i < n; ++i)
        {
            phase_ += inc; if (phase_ >= 1.0f) phase_ -= 1.0f;
            const float a = mpc::dsp::fastSin01(phase_), b = mpc::dsp::fastSin01(phase_ + 0.25f);
            l_.write(l[i]); r_.write(r[i]);
            const float wl = 0.6f * l_.read(base + d * a) + 0.4f * r_.read(base * 1.6f - d * b);
            const float wr = 0.6f * r_.read(base - d * a) + 0.4f * l_.read(base * 1.6f + d * b);
            l[i] = l[i] * dry + wl * wet; r[i] = r[i] * dry + wr * wet;
        }
    }
private:
    Ring l_, r_; float sr_ = 44100.0f, phase_ = 0.0f;
};

class Delay
{
public:
    static constexpr float kMaxSec = 3.0f;
    void prepare(float sr) { sr_ = sr; l_.init((int)(kMaxSec * sr)); r_.init((int)(kMaxSec * sr)); fresh_ = true; reset(); }
    void reset() { l_.clear(); r_.clear(); lpL_ = lpR_ = hpL_ = hpR_ = 0.0f; fresh_ = true; }
    void process(float* l, float* r, int n, float seconds, float feedback, float tone, bool pingPong, float mix)
    {
        const float want = mpc::dsp::clamp(seconds, 0.01f, kMaxSec - 0.01f) * sr_;
        if (fresh_) { time_ = want; fresh_ = false; }
        const float c = 0.06f + 0.86f * tone * tone;
        for (int i = 0; i < n; ++i)
        {
            time_ += 0.00025f * (want - time_);                     // slides like tape when the time changes
            const float a = l_.read(time_), b = r_.read(time_);
            lpL_ += c * (a - lpL_); lpR_ += c * (b - lpR_);
            hpL_ += 0.012f * (lpL_ - hpL_); hpR_ += 0.012f * (lpR_ - hpR_);
            const float fl = lpL_ - hpL_, fr = lpR_ - hpR_;
            if (pingPong) { l_.write(mpc::dsp::softClip(0.5f * (l[i] + r[i]) + fr * feedback)); r_.write(mpc::dsp::softClip(fl * feedback)); }
            else          { l_.write(mpc::dsp::softClip(l[i] + fl * feedback)); r_.write(mpc::dsp::softClip(r[i] + fr * feedback)); }
            l[i] += fl * mix; r[i] += fr * mix;
        }
    }
private:
    Ring l_, r_; float sr_ = 44100.0f, time_ = 1000.0f, lpL_ = 0, lpR_ = 0, hpL_ = 0, hpR_ = 0; bool fresh_ = true;
};

// Eight delay lines mixed through a Hadamard matrix, after two diffusers per side.
class Reverb
{
public:
    void prepare(float sr)
    {
        static const float ms[8] = { 31.3f, 37.9f, 43.1f, 50.3f, 57.7f, 65.9f, 73.3f, 82.1f }, ap[4] = { 5.1f, 8.3f, 5.7f, 9.1f };
        sr_ = sr;
        for (int i = 0; i < 8; ++i) { len_[i] = ms[i] * 0.001f * sr; line_[i].init((int)len_[i] + 80); }
        for (int i = 0; i < 4; ++i) { apLen_[i] = (int)(ap[i] * 0.001f * sr); ap_[i].init(apLen_[i]); }
        reset();
    }
    void reset() { for (auto& x : line_) x.clear(); for (auto& x : ap_) x.clear(); for (float& x : lp_) x = 0.0f; hpL_ = hpR_ = 0.0f; }
    void process(float* l, float* r, int n, float decay, float damp, float mix)
    {
        float g[8];
        for (int k = 0; k < 8; ++k) g[k] = std::pow(10.0f, -3.0f * len_[k] / (std::max(0.1f, decay) * sr_));
        const float c = 0.95f - 0.80f * damp;
        for (int i = 0; i < n; ++i)
        {
            phase_ += 0.6f / sr_; if (phase_ >= 1.0f) phase_ -= 1.0f;
            const float a = diffuse(1, diffuse(0, l[i])), b = diffuse(3, diffuse(2, r[i]));
            const float mod = 9.0f * mpc::dsp::fastSin01(phase_);
            float x[8];
            for (int k = 0; k < 8; ++k)
            {
                const float t = k < 2 ? line_[k].read(len_[k] + (k ? -mod : mod)) : line_[k].at((int)len_[k]);
                lp_[k] += c * (t - lp_[k]); x[k] = lp_[k] * g[k];
            }
            const float wl = x[0] - x[2] + x[4] - x[6], wr = x[1] - x[3] + x[5] - x[7];
            for (int h = 1; h < 8; h <<= 1) for (int j = 0; j < 8; j += h << 1) for (int k = j; k < j + h; ++k)
            { const float p = x[k], q = x[k + h]; x[k] = p + q; x[k + h] = p - q; }
            for (int k = 0; k < 8; ++k) line_[k].write(x[k] * 0.35355339f + ((k & 1) ? b : a) * 0.5f);
            hpL_ += 0.02f * (wl - hpL_); hpR_ += 0.02f * (wr - hpR_);       // keeps the low end clear
            l[i] += (wl - hpL_) * mix; r[i] += (wr - hpR_) * mix;
        }
    }
private:
    float diffuse(int k, float x) { const float z = ap_[k].at(apLen_[k]), v = x + 0.6f * z; ap_[k].write(v); return z - 0.6f * v; }
    Ring line_[8], ap_[4]; float len_[8] = {}, lp_[8] = {}; int apLen_[4] = {};
    float sr_ = 44100.0f, phase_ = 0.0f, hpL_ = 0.0f, hpR_ = 0.0f;
};

} // namespace g2s
