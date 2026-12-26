// tracker.h - follows the notes of a guitar: up to six at once, with their exact pitch and level.
//
//   input -> /4 decimation -> 81 complex band filters (a semitone apart, E1 .. C8)
//         -> every 64 samples: spectral peaks (level + exact frequency)
//         -> note picker (strongest harmonic series first, its harmonics removed, repeat)
//         -> six voice slots with stable identities, pick detection and hysteresis
//
// Each voice's frequency is read from the phase of the string's own vibration, so bends, slides and vibrato
// are followed continuously; there are no semitone steps. The filters are widest where strings are lowest,
// which trades low-chord resolution for speed (about 15-30 ms from pick to note).
// Realtime safe: no allocation after construction.
// SPDX-License-Identifier: MIT
#pragma once
#include <algorithm>
#include <cmath>
#include <cstring>

namespace g2s {

constexpr int kVoices = 6;

struct TrackedVoice
{
    bool  on = false;       // a note is sounding
    float hz = 0.0f;        // its fundamental, right now
    float level = 0.0f;     // its level, right now (about the note's peak amplitude)
    unsigned picks = 0;     // counts up on every new pick of this voice
};

class Tracker
{
public:
    static constexpr int kDecim = 4, kHop = 16;             // hop in decimated samples (64 input samples)
    static constexpr int kLowNote = 28, kBands = 81;        // E1 .. C8
    static constexpr int kPad = 84;                         // rounded up for the vector loops
    static constexpr int kMaxPeaks = 28;

    void prepare(float sampleRate)
    {
        fs_ = sampleRate / (float)kDecim;
        const float twoPi = 6.2831853f;
        for (int k = 0; k < kPad; ++k)
        {
            const float f = std::min(440.0f * std::pow(2.0f, ((float)(kLowNote + k) - 69.0f) / 12.0f), 0.46f * fs_);
            const float bw = 9.0f + 0.018f * f;
            const float r = std::exp(-twoPi * bw / fs_);
            fc_[k] = f;
            pr_[k] = r * std::cos(twoPi * f / fs_);
            pi_[k] = r * std::sin(twoPi * f / fs_);
            const float g = 1.0f - r;
            gain_[k] = 2.0f * g * g * g;                    // unity for a sine at the centre
        }
        // 4th-order Butterworth low-pass in front of the decimator.
        const float q[2] = { 0.5411961f, 1.3065630f };
        for (int s = 0; s < 2; ++s)
        {
            const float w = twoPi * 0.095f, a = std::sin(w) / (2.0f * q[s]), c = std::cos(w), n = 1.0f / (1.0f + a);
            b0_[s] = 0.5f * (1.0f - c) * n; b1_[s] = (1.0f - c) * n; a1_[s] = -2.0f * c * n; a2_[s] = (1.0f - a) * n;
        }
        reset();
    }

    void reset()
    {
        std::memset(re_, 0, sizeof(re_)); std::memset(im_, 0, sizeof(im_));
        std::memset(prevRe_, 0, sizeof(prevRe_)); std::memset(prevIm_, 0, sizeof(prevIm_));
        std::memset(z_, 0, sizeof(z_));
        std::memset(amp_, 0, sizeof(amp_)); std::memset(ampBefore_, 0, sizeof(ampBefore_));
        decim_ = hop_ = 0; jump_ = 1000; fast_ = slow_ = 0.0f;
        for (Slot& s : slots_) s = Slot();
        for (Cand& c : cands_) c = Cand();
    }

    // threshold: level below which nothing is a note. mono: only the leading note.
    void setup(float threshold, bool mono) { threshold_ = std::max(threshold, 1.0e-5f); mono_ = mono; }

    // One input sample. Returns true when the voices were updated (every 64 samples).
    bool push(float x)
    {
        for (int s = 0; s < 2; ++s)
        {
            const float y = b0_[s] * x + z_[s][0];
            z_[s][0] = b1_[s] * x - a1_[s] * y + z_[s][1];
            z_[s][1] = b0_[s] * x - a2_[s] * y;
            x = y;
        }
        // Loudness jumps mark picks (the fast follower runs ahead of the slow one).
        const float e = std::fabs(x);
        fast_ += (e > fast_ ? 0.02f : 0.0025f) * (e - fast_);
        slow_ += 0.0006f * (e - slow_);
        if (fast_ > 1.8f * slow_ && fast_ > 0.25f * threshold_) jump_ = 0;
        if (++decim_ < kDecim) return false;
        decim_ = 0;
        filter(x);
        if (++hop_ < kHop) return false;
        hop_ = 0;
        analyse();
        if (jump_ < 1000) ++jump_;
        return true;
    }

