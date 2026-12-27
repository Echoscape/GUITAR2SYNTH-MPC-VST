// Plays the test guitar into the note tracker and checks what it hears.
//   g++ -std=c++17 -O2 -Isrc -Itests tests/tracker_test.cpp -o /tmp/tracker_test && /tmp/tracker_test
// SPDX-License-Identifier: MIT
#include "tracker.h"
#include "bass.h"
#include "guitar.h"
#include <chrono>
#include <cstdio>
#include <map>
#include <set>

static const float SR = 44100.0f;
static float hzNote(float hz) { return 69.0f + 12.0f * std::log2(hz / 440.0f); }

struct Result { float latencyMs = -1; float cents = 0; std::map<int, float> held; int falseMs = 0; };

static Result run(const std::vector<float>& x, bool mono, const std::set<int>& expect, float start, float from, float to)
{
    g2s::Tracker t; t.prepare(SR); t.setup(0.004f, mono);
    Result r; int hops = 0;
    for (size_t i = 0; i < x.size(); ++i)
    {
        if (!t.push(x[i])) continue;
        const float sec = (float)i / SR;
        bool wrong = false;
        for (int v = 0; v < g2s::kVoices; ++v)
        {
            const g2s::TrackedVoice& tv = t.voice(v);
            if (!tv.on) continue;
            const float n = hzNote(tv.hz); const int ni = (int)std::lround(n);
            if (expect.count(ni) && r.latencyMs < 0 && sec >= start) r.latencyMs = (sec - start) * 1000.0f;
            if (!expect.count(ni)) wrong = true;
            if (sec >= from && sec < to) { r.held[ni] += 1.0f; if (expect.count(ni)) r.cents = std::max(r.cents, std::fabs(n - (float)ni) * 100.0f); }
        }
        if (wrong && sec < to) r.falseMs += 1;
        if (sec >= from && sec < to) ++hops;
    }
    for (auto& h : r.held) h.second /= (float)std::max(1, hops);
    r.falseMs = (int)((float)r.falseMs * 64.0f / 44.1f);
    return r;
}

