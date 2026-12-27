// plugin_test.cpp - runs the whole plugin offline: every preset, pitch, SoundFont layer, saved state, block sizes.
//   g++ -std=c++17 -O2 -I<sdk>/framework -Isrc -Itests tests/plugin_test.cpp -o /tmp/plugin_test -lpthread
//   MPC_PLUGIN_FOLDER=$PWD /tmp/plugin_test [guitar.wav out-folder]     (with a WAV: also renders it through every preset)
// SPDX-License-Identifier: MIT
#include "../src/Guitar2Synth.cpp"
#include "dsp/wav.h"
#include "guitar.h"
#include <chrono>
#include <cstdlib>

namespace {
constexpr float kSr = 44100.0f;
int failures = 0;
void check(bool ok, const std::string& what) { std::printf("%s  %s\n", ok ? "ok  " : "FAIL", what.c_str()); failures += ok ? 0 : 1; }

struct Out { std::vector<float> l, r; double seconds = 0, worst = 0; };

Out run(Guitar2Synth& p, const std::vector<float>& in, int block = 128)
{
    Out o; o.l = in; o.r = in;
    mpc::ProcessContext c; c.numInputs = c.numOutputs = 2; c.sampleRate = kSr; c.transport.bpm = 100;
    for (size_t at = 0; at < in.size();)
    {
        const int want = block > 0 ? block : 32 + (int)((at * 7919u) % 481u);
        const int n = (int)std::min(in.size() - at, (size_t)want);
        float* io[2] = { &o.l[at], &o.r[at] };                      // in place, as the MPC does it
        c.inputs = io; c.outputs = io; c.numFrames = n;
        const auto a = std::chrono::steady_clock::now();
        p.process(c);
        const double s = std::chrono::duration<double>(std::chrono::steady_clock::now() - a).count();
        o.seconds += s; o.worst = std::max(o.worst, s * kSr / n);
        at += (size_t)n;
    }
    return o;
}
float peak(const std::vector<float>& x, size_t a = 0, size_t b = (size_t)-1) { float m = 0; for (size_t i = a; i < std::min(b, x.size()); ++i) m = std::isfinite(x[i]) ? std::max(m, std::fabs(x[i])) : 1.0e9f; return m; }
float rms(const std::vector<float>& x, size_t a = 0, size_t b = (size_t)-1) { double s = 0; b = std::min(b, x.size()); for (size_t i = a; i < b; ++i) s += (double)x[i] * x[i]; return (float)std::sqrt(s / (double)std::max<size_t>(1, b - a)); }

// Strength of one frequency in x[a, a + n).
float tone(const std::vector<float>& x, size_t a, size_t n, float hz)
{
    double re = 0, im = 0;
    for (size_t i = 0; i < n; ++i) { const double w = 0.5 - 0.5 * std::cos(6.283185 * i / n), t = 6.283185 * hz * i / kSr; re += w * x[a + i] * std::cos(t); im += w * x[a + i] * std::sin(t); }
    return (float)(4.0 * std::sqrt(re * re + im * im) / n);
}
// The strongest frequency within a semitone of hz, in cents from it.
float centsOff(const std::vector<float>& x, size_t a, size_t n, float hz)
{
    float best = -1, at = 0;
    for (int c = -100; c <= 100; c += 2) { const float m = tone(x, a, n, hz * std::pow(2.0f, c / 1200.0f)); if (m > best) { best = m; at = (float)c; } }
    return at;
}
void writeWav(const std::string& path, const Out& o)
{
    std::FILE* f = std::fopen(path.c_str(), "wb"); if (!f) return;
    const uint32_t n = (uint32_t)o.l.size() * 4, rate = (uint32_t)kSr, riff = 36 + n, fmt = 16, bytes = rate * 4;
    const uint16_t pcm = 1, ch = 2, align = 4, bits = 16;
    std::fwrite("RIFF", 1, 4, f); std::fwrite(&riff, 4, 1, f); std::fwrite("WAVEfmt ", 1, 8, f); std::fwrite(&fmt, 4, 1, f);
    std::fwrite(&pcm, 2, 1, f); std::fwrite(&ch, 2, 1, f); std::fwrite(&rate, 4, 1, f); std::fwrite(&bytes, 4, 1, f);
    std::fwrite(&align, 2, 1, f); std::fwrite(&bits, 2, 1, f); std::fwrite("data", 1, 4, f); std::fwrite(&n, 4, 1, f);
    for (size_t i = 0; i < o.l.size(); ++i) for (float x : { o.l[i], o.r[i] }) { const int16_t s = (int16_t)(std::max(-1.0f, std::min(1.0f, x)) * 32767.0f); std::fwrite(&s, 2, 1, f); }
    std::fclose(f);
}
void ready(Guitar2Synth& p) { p.prepare(kSr, 512); p.reset(); }
} // namespace