    const TrackedVoice& voice(int i) const { return slots_[i].v; }

private:
    struct Peak { float hz, amp, left; };
    struct Slot { TrackedVoice v; int missing = 0; float low = 0.0f; int sincePick = 1000; };
    struct Cand { float hz = 0.0f, level = 0.0f; int hits = 0, waited = 0; bool fresh = false; };

    void filter(float x)
    {
        // Three cascaded complex one-poles per band (a gammatone-like response).
        for (int s = 0; s < 3; ++s)
        {
            float* __restrict re = re_[s];
            float* __restrict im = im_[s];
            const float* __restrict inR = s ? re_[s - 1] : nullptr;
            const float* __restrict inI = s ? im_[s - 1] : nullptr;
            for (int k = 0; k < kPad; ++k)
            {
                const float r = re[k] * pr_[k] - im[k] * pi_[k];
                const float i = re[k] * pi_[k] + im[k] * pr_[k];
                re[k] = r + (s ? inR[k] : x);
                im[k] = i + (s ? inI[k] : 0.0f);
            }
        }
    }

    int findPeaks(Peak* out)
    {
        float amp[kPad];
        for (int k = 0; k < kPad; ++k) amp[k] = gain_[k] * std::sqrt(re_[2][k] * re_[2][k] + im_[2][k] * im_[2][k]);
        std::memcpy(ampBefore_, amp_, sizeof(amp_));
        std::memcpy(amp_, amp, sizeof(amp_));
        const float floor = threshold_ * 0.12f;
        // Exact frequency in every band: how far its phase moved since the last look.
        float hz[kPad];
        for (int k = 0; k < kBands; ++k)
        {
            if (amp[k] < floor) { hz[k] = 0.0f; continue; }
            const float cr = re_[2][k] * prevRe_[k] + im_[2][k] * prevIm_[k];
            const float ci = im_[2][k] * prevRe_[k] - re_[2][k] * prevIm_[k];
            float turns = std::atan2(ci, cr) / 6.2831853f - fc_[k] * (float)kHop / fs_;
            turns -= std::floor(turns + 0.5f);
            hz[k] = fc_[k] + turns * fs_ / (float)kHop;
        }
        // A partial is either an amplitude peak, or a band that hears its own frequency and has a neighbour hearing
        // the same one: a quiet string sitting on the skirt of a loud one makes no peak of its own.
        int n = 0;
        for (int k = 1; k < kBands - 1 && n < kMaxPeaks; ++k)
        {
            if (hz[k] <= 0.0f) continue;
            const float off = std::fabs(hz[k] - fc_[k]);
            const bool peak = amp[k] >= amp[k - 1] && amp[k] > amp[k + 1] && off < 0.10f * fc_[k];
            const float tol = 0.014f * fc_[k];
            const bool below = std::fabs(hz[k - 1] - hz[k]) < tol, above = std::fabs(hz[k + 1] - hz[k]) < tol;
            if (!peak && (off > 0.034f * fc_[k] || !(below || above))) continue;
            if (n > 0 && std::fabs(out[n - 1].hz - hz[k]) < 1.5f * tol)        // same partial, seen by two bands
            {
                if (amp[k] > out[n - 1].amp) out[n - 1] = { hz[k], amp[k], amp[k] };
                continue;
            }
            out[n++] = { hz[k], amp[k], amp[k] };
        }
        std::memcpy(prevRe_, re_[2], sizeof(prevRe_));
        std::memcpy(prevIm_, im_[2], sizeof(prevIm_));
        return n;
    }

    struct Note { float hz, level, score; };

    // High harmonics reach their filters sooner than a low fundamental does. While something is still growing
    // an octave, a twelfth, ... below a new note, wait: it may only be a harmonic.
    bool rootStillRising(float hz, float level) const
    {
        for (int m = 2; m <= 6; ++m)
        {
            const float f = hz / (float)m;
            if (f < fc_[1]) break;
            const int k = std::min(kBands - 2, std::max(1, (int)std::lround(12.0f * std::log2(f / fc_[0]))));
            if (amp_[k] > 0.02f * level && amp_[k] > 1.03f * ampBefore_[k]) return true;
        }
        return false;
    }

