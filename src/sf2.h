// sf2.h - a small SoundFont 2 reader and player for the Sounds layer.
//
// SoundFontFile reads a font's tables (names, zones, generators) and remembers where its sample data is.
// loadPreset() then reads only the samples one preset uses, so large fonts open quickly and use little memory.
// Both do file I/O and allocate: constructor, prepare() or loader thread only.
//
// Player is the audio-thread half: notes are started by the note tracker and keep following the string's pitch.
// Supported: key/velocity ranges, layers, loops, root/tuning/scale, volume envelope, attenuation, pan and
// the fixed filter cutoff. Not supported: modulators, the modulation envelope, SF2 LFOs, compressed .sf3 fonts.
// SPDX-License-Identifier: MIT
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

namespace g2s {

struct SfZone
{
    int keyLo = 0, keyHi = 127, velLo = 0, velHi = 127;
    uint32_t start = 0, end = 0, loopStart = 0, loopEnd = 0;    // in SfPreset::data
    bool  loop = false, loopUntilRelease = false;
    float root = 60.0f, tune = 0.0f, scale = 1.0f, rate = 44100.0f;     // tune in semitones
    float gain = 1.0f, pan = 0.0f, cutoff = 20000.0f;
    float attack = 0.001f, hold = 0.0f, decay = 0.001f, sustain = 1.0f, release = 0.01f, delay = 0.0f;
};

struct SfPreset
{
    std::vector<SfZone>  zones;
    std::vector<int16_t> data;
};

class SoundFontFile
{
public:
    static constexpr size_t kMaxSamples = 32u * 1024u * 1024u;      // 64 MB per loaded sound

    std::string path, name;
    std::vector<std::string> presetNames;                           // in bank, program order
    int count() const { return (int)presetNames.size(); }

    bool open(const std::string& file)
    {
        path = file;
        std::unique_ptr<std::FILE, int (*)(std::FILE*)> f(std::fopen(file.c_str(), "rb"), &std::fclose);
        if (!f) return false;
        uint8_t h[12];
        if (std::fread(h, 1, 12, f.get()) != 12 || std::memcmp(h, "RIFF", 4) || std::memcmp(h + 8, "sfbk", 4)) return false;
        long pos = 12;
        while (std::fseek(f.get(), pos, SEEK_SET) == 0 && std::fread(h, 1, 12, f.get()) == 12)
        {
            const uint32_t size = u32(h + 4);
            if (std::memcmp(h, "LIST", 4) == 0 && size >= 4)
            {
                if (std::memcmp(h + 8, "sdta", 4) == 0 && !findSamples(f.get(), pos + 12, size - 4)) return false;
                if (std::memcmp(h + 8, "pdta", 4) == 0 && !readTables(f.get(), pos + 12, size - 4)) return false;
            }
            const long next = pos + 8 + (long)size + (long)(size & 1u);
            if (next <= pos) return false;
            pos = next;
        }
        if (smplSize_ == 0 || phdr_.size() < 2 || inst_.size() < 2 || shdr_.empty()) return false;
        order_.clear(); presetNames.clear();
        for (size_t i = 0; i + 1 < phdr_.size(); ++i) order_.push_back((int)i);
        std::sort(order_.begin(), order_.end(), [this](int a, int b) {
            const Phdr& x = phdr_[(size_t)a]; const Phdr& y = phdr_[(size_t)b];
            return x.bank != y.bank ? x.bank < y.bank : x.program < y.program; });
        for (int i : order_) presetNames.push_back(phdr_[(size_t)i].name);
        return true;
    }

