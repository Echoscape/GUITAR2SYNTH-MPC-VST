// bass.h - follows one bass note at a time, from the low B to the top of a 6-string.
//
//   input -> low-pass and decimation to about 11 kHz
//         -> for every period from 1.8 to 34 ms: how well does the signal repeat after that long?
//         -> the shortest period that repeats about as well as the best one -> one voice
//
// Comparing the wave with itself finds the note from all of its harmonics together, so a pickup or speaker that
// passes little of the fundamental still gives the right octave. The comparison runs over a stretch that grows
// with the period, so high notes answer faster than low ones.
// Realtime safe: no allocation after construction.
// SPDX-License-Identifier: MIT
#pragma once
#include "tracker.h"

namespace g2s {

class BassTracker
{
public:
    void prepare(float sampleRate)
    {
        decimBy_ = std::max(1, (int)std::lround(sampleRate / 11025.0f));
        fs_ = sampleRate / (float)decimBy_;
        lagMin_ = (int)(fs_ / kHighHz); lagMax_ = std::min(kLags - 2, (int)(fs_ / kLowHz) + 1);
        for (int t = 0; t < kLags; ++t) keep_[t] = std::exp(-1.0f / (kStretch * (float)std::max(t, 20)));
        const float q[2] = { 0.5411961f, 1.3065630f };
        for (int s = 0; s < 2; ++s)
        {
            const float w = 6.2831853f * 900.0f / sampleRate, a = std::sin(w) / (2.0f * q[s]), c = std::cos(w), n = 1.0f / (1.0f + a);
            b0_[s] = 0.5f * (1.0f - c) * n; b1_[s] = (1.0f - c) * n; a1_[s] = -2.0f * c * n; a2_[s] = (1.0f - a) * n;
        }
        block_ = 1.0f - std::exp(-6.2831853f * 18.0f / sampleRate);
        reset();
    }

    void reset()
    {
        std::memset(z_, 0, sizeof(z_)); std::memset(past_, 0, sizeof(past_));
        std::memset(diff_, 0, sizeof(diff_)); std::memset(sum_, 0, sizeof(sum_));
        dc_ = fast_ = slow_ = 0.0f; at_ = decim_ = hop_ = hits_ = missing_ = 0; jump_ = sincePick_ = 1000;
        candHz_ = low_ = 0.0f;
        v_ = TrackedVoice();
    }

    void setup(float threshold) { threshold_ = std::max(threshold, 1.0e-5f); }

    // One input sample. Returns true when the voice was updated (every 16 decimated samples, about 1.5 ms).
    bool push(float x)
    {
        dc_ += block_ * (x - dc_);
        x -= dc_;
        for (int s = 0; s < 2; ++s)
        {
            const float y = b0_[s] * x + z_[s][0];
            z_[s][0] = b1_[s] * x - a1_[s] * y + z_[s][1];
            z_[s][1] = b0_[s] * x - a2_[s] * y;
            x = y;
        }
        const float e = std::fabs(x);
        fast_ += (e > fast_ ? 0.01f : 0.0008f) * (e - fast_);
        slow_ += 0.0004f * (e - slow_);
        if (fast_ > 1.8f * slow_ && fast_ > 0.25f * threshold_) jump_ = 0;
        if (++decim_ < decimBy_) return false;
        decim_ = 0;
        compare(x);
        if (++hop_ < kHop) return false;
        hop_ = 0;
        analyse();
        if (jump_ < 1000) ++jump_;
        return true;
    }

    const TrackedVoice& voice() const { return v_; }

private:
    static constexpr int   kLags = 400, kHop = 16;
    static constexpr float kLowHz = 29.0f, kHighHz = 560.0f;    // below B0 .. above C5
    static constexpr float kStretch = 0.5f;                     // comparison time constant, in periods

    void compare(float x)
    {
        // past_ is written twice, so the newest kLags samples are always one straight run.
        at_ = at_ == 0 ? kLags - 1 : at_ - 1;
        past_[at_] = past_[at_ + kLags] = x;
        const float* __restrict p = past_ + at_;
        float* __restrict d = diff_;
        float* __restrict m = sum_;
        for (int t = 0; t < kLags; ++t)
        {
            const float e = x - p[t];
            d[t] = d[t] * keep_[t] + e * e;
            m[t] = m[t] * keep_[t] + x * x + p[t] * p[t];
        }
    }