int main()
{
    int fails = 0;
    auto check = [&](bool ok, const char* what) { if (!ok) { ++fails; std::printf("  FAIL %s\n", what); } };

    std::printf("single notes          latency   cents  held  wrong-note ms\n");
    for (int mono = 0; mono < 2; ++mono)
    {
        float worst = 0, sum = 0; int count = 0;
        for (int n = 40; n <= 82; ++n)
            for (float amp : { 0.5f, 0.08f })
            {
                if (n > 76 && amp < 0.1f) continue;             // these die away below the gate by themselves
                std::vector<float> x((size_t)(SR * 1.2f), 0.0f);
                testgtr::pluck(x, SR, 0.1f, (float)n, amp, 1.1f, (unsigned)n);
                Result r = run(x, mono != 0, { n }, 0.1f, 0.2f, 0.7f);
                const float held = r.held.count(n) ? r.held[n] : 0.0f;
                if (n % 6 == 4 || held < 0.95f || r.falseMs > 20)
                    std::printf("%s note %d amp %.2f   %5.1f ms  %4.1f  %.2f  %d\n", mono ? "mono" : "poly", n, amp, r.latencyMs, r.cents, held, r.falseMs);
                worst = std::max(worst, r.latencyMs); sum += r.latencyMs; ++count;
                check(held > 0.9f && r.latencyMs > 0 && r.latencyMs < 50 && r.falseMs < 60, "single note");
            }
        std::printf("%s: average %.1f ms, worst %.1f ms\n", mono ? "mono" : "poly", sum / (float)count, worst);
    }

    // Bass: low B to the top of a 6-string's high C, also through a rig that loses the lows
    for (int thin = 0; thin < 2; ++thin)
    {
        float worst = 0, sum = 0; int count = 0;
        for (int n = 23; n <= 72; ++n)
            for (float amp : { 0.5f, 0.12f })
            {
                std::vector<float> x((size_t)(SR * 1.6f), 0.0f);
                testgtr::pluck(x, SR, 0.1f, (float)n, amp, 1.5f, (unsigned)n);
                if (thin) for (int p = 0; p < 2; ++p) { const float a = 1.0f - std::exp(-6.2831853f * 100.0f / SR); float lp = 0; for (float& s : x) { lp += a * (s - lp); s -= lp; } }
                g2s::BassTracker t; t.prepare(SR); t.setup(0.004f);
                float latency = -1; int looks = 0, right = 0;
                for (size_t i = 0; i < x.size(); ++i)
                {
                    if (!t.push(x[i])) continue;
                    const float sec = (float)i / SR; const bool hit = t.voice().on && std::fabs(hzNote(t.voice().hz) - (float)n) < 0.2f;
                    if (hit && latency < 0) latency = (sec - 0.1f) * 1000.0f;
                    if (sec > 0.2f && sec < 0.7f) { ++looks; right += hit; }
                }
                check(right > looks * 9 / 10 && latency > 0 && latency < 60, "bass note");
                worst = std::max(worst, latency); sum += latency; ++count;
            }
        std::printf("bass%s: average %.1f ms, worst %.1f ms\n", thin ? ", thin" : "", sum / (float)count, worst);
    }

    struct Chord { const char* name; std::vector<int> notes; };
    const Chord chords[] = {
        { "E5 power", {40, 47, 52} }, { "A5 power", {45, 52, 57} }, { "E major", {40, 47, 52, 56, 59, 64} },
        { "A minor", {45, 52, 57, 60, 64} }, { "D major", {50, 57, 62, 66} }, { "G major", {43, 47, 50, 55, 59, 67} },
        { "C major", {48, 52, 55, 60, 64} }, { "Cmaj7 high", {60, 64, 67, 71} }, { "third", {60, 64} }, { "F#m triad", {61, 66, 69} } };
    int want = 0, got = 0, extra = 0;
    for (const Chord& c : chords)
    {
        std::vector<float> x((size_t)(SR * 1.6f), 0.0f);
        int s = 0;
        for (int n : c.notes) { testgtr::pluck(x, SR, 0.1f + 0.012f * (float)s, (float)n, 0.22f, 1.5f, (unsigned)(n * 7 + 1)); ++s; }
        Result r = run(x, false, std::set<int>(c.notes.begin(), c.notes.end()), 0.1f, 0.25f, 1.0f);
        std::printf("%-11s", c.name);
        std::set<int> e(c.notes.begin(), c.notes.end());
        std::set<int> classes; for (int n : c.notes) classes.insert(n % 12);
        for (int n : c.notes) { const float h = r.held.count(n) ? r.held[n] : 0; std::printf(" %d:%.2f", n, h); }
        // What counts is every note NAME of the chord: octaves are folded into the string below on purpose.
        for (int k : classes) { ++want; float h = 0; for (auto& q : r.held) if (q.first % 12 == k) h = std::max(h, q.second); if (h > 0.5f) ++got; else std::printf(" [weak %d]", k); }
        for (auto& h : r.held) if (!e.count(h.first) && h.second > 0.25f) { if (!classes.count(h.first % 12)) ++extra; std::printf("  extra %d:%.2f", h.first, h.second); }
        std::printf("\n");
    }
    std::printf("chords: %d of %d note names held, %d wrong notes\n", got, want, extra);
    check(got >= want * 9 / 10, "chord notes found");
    check(extra <= 2, "wrong chord notes");

    {   // a two-semitone bend must be followed smoothly on one voice, without a retrigger
        std::vector<float> x((size_t)(SR * 1.4f), 0.0f);
        testgtr::pluck(x, SR, 0.1f, 64.0f, 0.4f, 1.3f, 5, 2.0f, 0.4f);
        g2s::Tracker t; t.prepare(SR); t.setup(0.004f, false);
        float maxErr = 0; unsigned picks = 0; float last = 0;
        for (size_t i = 0; i < x.size(); ++i) if (t.push(x[i]))
        {
            const float sec = (float)i / SR;
            picks = 0; for (int v = 0; v < 6; ++v) picks += t.voice(v).picks;
            for (int v = 0; v < 6; ++v) if (t.voice(v).on && sec > 0.3f && sec < 1.2f)
            { last = hzNote(t.voice(v).hz); const float b = 64.0f + 2.0f * std::min(1.0f, std::max(0.0f, (sec - 0.4f - 0.012f) / 0.4f)); maxErr = std::max(maxErr, std::fabs(last - b)); }
        }
        std::printf("bend: ends at %.2f (want 66), max error %.0f cents, %u picks\n", last, maxErr * 100.0f, picks);
        check(std::fabs(last - 66.0f) < 0.1f && maxErr < 0.35f && picks == 1, "bend");
    }
    {   // eight re-picks of one note
        std::vector<float> x((size_t)(SR * 2.4f), 0.0f);
        for (int i = 0; i < 8; ++i) testgtr::pluck(x, SR, 0.1f + 0.25f * (float)i, 57.0f, 0.3f, 0.25f, (unsigned)i + 3);
        g2s::Tracker t; t.prepare(SR); t.setup(0.004f, false);
        for (float s : x) t.push(s);
        unsigned picks = 0; for (int v = 0; v < 6; ++v) picks += t.voice(v).picks;
        std::printf("re-picks: %u (want 8)\n", picks);
        check(picks >= 7 && picks <= 9, "re-picks");
    }
    {   // hum and hiss alone must stay silent
        std::vector<float> x((size_t)(SR * 2.0f)); std::mt19937 rng(9); std::normal_distribution<float> g(0, 0.001f);
        for (size_t i = 0; i < x.size(); ++i) x[i] = g(rng) + 0.003f * std::sin(6.2831853f * 60.0f * (float)i / SR);
        g2s::Tracker t; t.prepare(SR); t.setup(0.004f, false);
        for (float s : x) t.push(s);
        unsigned picks = 0; for (int v = 0; v < 6; ++v) picks += t.voice(v).picks;
        std::printf("noise: %u notes (want 0)\n", picks); check(picks == 0, "noise");
        const auto t0 = std::chrono::steady_clock::now();
        for (int k = 0; k < 10; ++k) for (float s : x) t.push(s);
        const double sec = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
        std::printf("cpu here: %.2f %% of one core\n", sec / 20.0 * 100.0);
    }
    std::printf(fails ? "%d FAILED\n" : "all passed\n", fails);
    return fails ? 1 : 0;
}