    std::unique_ptr<SfPreset> loadPreset(int index) const
    {
        if (index < 0 || index >= count()) return nullptr;
        std::unique_ptr<std::FILE, int (*)(std::FILE*)> f(std::fopen(path.c_str(), "rb"), &std::fclose);
        if (!f) return nullptr;
        auto out = std::make_unique<SfPreset>();
        std::vector<int64_t> where(shdr_.size(), -1);              // sample id -> offset in out->data
        const size_t p = (size_t)order_[(size_t)index];
        Gens pGlobal = zeroGens();
        for (uint32_t b = phdr_[p].bag; b < phdr_[p + 1].bag && b + 1 < pbag_.size(); ++b)
        {
            Gens pg = pGlobal; int instId = -1;
            applyGens(pgen_, pbag_[b], pbag_[b + 1], pg, 41, instId);
            if (instId < 0) { if (b == phdr_[p].bag) pGlobal = pg; continue; }
            if ((size_t)instId + 1 >= inst_.size()) continue;
            Gens iGlobal = defaultGens();
            for (uint32_t ib = inst_[(size_t)instId]; ib < inst_[(size_t)instId + 1] && ib + 1 < ibag_.size(); ++ib)
            {
                Gens ig = iGlobal; int sampleId = -1;
                applyGens(igen_, ibag_[ib], ibag_[ib + 1], ig, 53, sampleId);
                if (sampleId < 0) { if (ib == inst_[(size_t)instId]) iGlobal = ig; continue; }
                if ((size_t)sampleId >= shdr_.size() || out->zones.size() >= 512) continue;
                addZone(*out, f.get(), where, pg, ig, (size_t)sampleId);
            }
        }
        return out->zones.empty() ? nullptr : std::move(out);
    }

private:
    struct Phdr { std::string name; uint16_t program, bank; uint32_t bag; };
    struct Shdr { uint32_t start, end, loopStart, loopEnd, rate; uint8_t root; int8_t cents; uint16_t type; };
    struct Gen { uint16_t op; uint16_t amount; };
    struct Gens { int16_t v[61]; int keyLo = 0, keyHi = 127, velLo = 0, velHi = 127; };

    static uint16_t u16(const uint8_t* p) { return (uint16_t)(p[0] | (p[1] << 8)); }
    static uint32_t u32(const uint8_t* p) { return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24); }
    static Gens zeroGens() { Gens g; std::memset(g.v, 0, sizeof(g.v)); return g; }
    static Gens defaultGens()
    {
        Gens g = zeroGens();
        g.v[8] = 13500;
        for (int i : { 33, 34, 35, 36, 38 }) g.v[i] = -12000;
        g.v[56] = 100; g.v[58] = -1;
        return g;
    }

    bool findSamples(std::FILE* f, long pos, uint32_t size)
    {
        const long stop = pos + (long)size;
        uint8_t h[8];
        while (pos + 8 <= stop && std::fseek(f, pos, SEEK_SET) == 0 && std::fread(h, 1, 8, f) == 8)
        {
            const uint32_t n = u32(h + 4);
            if (std::memcmp(h, "smpl", 4) == 0) { smplPos_ = pos + 8; smplSize_ = n / 2; return true; }
            pos += 8 + (long)n + (long)(n & 1u);
        }
        return false;
    }

    bool readTables(std::FILE* f, long pos, uint32_t size)
    {
        if (size > 64u * 1024u * 1024u) return false;
        std::vector<uint8_t> d(size);
        if (std::fseek(f, pos, SEEK_SET) != 0 || std::fread(d.data(), 1, size, f) != size) return false;
        size_t i = 0;
        while (i + 8 <= d.size())
        {
            const uint8_t* id = &d[i]; const size_t n = u32(id + 4);
            if (i + 8 + n > d.size()) return false;
            const uint8_t* p = id + 8;
            auto is = [&](const char* s) { return std::memcmp(id, s, 4) == 0; };
            if (is("phdr")) for (size_t k = 0; k + 38 <= n; k += 38) phdr_.push_back({ text(p + k), u16(p + k + 20), u16(p + k + 22), u16(p + k + 24) });
            else if (is("pbag")) for (size_t k = 0; k + 4 <= n; k += 4) pbag_.push_back(u16(p + k));
            else if (is("pgen")) for (size_t k = 0; k + 4 <= n; k += 4) pgen_.push_back({ u16(p + k), u16(p + k + 2) });
            else if (is("inst")) for (size_t k = 0; k + 22 <= n; k += 22) inst_.push_back(u16(p + k + 20));
            else if (is("ibag")) for (size_t k = 0; k + 4 <= n; k += 4) ibag_.push_back(u16(p + k));
            else if (is("igen")) for (size_t k = 0; k + 4 <= n; k += 4) igen_.push_back({ u16(p + k), u16(p + k + 2) });
            else if (is("shdr")) for (size_t k = 0; k + 46 <= n; k += 46)
                shdr_.push_back({ u32(p + k + 20), u32(p + k + 24), u32(p + k + 28), u32(p + k + 32), u32(p + k + 36), p[k + 40], (int8_t)p[k + 41], u16(p + k + 44) });
            i += 8 + n + (n & 1u);
        }
        return true;
    }

    static std::string text(const uint8_t* p)
    {
        std::string s;
        for (int i = 0; i < 20 && p[i]; ++i) s += (p[i] >= 32 && p[i] < 127) ? (char)p[i] : ' ';
        while (!s.empty() && s.back() == ' ') s.pop_back();
        return s.empty() ? "Untitled" : s;
    }

