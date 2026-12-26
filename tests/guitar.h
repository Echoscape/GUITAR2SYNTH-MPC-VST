// guitar.h - a plucked-string test guitar (Karplus-Strong with a pick position, a pickup position and pick noise).
// SPDX-License-Identifier: MIT
#pragma once
#include <cmath>
#include <random>
#include <vector>

namespace testgtr {

inline float midiHz(float n) { return 440.0f * std::pow(2.0f, (n - 69.0f) / 12.0f); }

// Adds one pluck to `out`. bend: semitones reached linearly over bendSec, starting 0.3 s after the pick.
inline void pluck(std::vector<float>& out, float sr, float start, float note, float amp, float dur, unsigned seed = 1,
                  float bend = 0.0f, float bendSec = 0.4f)
{
    std::mt19937 rng(seed); std::uniform_real_distribution<float> u(-1.0f, 1.0f);
    const float f0 = midiHz(note);
    const int size = 4096;
    std::vector<float> line(size, 0.0f);
    const int period = (int)(sr / f0);
    std::vector<float> exc((size_t)period);
    float lp = 0.0f, mean = 0.0f;
    // The string released from the pick: a short smooth push, plus some scrape.
    const float width = std::max(6.0f, 0.09f * (float)period);
    for (int i = 0; i < period; ++i)
    {
        lp += 0.45f * (u(rng) - lp);
        const float push = (float)i < width ? 0.5f - 0.5f * std::cos(6.2831853f * (float)i / width) : 0.0f;
        exc[(size_t)i] = push + 0.12f * lp; mean += exc[(size_t)i];
    }
    for (float& e : exc) e -= mean / (float)period;
    const int pick = std::max(1, period / 7), pickup = std::max(1, period / 5);
    int w = 0; float damp = 0.0f; float peak = 0.0f;
    std::vector<float> y((size_t)(dur * sr));
    const float loss = std::pow(10.0f, -3.0f / (f0 * (note < 52 ? 6.0f : 3.5f)));
    for (size_t i = 0; i < y.size(); ++i)
    {
        const float t = (float)i / sr;
        const float b = bend * std::min(1.0f, std::max(0.0f, (t - 0.3f) / bendSec));
        const float d = sr / (f0 * std::pow(2.0f, b / 12.0f)) - 0.11f;      // damping filter's own delay taken off
        const float rp = (float)(w + size) - d; const int i0 = (int)rp; const float fr = rp - (float)i0;
        const float s = line[(size_t)(i0 % size)] * (1.0f - fr) + line[(size_t)((i0 + 1) % size)] * fr;
        damp += 0.9f * (s - damp);
        float x = damp * loss;
        if (i < exc.size()) x += exc[i];
        if (i >= (size_t)pick && i - (size_t)pick < exc.size()) x -= exc[i - (size_t)pick];
        line[(size_t)w] = x;
        y[i] = x - 0.8f * line[(size_t)((w + size - pickup) % size)];
        w = (w + 1) % size;
        if (std::fabs(y[i]) > peak) peak = std::fabs(y[i]);
    }
    const size_t s0 = (size_t)(start * sr);
    for (size_t i = 0; i < y.size() && s0 + i < out.size(); ++i)
    {
        const float fade = std::min(1.0f, (float)(y.size() - i) / (0.03f * sr));
        out[s0 + i] += y[i] * amp / peak * fade;
    }
}

} // namespace testgtr