    // 1 = repeats exactly after t samples, 0 = unrelated.
    float match(int t) const { return 1.0f - diff_[t] / (sum_[t] + 1.0e-12f); }

    // The note's frequency, or 0. level: about the note's peak amplitude.
    float find(float& level, float& quality) const
    {
        float q[kLags];
        for (int t = lagMin_ - 1; t <= lagMax_ + 1; ++t) q[t] = match(t);
        float best = 0.0f;
        for (int t = lagMin_; t <= lagMax_; ++t) if (q[t] >= q[t - 1] && q[t] > q[t + 1]) best = std::max(best, q[t]);
        quality = best;
        if (best < 0.72f) return 0.0f;
        const float enough = 1.0f - std::max(0.04f, 1.8f * (1.0f - best));
        for (int t = lagMin_; t <= lagMax_; ++t)
        {
            if (q[t] < enough || q[t] < q[t - 1] || q[t] <= q[t + 1]) continue;
            const float curve = q[t - 1] - 2.0f * q[t] + q[t + 1];
            const float shift = curve < -1.0e-9f ? 0.5f * (q[t - 1] - q[t + 1]) / curve : 0.0f;
            level = std::sqrt(sum_[t] * (1.0f - keep_[t]));
            return fs_ / ((float)t + shift);
        }
        return 0.0f;
    }

    void analyse()
    {
        ++sincePick_;
        float level = 0.0f, quality = 0.0f;
        float hz = find(level, quality);
        if (level < threshold_ * (v_.on ? 0.5f : 1.0f)) hz = 0.0f;

        if (v_.on && hz > 0.0f && std::fabs(hz / v_.hz - 1.0f) < 0.045f)       // the same note, however it bends
        {
            missing_ = hits_ = 0;
            v_.hz += 0.25f * (hz - v_.hz);
            if (level > low_ * 1.8f && level > threshold_ && sincePick_ > 50 && jump_ < 30) { ++v_.picks; sincePick_ = 0; low_ = level; }
            low_ = std::min(level, low_ + 0.01f * (level - low_) + 1.0e-7f);
            if (sincePick_ < 25) low_ = std::max(low_, level);
            v_.level += (level > v_.level ? 0.5f : 0.12f) * (level - v_.level);
            return;
        }
        if (hz > 0.0f && quality > kSure)
        {
            hits_ = candHz_ > 0.0f && std::fabs(hz / candHz_ - 1.0f) < 0.02f ? hits_ + 1 : 1;
            candHz_ = hz;
            if (hits_ >= (v_.on && jump_ > 60 ? 2 * kConfirm : kConfirm))
            {
                v_.on = true; v_.hz = hz; v_.level = level; ++v_.picks;
                sincePick_ = missing_ = hits_ = 0; low_ = level;
                return;
            }
        }
        else hits_ = 0;
        if (v_.on)
        {
            if (hz <= 0.0f && level < threshold_ * 0.5f) v_.level *= 0.95f;
            if (++missing_ > 40) { v_.on = false; v_.level = 0.0f; }
        }
    }

    static constexpr int   kConfirm = 6;
    static constexpr float kSure = 0.88f;
    int   decimBy_ = 4, lagMin_ = 26, lagMax_ = 380;
    float fs_ = 11025.0f, threshold_ = 0.01f, block_ = 0.0f, dc_ = 0.0f, fast_ = 0.0f, slow_ = 0.0f;
    float b0_[2], b1_[2], a1_[2], a2_[2], z_[2][2];
    alignas(16) float past_[2 * kLags], keep_[kLags], diff_[kLags], sum_[kLags];
    int   at_ = 0, decim_ = 0, hop_ = 0, hits_ = 0, missing_ = 0, jump_ = 1000, sincePick_ = 1000;
    float candHz_ = 0.0f, low_ = 0.0f;
    TrackedVoice v_;
};

} // namespace g2s