    // Is there a voice already sounding at this pitch? Sounding notes are favoured, which stops flicker.
    bool sounding(float hz) const
    {
        for (const Slot& s : slots_) if (s.v.on && std::fabs(hz - s.v.hz) < 0.03f * hz) return true;
        return false;
    }

    // Is there a partial an octave, twelfth, ... below? Then this one is most likely that string's harmonic.
    static bool hasRoot(const Peak* p, int c)
    {
        for (int m = 2; m <= 5; ++m)
        {
            const float want = p[c].hz / (float)m;
            for (int j = 0; j < c; ++j)
                if (std::fabs(p[j].hz - want) < 0.018f * want && p[j].amp > 0.12f * p[c].amp) return true;
        }
        return false;
    }

    int pickNotes(Peak* p, int n, Note* out)
    {
        static const float weight[9] = { 0.0f, 1.0f, 0.95f, 0.9f, 0.85f, 0.7f, 0.6f, 0.5f, 0.4f };
        const int maxNotes = mono_ ? 1 : kVoices;
        int found = 0;
        float first = 0.0f, root = 0.0f;
        while (found < maxNotes)
        {
            int best = -1; float bestScore = 0.0f; int bestHit[9] = {0};
            for (int c = 0; c < n; ++c)
            {
                if (p[c].hz > 1400.0f) break;                             // peaks are in rising order
                if (p[c].left < 0.25f * p[c].amp) continue;               // already explained by a chosen note
                if (hasRoot(p, c)) continue;
                float score = 0.0f; int hit[9]; int misses = 0;
                for (int h = 1; h <= 8; ++h)
                {
                    hit[h] = -1;
                    const float want = p[c].hz * (float)h, tol = want * 0.022f + 2.0f;
                    float a = 0.0f;
                    for (int j = c; j < n; ++j)
                    {
                        if (p[j].hz < want - tol) continue;
                        if (p[j].hz > want + tol) break;
                        if (p[j].left > a) { a = p[j].left; hit[h] = j; }
                    }
                    if (hit[h] < 0 && h <= 3) ++misses;
                    // A weak fundamental must not gather other notes' strong harmonics.
                    score += weight[h] * std::min(a, 6.0f * p[c].left);
                }
                if (misses == 2) score *= 0.8f;
                if (sounding(p[c].hz)) score *= 1.15f;
                if (score > bestScore) { bestScore = score; best = c; std::memcpy(bestHit, hit, sizeof(hit)); }
            }
            if (best < 0) break;
            const float need = sounding(p[best].hz) ? 0.6f : 1.0f;
            if (bestScore < threshold_ * need) break;
            if (found == 0) { first = bestScore; root = p[best].amp; }
            // A chord tone whose harmonics were all shared still counts if its own fundamental is as strong as the first.
            else if (bestScore < first * 0.045f * need && p[best].left < 0.4f * root) break;
            // The whole harmonic series now belongs to this note. An octave or twelfth played above it is folded
            // into it: that costs a doubled note in a big chord, and buys a clean result on single strings.
            float energy = 0.0f;
            for (int h = 1; h <= 8; ++h)
                if (bestHit[h] >= 0) { Peak& q = p[bestHit[h]]; energy += q.left * q.left; q.left = 0.0f; }
            for (int h = 9; h <= 20; ++h)
            {
                const float want = p[best].hz * (float)h, tol = want * 0.018f + 2.0f;
                for (int j = best; j < n; ++j) if (std::fabs(p[j].hz - want) < tol) p[j].left = 0.0f;
            }
            out[found++] = { p[best].hz, std::sqrt(energy), bestScore };
        }
        // A louder harmonic can be chosen before its own root turns up: fold it back into the root.
        for (int i = 0; i < found; ++i)
            for (int j = 0; j < found; ++j)
            {
                const float ratio = out[i].hz / out[j].hz, h = std::floor(ratio + 0.5f);
                if (h < 2.0f || h > 8.0f || std::fabs(ratio - h) > 0.022f * h) continue;
                if ((h == 2.0f || h == 4.0f) && out[i].level > 2.5f * out[j].level) continue;     // a real octave above
                out[j].level = std::sqrt(out[j].level * out[j].level + out[i].level * out[i].level);
                out[i] = out[--found];
                i = -1;
                break;
            }
        return found;
    }