    static void applyGens(const std::vector<Gen>& gen, uint32_t from, uint32_t to, Gens& g, int linkOp, int& link)
    {
        for (uint32_t i = from; i < to && i < gen.size(); ++i)
        {
            const int op = gen[i].op; const uint16_t a = gen[i].amount;
            if (op == linkOp) { link = a; return; }                 // anything after the link is ignored
            if (op == 43) { g.keyLo = a & 0xff; g.keyHi = a >> 8; }
            else if (op == 44) { g.velLo = a & 0xff; g.velHi = a >> 8; }
            else if (op < 61) g.v[op] = (int16_t)a;
        }
    }

    void addZone(SfPreset& out, std::FILE* f, std::vector<int64_t>& where, const Gens& pg, const Gens& ig, size_t id) const
    {
        const Shdr& s = shdr_[id];
        if ((s.type & 0x8010) != 0 || s.end <= s.start || s.end > smplSize_ || s.rate < 400) return;   // ROM or compressed
        SfZone z;
        z.keyLo = std::max(pg.keyLo, ig.keyLo); z.keyHi = std::min(pg.keyHi, ig.keyHi);
        z.velLo = std::max(pg.velLo, ig.velLo); z.velHi = std::min(pg.velHi, ig.velHi);
        if (z.keyLo > z.keyHi || z.velLo > z.velHi) return;
        const uint32_t len = s.end - s.start;
        if (where[id] < 0)
        {
            const size_t at = out.data.size();
            if (at + len + 4 > kMaxSamples) return;
            out.data.resize(at + len + 4, 0);
            if (std::fseek(f, smplPos_ + (long)s.start * 2, SEEK_SET) != 0 || std::fread(&out.data[at], 2, len, f) != len) { out.data.resize(at); return; }
            where[id] = (int64_t)at;
        }
        const int64_t base = where[id];
        auto place = [&](uint32_t v, int fine, int coarse) {
            const int64_t p = (int64_t)v - (int64_t)s.start + ig.v[fine] + 32768 * (int64_t)ig.v[coarse];
            return (uint32_t)(base + std::min<int64_t>(std::max<int64_t>(p, 0), len)); };
        z.start = place(s.start, 0, 4); z.end = place(s.end, 1, 12);
        z.loopStart = place(s.loopStart, 2, 45); z.loopEnd = place(s.loopEnd, 3, 50);
        const int mode = ig.v[54] & 3;
        z.loop = (mode == 1 || mode == 3) && z.loopEnd > z.loopStart + 4;
        z.loopUntilRelease = mode == 3;
        if (z.end <= z.start + 4) return;
        auto sum = [&](int op) { return (float)ig.v[op] + (float)pg.v[op]; };
        auto secs = [&](int op, float maxS) { return std::min(maxS, std::pow(2.0f, sum(op) / 1200.0f)); };
        z.root = ig.v[58] >= 0 ? (float)ig.v[58] : (s.root <= 127 ? (float)s.root : 60.0f);
        z.scale = sum(56) / 100.0f;
        z.tune = sum(51) + (sum(52) + (float)s.cents) / 100.0f;
        z.rate = (float)s.rate;
        z.gain = std::pow(10.0f, -std::max(0.0f, sum(48)) * 0.4f / 200.0f);    // 0.4: how players in the wild read it
        z.pan = std::min(1.0f, std::max(-1.0f, sum(17) / 500.0f));
        z.cutoff = std::min(20000.0f, 8.176f * std::pow(2.0f, sum(8) / 1200.0f));
        z.delay = secs(33, 5.0f); z.attack = secs(34, 20.0f); z.hold = secs(35, 20.0f); z.decay = secs(36, 60.0f); z.release = secs(38, 20.0f);
        z.sustain = std::pow(10.0f, -std::min(1440.0f, std::max(0.0f, sum(37))) / 200.0f);
        out.zones.push_back(z);
    }

    long smplPos_ = 0; uint32_t smplSize_ = 0;
    std::vector<Phdr> phdr_; std::vector<uint32_t> pbag_, inst_, ibag_;
    std::vector<Gen> pgen_, igen_; std::vector<Shdr> shdr_; std::vector<int> order_;
};

class SfPlayer
{
public:
    static constexpr int kPoly = 28, kLayers = 4;

    void prepare(float sr) { sr_ = sr; reset(); }
    void reset() { for (V& v : v_) v.active = false; }
    // The old sound's notes point into its sample data: call this before it is handed back.
    void setPreset(const SfPreset* p) { reset(); preset_ = p; }