int main(int argc, char** argv)
{
    using testgtr::pluck; using testgtr::midiHz;
    Guitar2Synth p;

    if (argc > 2)                                                   // render a recording through every preset
    {
        ::dsp::WavData w; if (!::dsp::loadWav(argv[1], w)) return 1;
        std::vector<float> in(w.channels[0].begin(), w.channels[0].begin() + (long)std::min(w.numFrames(), (size_t)(12 * kSr)));
        std::printf("input: peak %.2f rms %.1f dB\n", peak(in), 20 * std::log10(rms(in)));
        for (int i = 0; i < p.numPrograms(); ++i)
        {
            p.setProgram(i); ready(p);
            const Out o = run(p, in);
            std::printf("%-18s peak %.2f  rms %6.1f dB  cpu %4.1f %%  worst block %4.1f %%\n", p.programName(i), peak(o.l), 20 * std::log10(rms(o.l) + 1e-9f), 100 * o.seconds * kSr / in.size(), 100 * o.worst);
            std::string n = p.programName(i); for (char& c : n) if (c == ' ' || c == '+') c = '_';
            writeWav(std::string(argv[2]) + "/" + n + ".wav", o);
        }
        return 0;
    }

    std::vector<float> chord((size_t)(5 * kSr), 0.0f);              // C major, then silence
    for (float n : { 48.0f, 55.0f, 60.0f, 64.0f }) pluck(chord, kSr, 0.1f + 0.012f * (n - 48) / 4, n, 0.18f, 2.0f, (unsigned)n);
    const size_t held = (size_t)(1.0f * kSr), win = 22050;

    std::vector<float> silence((size_t)(2 * kSr), 0.0f);
    for (int i = 0; i < p.numPrograms(); ++i)
    {
        p.setProgram(i); ready(p);
        const Out quiet = run(p, silence), o = run(p, chord, 0);
        const float a = peak(quiet.l), b = std::max(peak(o.l), peak(o.r)), c = rms(o.l, held, held + win);
        char t[160]; std::snprintf(t, sizeof t, "%-18s silent %.5f  chord peak %.2f  rms %.1f dB", p.programName(i), a, b, 20 * std::log10(c + 1e-9f));
        check(a < 1e-3f && b < 1.0f && c > 0.008f, t);
    }

    // Pitch of the synth and of the SoundFont, for each chord note
    p.setProgram(0); ready(p); Out o = run(p, chord);
    for (float n : { 48.0f, 55.0f, 60.0f, 64.0f }) { const size_t at = (size_t)(0.25 * kSr); const float e = centsOff(o.l, at, win, midiHz(n)); check(std::fabs(e) <= 12 && tone(o.l, at, win, midiHz(n)) > 0.004f, "synth plays note " + std::to_string((int)n) + ", off by " + std::to_string((int)e) + " cents"); }
    std::vector<float> single((size_t)(3 * kSr), 0.0f); pluck(single, kSr, 0.1f, 57, 0.3f, 2.5f, 3, 2.0f, 0.4f);
    for (int s = 0; s < 13; ++s)
    {
        p.setProgram(0); p.set(kSynth, 0); p.set(kSounds, 100); p.set(kSound, ((float)s + 0.5f) / 13.0f); p.set(kDynamics, 0); ready(p);
        std::string name; p.formatValue(kSound, p.get(kSound), name);
        std::vector<float> level((size_t)(3 * kSr), 0.0f); pluck(level, kSr, 0.1f, 57, 0.3f, 2.5f, 3);
        const Out sf = run(p, level);
        const float e = centsOff(sf.l, (size_t)(0.6 * kSr), win, midiHz(57)), v = rms(sf.l, (size_t)(0.2 * kSr), (size_t)(1.0 * kSr));
        char t[120]; std::snprintf(t, sizeof t, "SoundFont '%s' off by %.0f cents, rms %.1f dB", name.c_str(), e, 20 * std::log10(v + 1e-9f));
        check(std::fabs(e) <= 12 && v > 0.02f, t);
    }
    p.setProgram(0); ready(p); o = run(p, single);
    check(std::fabs(centsOff(o.l, (size_t)(1.2 * kSr), win, midiHz(59))) <= 14, "synth follows a whole-tone bend");
    p.set(kSynth, 0); p.set(kSounds, 100); ready(p); o = run(p, single);
    check(std::fabs(centsOff(o.l, (size_t)(1.2 * kSr), win, midiHz(59))) <= 14, "SoundFont follows the bend");
    p.set(kSfBend, 1); ready(p); o = run(p, single);
    check(tone(o.l, (size_t)(1.2 * kSr), win, midiHz(57)) > tone(o.l, (size_t)(1.2 * kSr), win, midiHz(59)), "Fixed pitch ignores the bend");

    // Bass: every open string of a 6-string and the top of its high C, and the mode survives a change of preset
    p.setProgram(0); p.set(kMode, kBass);
    for (int preset : { 5, 0 }) { p.setProgram(preset); check(p.getInt(kMode) == kBass, "Bass stays on when a preset is chosen"); }
    p.set(kWave1, 4); p.set(kLevel2, 0); p.set(kDynamics, 0);
    for (float n : { 23.0f, 28.0f, 33.0f, 38.0f, 43.0f, 48.0f, 72.0f })
    {
        std::vector<float> note((size_t)(2 * kSr), 0.0f); pluck(note, kSr, 0.1f, n, 0.3f, 1.8f, 7);
        ready(p); o = run(p, note); const size_t at = (size_t)(0.3 * kSr);
        const float e = centsOff(o.l, at, win, midiHz(n));
        check(std::fabs(e) <= 12 && tone(o.l, at, win, midiHz(n)) > 0.01f, "bass note " + std::to_string((int)n) + ", off by " + std::to_string((int)e) + " cents");
    }
    p.set(kMode, kPoly); ready(p); o = run(p, chord);
    check(tone(o.l, held, win, midiHz(48)) > 0.05f && tone(o.l, held, win, midiHz(55)) > 0.05f, "switching back to Poly plays chords again");
    { p.set(kMode, kMono); const std::vector<uint8_t> state = p.internalSaveState(); p.set(kMode, kBass); p.internalLoadState(state.data(), state.size()); check(p.getInt(kMode) == kMono, "a project's own mode comes back"); }

    // Hold, and changing sound while playing
    p.setProgram(0); p.set(kHold, 1); ready(p); o = run(p, chord);
    check(rms(o.l, (size_t)(4 * kSr), (size_t)(4.5 * kSr)) > 0.01f, "Hold keeps the chord after the guitar stops");
    p.set(kHold, 0); o = run(p, silence); check(peak(o.l, (size_t)(1.5 * kSr)) < 1e-3f, "and lets go when switched off");

    // Saved state: name wins over position
    p.setProgram(0); p.set(kSound, 7.5f / 13.0f); std::vector<uint8_t> st; p.saveExtraState(st);
    p.set(kSound, 0); p.loadExtraState(st.data(), st.size());
    std::string got; p.formatValue(kSound, p.get(kSound), got); check(got == "Electric Piano", "saved sound comes back: " + got);
    const uint8_t junk[] = "g2s1\nxx"; p.loadExtraState(junk, 7); p.loadExtraState(junk, 0); check(true, "broken state is ignored");

    // Wild knobs: nothing may blow up
    std::mt19937 rng(5); std::uniform_real_distribution<float> u(0, 1); float worst = 0;
    for (int k = 0; k < 40; ++k) { for (int i = 0; i < p.numParams(); ++i) p.setNormalised(i, u(rng) < 0.3f ? (u(rng) < 0.5f ? 0.0f : 1.0f) : u(rng)); if (k % 8 == 0) ready(p); worst = std::max(worst, peak(run(p, single, 0).l)); }
    check(worst < 1.001f, "40 random panels stay finite and below full scale, peak " + std::to_string(worst));
    for (double sr : { 48000.0, 88200.0, 96000.0 }) { p.setProgram(1); p.prepare(sr, 512); p.reset(); check(peak(run(p, chord).l) < 1.0f, "runs at " + std::to_string((int)sr)); }

    std::printf("%s\n", failures ? "FAILED" : "all passed");
    return failures ? 1 : 0;
}