    void analyse()
    {
        Peak peaks[kMaxPeaks];
        Note notes[kVoices];
        const int np = findPeaks(peaks);
        const int nn = pickNotes(peaks, np, notes);
        bool used[kVoices] = {false};

        // 1. Sounding voices keep their own note, however it bends.
        for (Slot& s : slots_)
        {
            ++s.sincePick;
            if (!s.v.on) continue;
            int best = -1; float bestD = 0.055f;
            for (int i = 0; i < nn; ++i)
            {
                const float d = std::fabs(notes[i].hz / s.v.hz - 1.0f);
                if (!used[i] && d < bestD) { bestD = d; best = i; }
            }
            if (best >= 0)
            {
                used[best] = true;
                s.missing = 0;
                // Neighbouring strings make a quiet note's reading flutter by up to 25 cents: smooth that out,
                // but follow anything larger at once.
                const float off = std::fabs(notes[best].hz / s.v.hz - 1.0f);
                s.v.hz += std::min(0.45f, std::max(0.12f, 0.12f + 20.0f * (off - 0.018f))) * (notes[best].hz - s.v.hz);
                const float l = notes[best].level;
                if (l > s.low * 1.6f && l > threshold_ && s.sincePick > 45 && jump_ < 30) { ++s.v.picks; s.sincePick = 0; s.low = l; }
                s.low = std::min(l, s.low + 0.01f * (l - s.low) + 1.0e-7f);
                if (s.sincePick < 20) s.low = std::max(s.low, l);      // still rising after the pick
                s.v.level += (l > s.v.level ? 0.5f : 0.12f) * (l - s.v.level);
            }
            else
            {
                s.v.level *= 0.93f;
                if (++s.missing > (mono_ && nn > 0 ? 3 : 16)) { s.v.on = false; s.v.level = 0.0f; }
            }
        }

        // 2. New notes start once they have held still for a few looks.
        for (Cand& c : cands_) c.fresh = false;
        for (int i = 0; i < nn; ++i)
        {
            if (used[i]) continue;
            Cand* c = nullptr;
            for (Cand& q : cands_) if (q.hits > 0 && std::fabs(notes[i].hz / q.hz - 1.0f) < 0.025f) { c = &q; break; }
            if (c == nullptr)
            {
                for (Cand& q : cands_) if (q.hits == 0) { c = &q; break; }
                if (c == nullptr) continue;
                c->hits = 0; c->waited = 0;
            }
            c->hz = notes[i].hz; c->level = notes[i].level; c->fresh = true;
            if (c->hits < kConfirm - 1 || c->waited > kMaxWait || !rootStillRising(c->hz, c->level)) ++c->hits;
            else ++c->waited;
            if (c->hits >= kConfirm) { start(*c); c->hits = 0; c->fresh = false; }
        }
        for (Cand& c : cands_) if (!c.fresh) c.hits = 0;
    }

    void start(const Cand& c)
    {
        Slot* s = nullptr;
        if (mono_)                                              // legato: the one voice moves to the new note
        {
            s = &slots_[0];
            for (int i = 1; i < kVoices; ++i) if (slots_[i].v.on) { slots_[i].v.on = false; slots_[i].v.level = 0.0f; }
        }
        else
        {
            for (Slot& q : slots_) if (!q.v.on && (s == nullptr || q.sincePick > s->sincePick)) s = &q;
            if (s == nullptr) for (Slot& q : slots_) if (s == nullptr || q.v.level < s->v.level) s = &q;
        }
        s->v.on = true; s->v.hz = c.hz; s->v.level = c.level; ++s->v.picks;
        s->missing = 0; s->sincePick = 0; s->low = c.level;
    }

    static constexpr int kConfirm = 4, kMaxWait = 14;
    float fs_ = 11025.0f, threshold_ = 0.01f;
    bool  mono_ = false;
    alignas(16) float pr_[kPad], pi_[kPad], re_[3][kPad], im_[3][kPad], prevRe_[kPad], prevIm_[kPad], gain_[kPad], fc_[kPad], amp_[kPad], ampBefore_[kPad];
    float b0_[2], b1_[2], a1_[2], a2_[2], z_[2][2];
    int   decim_ = 0, hop_ = 0, jump_ = 1000;
    float fast_ = 0.0f, slow_ = 0.0f;
    Slot  slots_[kVoices];
    Cand  cands_[8];
};

} // namespace g2s