    // note: exact MIDI note number, may be fractional. attack / release: seconds added by the panel knobs.
    void noteOn(int id, float note, int velocity, float attack)
    {
        noteOff(id);
        if (preset_ == nullptr) return;
        const int key = std::min(127, std::max(0, (int)std::lround(note)));
        int layers = 0;
        for (const SfZone& z : preset_->zones)
        {
            if (key < z.keyLo || key > z.keyHi || velocity < z.velLo || velocity > z.velHi) continue;
            V* v = nullptr;
            for (V& q : v_) if (!q.active) { v = &q; break; }
            if (v == nullptr) for (V& q : v_) if (v == nullptr || q.env * (q.held ? 4.0f : 1.0f) < v->env * (v->held ? 4.0f : 1.0f)) v = &q;
            *v = V();
            v->active = v->held = true; v->z = &z; v->id = id; v->pos = (double)z.start;
            const float vel = (float)velocity / 127.0f, angle = (z.pan + 1.0f) * 0.7853982f;
            v->gl = z.gain * vel * vel * std::cos(angle) * 1.2f; v->gr = z.gain * vel * vel * std::sin(angle) * 1.2f;
            v->stage = 0; v->timer = z.delay; v->attack = std::max(z.attack, attack);
            v->lp = 1.0f - std::exp(-6.2831853f * std::min(z.cutoff, 0.45f * sr_) / sr_);
            setPitch(*v, note);
            if (++layers >= kLayers) break;
        }
    }
    void bend(int id, float note) { for (V& v : v_) if (v.active && v.held && v.id == id) setPitch(v, note); }
    void noteOff(int id) { for (V& v : v_) if (v.active && v.held && v.id == id) { v.held = false; v.stage = 4; } }

    // Adds n (<= 64) samples. release: seconds; the longer of this and the font's own is used.
    void render(float* l, float* r, int n, float release)
    {
        for (V& v : v_)
        {
            if (!v.active) continue;
            const SfZone& z = *v.z;
            const float from = v.env;
            advance(v, (float)n / sr_, release);
            const float step = (v.env - from) / (float)n;
            float e = from;
            const int16_t* d = preset_->data.data();
            const bool looping = z.loop && (v.held || !z.loopUntilRelease);
            const double loopLen = (double)(z.loopEnd - z.loopStart), stop = (double)z.end;
            for (int i = 0; i < n; ++i)
            {
                if (looping) { while (v.pos >= (double)z.loopEnd) v.pos -= loopLen; }
                else if (v.pos >= stop) { v.active = false; break; }
                const uint32_t p = (uint32_t)v.pos;
                const float fr = (float)(v.pos - (double)p);
                uint32_t q = p + 1;
                if (looping && q >= z.loopEnd) q = z.loopStart;
                const float s = ((float)d[p] + ((float)d[q] - (float)d[p]) * fr) * (1.0f / 32768.0f);
                v.f1 += v.lp * (s - v.f1);
                e += step;
                l[i] += v.f1 * e * v.gl; r[i] += v.f1 * e * v.gr;
                v.pos += v.inc;
            }
            if (v.stage == 4 && v.env < 1.0e-4f) v.active = false;
        }
    }

private:
    struct V
    {
        bool active = false, held = false; const SfZone* z = nullptr; int id = -1;
        double pos = 0, inc = 1; float gl = 0, gr = 0, env = 0, timer = 0, attack = 0, lp = 1, f1 = 0; int stage = 0;
    };
    void setPitch(V& v, float note)
    {
        const SfZone& z = *v.z;
        v.inc = std::min(16.0, (double)(std::pow(2.0f, ((note - z.root) * z.scale + z.tune) / 12.0f) * z.rate / sr_));
    }
    void advance(V& v, float dt, float release)
    {
        const SfZone& z = *v.z;
        switch (v.stage)
        {
            case 0: v.timer -= dt; if (v.timer <= 0.0f) v.stage = 1; break;
            case 1: v.env += dt / std::max(0.001f, v.attack); if (v.env >= 1.0f) { v.env = 1.0f; v.stage = 2; v.timer = z.hold; } break;
            case 2: v.timer -= dt; if (v.timer <= 0.0f) v.stage = 3; break;
            case 3: if (v.env > z.sustain) v.env = std::max(z.sustain, v.env * std::pow(10.0f, -5.0f * dt / std::max(0.005f, z.decay))); break;
            default: v.env *= std::pow(10.0f, -4.0f * dt / std::max(0.01f, std::max(release, z.release))); break;
        }
    }
    const SfPreset* preset_ = nullptr;
    V v_[kPoly];
    float sr_ = 44100.0f;
};

} // namespace g2s
