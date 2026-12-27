// Guitar2Synth - turns a guitar on an MPC audio track into a polyphonic synthesizer. By ECHOSCAPE.
//
// Signal flow
// -----------
//   guitar (L+R) ─ Input ─┬─► note tracker: up to six strings, exact pitch and level   (tracker.h)
//                         │        │
//                         │        ├─► synth voices: 3 oscillators ► filter ► level ─┐ (voice.h)
//                         │        │                                                 │
//                         ├─► "Gtr Filter": the guitar itself through that filter ───┤
//                         │        │                                                 ▼
//                         │        │                                               Talk (vowels)
//                         │        └─► SoundFont notes ─ Tone ───────────────────────┤ (sf2.h)
//                         └─► Guitar level ── Guitar FX on ──────────────────────────┤
//                                   │                                                ▼
//                                   │                        Drive ► Chorus ► Delay ► Reverb   (fx.h)
//                                   └── Guitar FX off ───────────────────────────────┴──► Output
//
// It is an effect because only effects hear a track's audio. Effects receive no MIDI, so the plugin finds the
// notes itself. Pitch is followed continuously from the string, so bends and vibrato carry through.
//
// SPDX-License-Identifier: MIT
#include "mpc_plugin.h"
#include "dsp/math.h"
#include "dsp/smoother.h"
#include "dsp/tempo.h"
#include "fx.h"
#include "sf2.h"
#include "tracker.h"
#include "bass.h"
#include "voice.h"

#include <chrono>
#include <initializer_list>
#include <mutex>
#include <thread>
#include <utility>
#ifdef _WIN32
  #include <windows.h>
#else
  #include <dirent.h>
#endif

namespace {

using namespace mpc::dsp;

// Order and ids are permanent once projects use them: add new parameters at the end.
enum ParamIndex
{
    kOutput = 0, kInput, kGate, kMode, kGuitar, kSynth, kSounds, kGuitarFx,
    kWave1, kPitch1, kLevel1, kWave2, kPitch2, kLevel2, kWave3, kPitch3, kLevel3, kDetune, kWidth, kGlide,
    kDynamics, kAttack, kRelease, kHold, kSpread,
    kFilter, kCutoff, kReso, kEnvAmt, kEnvAttack, kEnvDecay, kKeyTrack, kGtrFilter,
    kTalk, kVowel, kTalkEnv,
    kLfoWave, kLfoSync, kLfoRate, kLfoDiv, kLfoPitch, kLfoCutoff, kLfoVolume, kLfoShape,
    kFont, kSound, kSfOctave, kSfAttack, kSfRelease, kSfTone, kSfBend,
    kDriveType, kDrive, kDriveTone, kDriveMix,
    kChorus, kChorusRate, kChorusDepth,
    kDelaySync, kDelayTime, kDelayDiv, kFeedback, kDelayTone, kPingPong, kDelay,
    kDecay, kDamp, kReverb,
    kNumParams
};
enum Mode { kPoly = 0, kMono, kBass };

mpc::PluginInfo makeInfo()
{
    mpc::PluginInfo i;
    i.name = "Guitar2Synth"; i.vendor = "ECHOSCAPE"; i.uniqueId = MPC_FOURCC('E', 'c', 'G', '2');
    i.version = 1200; i.isInstrument = false; i.numInputs = 2; i.numOutputs = 2;
    return i;
}

std::vector<std::string> listSf2(const std::string& dir)
{
    std::vector<std::string> out;
    auto add = [&](const std::string& n) {
        if (n.size() < 5 || n[0] == '.') return;
        std::string e = n.substr(n.size() - 4);
        for (char& c : e) c = (char)std::tolower((unsigned char)c);
        if (e == ".sf2") out.push_back(n); };
#ifdef _WIN32
    WIN32_FIND_DATAA fd; HANDLE h = FindFirstFileA((dir + "/*").c_str(), &fd);
    if (h != INVALID_HANDLE_VALUE) { do add(fd.cFileName); while (FindNextFileA(h, &fd)); FindClose(h); }
#else
    if (DIR* d = opendir(dir.c_str())) { while (dirent* e = readdir(d)) add(e->d_name); closedir(d); }
#endif
    std::sort(out.begin(), out.end());
    return out;
}

const char* const kStarter = "Echoscape Starter.sf2";
constexpr int kMaxFonts = 64, kSynthVoices = 8, kSlice = 64;

} // namespace

class Guitar2Synth : public mpc::Plugin
{
public:
    Guitar2Synth() : mpc::Plugin(makeInfo())
    {
        scanFonts();
        const std::vector<std::string> waves = { "Saw", "Square", "Pulse", "Triangle", "Sine", "Super Saw", "Organ", "Noise" };
        using namespace mpc;
        // Levels and tracking
        addParam(floatParam("output", "Output", -36, 12, 0, "dB", 1));
        addParam(floatParam("input", "Input", -12, 30, 0, "dB", 1));          // into the tracker, filter and dry path
        addParam(floatParam("gate", "Gate", -65, -20, -42, "dB", 0));         // quieter than this is not a note
        addParam(choiceParam("mode", "Tracking", { "Poly", "Mono", "Bass" }, 0));     // Bass is last: projects store the number
        addParam(floatParam("guitar", "Guitar", 0, 100, 0, "%", 0));
        addParam(floatParam("synth", "Synth", 0, 100, 80, "%", 0));
        addParam(floatParam("sounds", "SoundFont", 0, 100, 0, "%", 0));
        addParam(boolParam("gtrfx", "Guitar FX", true));                      // guitar through the effects, or around them
        // Oscillators
        addParam(choiceParam("wave1", "Wave 1", waves, 0));
        addParam(intParam("pitch1", "Pitch 1", -24, 24, 0, "st"));
        addParam(floatParam("level1", "Level 1", 0, 100, 80, "%", 0));
        addParam(choiceParam("wave2", "Wave 2", waves, 0));
        addParam(intParam("pitch2", "Pitch 2", -24, 24, 0, "st"));
        addParam(floatParam("level2", "Level 2", 0, 100, 60, "%", 0));
        addParam(choiceParam("wave3", "Wave 3", waves, 1));
        addParam(intParam("pitch3", "Pitch 3", -24, 24, -12, "st"));
        addParam(floatParam("level3", "Level 3", 0, 100, 0, "%", 0));
        addParam(floatParam("detune", "Detune", 0, 50, 8, "ct", 1));          // 2 up, 3 down
        addParam(floatParam("width", "Width", 5, 95, 30, "%", 0));            // the Pulse wave's width
        addParam(floatParam("glide", "Glide", 0, 1000, 0, "ms", 0, 0.4f));
        // Level
        addParam(floatParam("dynamics", "Dynamics", 0, 100, 70, "%", 0));     // 0 = organ-like, 100 = like the string
        addParam(logParam("attack", "Attack", 1, 3000, 3, "ms", 0));
        addParam(logParam("release", "Release", 10, 6000, 120, "ms", 0));
        addParam(boolParam("hold", "Hold", false));                           // notes ring until the next phrase
        addParam(floatParam("spread", "Spread", 0, 100, 40, "%", 0));
        // Filter
        addParam(choiceParam("filter", "Filter", { "LP24", "LP12", "BP", "HP" }, 0));
        addParam(logParam("cutoff", "Cutoff", 40, 16000, 2400, "Hz", 0));
        addParam(floatParam("reso", "Reso", 0, 100, 20, "%", 0));
        addParam(floatParam("envamt", "Env Amt", -100, 100, 25, "%", 0));     // 100 % = five octaves
        addParam(logParam("envatk", "Env Attack", 1, 2000, 2, "ms", 0));
        addParam(logParam("envdec", "Env Decay", 20, 6000, 350, "ms", 0));
        addParam(floatParam("keytrack", "Key Track", 0, 100, 40, "%", 0));
        addParam(floatParam("gtrfilt", "Gtr Filter", 0, 100, 0, "%", 0));     // the guitar itself through the filter
        // Talk
        addParam(floatParam("talk", "Talk", 0, 100, 0, "%", 0));
        addParam(floatParam("vowel", "Vowel", 0, 100, 0, "", 0));
        addParam(floatParam("talkenv", "Talk Env", -100, 100, 0, "%", 0));    // picking moves the vowel
        // LFO
        addParam(choiceParam("lfowave", "LFO Wave", { "Sine", "Triangle", "Ramp", "Square", "Random" }, 0));
        addParam(boolParam("lfosync", "LFO Sync", false));
        addParam(logParam("lforate", "LFO Rate", 0.05f, 20, 4.5f, "Hz", 2));
        addParam(choiceParam("lfodiv", "LFO Div", divisionNames(), kDivisionEighth));
        addParam(floatParam("lfopitch", "LFO Pitch", 0, 1200, 0, "ct", 0, 0.35f));
        addParam(floatParam("lfocut", "LFO Cutoff", 0, 100, 0, "%", 0));
        addParam(floatParam("lfovol", "LFO Volume", 0, 100, 0, "%", 0));
        addParam(floatParam("lfoshape", "LFO Shape", 0, 100, 0, "%", 0));     // pulse width and vowel
        // SoundFont
        addParam(intParam("font", "Font", 1, std::max(1, (int)fonts_.size()), 1));
        addParam(floatParam("sound", "Sound", 0, 1, 0, "", 3));               // the knob spans however many the font has
        addParam(intParam("sfoct", "SF Octave", -3, 3, 0));
        addParam(logParam("sfatk", "SF Attack", 1, 3000, 1, "ms", 0));
        addParam(logParam("sfrel", "SF Release", 10, 6000, 250, "ms", 0));
        addParam(logParam("sftone", "SF Tone", 200, 18000, 18000, "Hz", 0));
        addParam(choiceParam("sfbend", "SF Pitch", { "Follow", "Fixed" }, 0));    // follow bends, or stay in tune
        // Effects
        addParam(choiceParam("drvtype", "Drive Type", { "Warm", "Tube", "Fuzz", "Fold", "Crush" }, 0));
        addParam(floatParam("drive", "Drive", 0, 100, 30, "%", 0));
        addParam(floatParam("drvtone", "Drive Tone", 0, 100, 65, "%", 0));
        addParam(floatParam("drvmix", "Drive Mix", 0, 100, 0, "%", 0));
        addParam(floatParam("chorus", "Chorus", 0, 100, 0, "%", 0));
        addParam(logParam("chrate", "Chorus Rate", 0.05f, 8, 0.7f, "Hz", 2));
        addParam(floatParam("chdepth", "Chorus Dep", 0, 100, 50, "%", 0));
        addParam(boolParam("dlsync", "Delay Sync", true));
        addParam(logParam("dltime", "Delay Time", 20, 2500, 380, "ms", 0));
        addParam(choiceParam("dldiv", "Delay Div", divisionNames(), 9));
        addParam(floatParam("dlfb", "Feedback", 0, 98, 35, "%", 0));
        addParam(floatParam("dltone", "Delay Tone", 0, 100, 60, "%", 0));
        addParam(boolParam("pingpong", "Ping Pong", false));
        addParam(floatParam("delay", "Delay", 0, 100, 0, "%", 0));
        addParam(logParam("rvdecay", "Rev Decay", 0.2f, 20, 2.2f, "s", 1));
        addParam(floatParam("rvdamp", "Rev Damp", 0, 100, 40, "%", 0));
        addParam(floatParam("reverb", "Reverb", 0, 100, 0, "%", 0));
        addPresets();
        g2s::sineTable();
        loader_ = std::thread([this] { while (!quit_.load()) { std::this_thread::sleep_for(std::chrono::milliseconds(20)); loadWanted(); } });
    }

    ~Guitar2Synth() override
    {
        quit_ = true;
        if (loader_.joinable()) loader_.join();
        delete pending_.load(); delete trash_.load(); delete current_;
    }

    void prepare(double sampleRate, int) override
    {
        sr_ = (float)sampleRate;
        loadWanted();                                               // so a project or a bounce starts with its sound ready
        tracker_.prepare(sr_); bass_.prepare(sr_);
        for (auto& v : voices_) v.prepare(sr_);
        sf_.prepare(sr_); talk_.prepare(sr_); chorus_.prepare(sr_); delay_.prepare(sr_); reverb_.prepare(sr_);
        for (SVF& f : gtrFilter_) f.setSampleRate(sr_);
        for (Smoother* s : { &gInput_, &gGuitar_, &gSynth_, &gSounds_, &gOut_ }) s->setTime(12.0f, sampleRate);
    }

    void reset() override
    {
        tracker_.reset(); bass_.reset();
        bassMode_ = getInt(kMode) == kBass;
        for (auto& v : voices_) v.kill();
        for (Slot& s : slots_) s = Slot();
        for (int i = 0; i < g2s::kVoices; ++i) slots_[i].picks = heardVoice(i).picks;
        sf_.reset(); talk_.prepare(sr_); drive_.reset(); chorus_.reset(); delay_.reset(); reverb_.reset();
        for (SVF& f : gtrFilter_) f.reset();
        lfoPhase_ = 0.0f; follow_ = 0.0f; talkEnv_ = 0.0f; sfFade_ = 1.0f; sfLp_[0] = sfLp_[1] = 0.0f; lastHz_ = 0.0f;
        gInput_.snap(dbToGain(get(kInput))); gGuitar_.snap(get(kGuitar) * 0.01f); gSynth_.snap(get(kSynth) * 0.01f);
        gSounds_.snap(get(kSounds) * 0.01f); gOut_.snap(dbToGain(get(kOutput)));
    }

    // Bass says which instrument is plugged in, so choosing another preset must not switch it off. A saved project
    // restores its own mode after its preset number, and the switch on the panel changes the mode alone.
    void parameterChanged(int index, float plain) override
    {
        if (index != kMode) return;
        const bool byPreset = modeProgram_.exchange(currentProgram()) != currentProgram();
        const int mode = (int)std::lround(plain), before = modeNow_.exchange(mode);
        if (byPreset && before == kBass && mode != kBass) set(kMode, (float)kBass);
    }

    void process(mpc::ProcessContext& ctx) override
    {
        swapSound();
        readPanel(ctx);
        int done = 0;
        while (done < ctx.numFrames)
        {
            const int n = std::min(ctx.numFrames - done, kSlice - sliceAt_);
            slice(ctx, done, n);
            done += n;
            sliceAt_ = (sliceAt_ + n) % kSlice;
        }
    }

    bool formatValue(int index, float plain, std::string& out) override
    {
        if (index == kFont)
        {
            const int i = (int)std::lround(plain) - 1;
            out = i >= 0 && i < (int)fonts_.size() ? fonts_[(size_t)i].name : "No fonts";
            return true;
        }
        if (index == kSound)
        {
            const g2s::SoundFontFile* f = font(getInt(kFont) - 1);
            out = f ? f->presetNames[(size_t)soundIndex(*f, plain)] : "-";
            return true;
        }
        if ((index == kPitch1 || index == kPitch2 || index == kPitch3 || index == kSfOctave) && plain > 0.5f)
        { out = "+" + std::to_string((int)std::lround(plain)); return true; }
        if (index == kVowel)
        {
            static const char* const v[9] = { "A", "A-E", "E", "E-I", "I", "I-O", "O", "O-U", "U" };
            out = v[clamp((int)std::lround(plain * 0.08f), 0, 8)];
            return true;
        }
        return false;
    }

    // The font and sound are also saved by name, so adding files later does not change an old project.
    void saveExtraState(std::vector<uint8_t>& out) override
    {
        const g2s::SoundFontFile* f = font(getInt(kFont) - 1);
        if (f == nullptr) return;
        const std::string t = "g2s1\n" + f->name + "\n" + f->presetNames[(size_t)soundIndex(*f, get(kSound))] + "\n";
        out.assign(t.begin(), t.end());
    }
    void loadExtraState(const uint8_t* data, size_t size) override
    {
        if (data == nullptr || size > 4096) return;
        const std::string t((const char*)data, size);
        const size_t a = t.find('\n'), b = a == std::string::npos ? a : t.find('\n', a + 1);
        const size_t c = b == std::string::npos ? b : t.find('\n', b + 1);
        if (c == std::string::npos || t.compare(0, a, "g2s1") != 0) return;
        const std::string fontName = t.substr(a + 1, b - a - 1), sound = t.substr(b + 1, c - b - 1);
        for (size_t i = 0; i < fonts_.size(); ++i)
        {
            if (fonts_[i].name != fontName) continue;
            const int old = soundIndex(fonts_[i], get(kSound));
            set(kFont, (float)i + 1.0f);
            if (fonts_[i].presetNames[(size_t)old] == sound) return;
            for (int k = 0; k < fonts_[i].count(); ++k)
                if (fonts_[i].presetNames[(size_t)k] == sound) { set(kSound, ((float)k + 0.5f) / (float)fonts_[i].count()); return; }
            return;
        }
    }

private:
    struct Slot { bool on = false; unsigned picks = 0; float hz = 0.0f; int voice = -1; };

    // ----- SoundFonts: listed once, loaded by the loader thread, swapped in by the audio thread -----------------
    void scanFonts()
    {
        const std::string inside = mpc::contentPath("SoundFonts");
        // <drive>/VST2 Plugins/<this plugin>/  ->  <drive>/SoundFonts, which survives plugin updates
        const std::string drive = mpc::detail::parentOf(mpc::detail::parentOf(mpc::pluginFolder())) + "/SoundFonts";
        std::vector<std::string> files = { inside + "/" + kStarter };
        for (const std::string& f : listSf2(inside)) if (f != kStarter) files.push_back(inside + "/" + f);
        for (const std::string& f : listSf2(drive)) files.push_back(drive + "/" + f);
        for (const std::string& f : files)
        {
            if ((int)fonts_.size() >= kMaxFonts) break;
            g2s::SoundFontFile sf;
            if (!sf.open(f)) continue;
            sf.name = mpc::detail::baseNameOf(f);
            sf.name.resize(sf.name.size() - 4);
            fonts_.push_back(std::move(sf));
        }
    }
    const g2s::SoundFontFile* font(int i) const { return i >= 0 && i < (int)fonts_.size() ? &fonts_[(size_t)i] : nullptr; }
    static int soundIndex(const g2s::SoundFontFile& f, float knob) { return clamp((int)(knob * (float)f.count()), 0, f.count() - 1); }

    struct Loaded { std::unique_ptr<g2s::SfPreset> preset; };
    void loadWanted()
    {
        std::lock_guard<std::mutex> lock(loadMutex_);
        delete trash_.exchange(nullptr);
        const int fi = getInt(kFont) - 1;
        const g2s::SoundFontFile* f = font(fi);
        const int si = f ? soundIndex(*f, get(kSound)) : -1;
        if (fi == loadedFont_ && si == loadedSound_) return;
        loadedFont_ = fi; loadedSound_ = si;
        Loaded* l = new Loaded();
        if (f != nullptr) l->preset = f->loadPreset(si);
        delete pending_.exchange(l);
    }
    void swapSound()                                                // audio thread
    {
        if (pending_.load(std::memory_order_acquire) == nullptr) { sfTarget_ = 1.0f; return; }
        sfTarget_ = 0.0f;                                           // fade the old sound out first
        if (sfFade_ > 0.01f && current_ != nullptr) return;
        if (trash_.load(std::memory_order_acquire) != nullptr) return;
        Loaded* next = pending_.exchange(nullptr, std::memory_order_acq_rel);
        sf_.setPreset(next->preset.get());
        trash_.store(current_, std::memory_order_release);
        current_ = next;
        sfTarget_ = 1.0f;
    }

    // ----- panel ------------------------------------------------------------------------------------------------
    void readPanel(const mpc::ProcessContext& ctx)
    {
        const int mode = getInt(kMode);
        mono_ = mode != kPoly;
        if (bassMode_ != (mode == kBass))                           // the other tracker takes over with nothing sounding
        {
            bassMode_ = !bassMode_;
            if (bassMode_) bass_.reset(); else tracker_.reset();
        }
        tracker_.setup(dbToGain(get(kGate)), mono_);
        bass_.setup(dbToGain(get(kGate)));
        const bool hold = getBool(kHold);
        if (hold_ && !hold) releaseFrozen();
        hold_ = hold;

        const float det = get(kDetune);
        const float cents[3] = { 0.0f, det, -det };
        const int w[3] = { kWave1, kWave2, kWave3 };
        for (int o = 0; o < 3; ++o)
        {
            vs_.wave[o] = getInt(w[o]);
            vs_.ratio[o] = std::pow(2.0f, (get(w[o] + 1) + cents[o] * 0.01f) / 12.0f);
            vs_.gain[o] = get(w[o] + 2) * 0.01f;
        }
        vs_.dynamics = get(kDynamics) * 0.01f;
        vs_.spread = get(kSpread) * 0.01f;
        vs_.filter = getInt(kFilter);
        cutoffSt_ = hzToMidi(get(kCutoff));
        vs_.reso = get(kReso) * 0.0095f;
        vs_.envSt = get(kEnvAmt) * 0.6f;
        vs_.keyTrack = get(kKeyTrack) * 0.01f;
        glideMs_ = get(kGlide); attackMs_ = get(kAttack); releaseMs_ = get(kRelease);
        envAttackMs_ = get(kEnvAttack); envDecayMs_ = get(kEnvDecay);

        const double bpm = ctx.transport.bpm;
        lfoSync_ = getBool(kLfoSync);
        lfoBeats_ = divisionBeats(getInt(kLfoDiv));
        lfoHz_ = lfoSync_ ? beatsToHz(lfoBeats_, bpm) : get(kLfoRate);
        if (lfoSync_ && ctx.transport.playing && ctx.transport.ppqValid) lfoPhase_ = ppqPhase(ctx.transport.ppqPos, lfoBeats_);
        delaySec_ = getBool(kDelaySync) ? beatsToSeconds(divisionBeats(getInt(kDelayDiv)), bpm) : get(kDelayTime) * 0.001f;

        gInput_.setTarget(dbToGain(get(kInput))); gOut_.setTarget(dbToGain(get(kOutput)));
        gGuitar_.setTarget(get(kGuitar) * 0.01f); gSynth_.setTarget(get(kSynth) * 0.01f); gSounds_.setTarget(get(kSounds) * 0.01f);
    }

    static float perSlice(float ms, int n, float sr) { return 1.0f - std::exp(-(float)n / (std::max(0.05f, ms) * 0.001f * sr)); }

    float lfo(int n)
    {
        lfoPhase_ += lfoHz_ * (float)n / sr_;
        if (lfoPhase_ >= 1.0f) lfoPhase_ -= std::floor(lfoPhase_);
        if (lfoPhase_ < lfoLast_) { rng_ = rng_ * 1664525u + 1013904223u; random_ = (float)(int32_t)rng_ * 4.6566e-10f; }
        lfoLast_ = lfoPhase_;
        switch (getInt(kLfoWave))
        {
            case 0:  return fastSin01(lfoPhase_);
            case 1:  return 1.0f - 4.0f * std::fabs(lfoPhase_ - 0.5f);
            case 2:  return 1.0f - 2.0f * lfoPhase_;
            case 3:  return lfoPhase_ < 0.5f ? 1.0f : -1.0f;
            default: return random_;
        }
    }

    // ----- notes ------------------------------------------------------------------------------------------------
    float sfNote(float hz) const
    {
        const float note = hzToMidi(std::max(20.0f, hz)) + 12.0f * get(kSfOctave);
        return getInt(kSfBend) == 0 ? note : std::round(note);
    }
    void startSound(int voice, float hz, float level)
    {
        if (getInt(kSounds) == 0) return;
        const float v = std::pow(std::min(1.0f, level * 6.0f), 0.45f * vs_.dynamics);
        sf_.noteOn(voice, sfNote(hz), clamp((int)(v * 127.0f), 12, 127), get(kSfAttack) * 0.001f);
    }
    void release(int v) { voices_[v].let(); sf_.noteOff(v); }
    void releaseFrozen() { for (int v = 0; v < kSynthVoices; ++v) if (voices_[v].held && voices_[v].slot < 0) release(v); }

    int freeVoice() const
    {
        int best = 0; float bestScore = 1.0e9f;
        for (int v = 0; v < kSynthVoices; ++v)
        {
            if (!voices_[v].active) return v;
            const float score = voices_[v].env + (voices_[v].slot >= 0 ? 10.0f : (voices_[v].held ? 5.0f : 0.0f));
            if (score < bestScore) { bestScore = score; best = v; }
        }
        return best;
    }

    const g2s::TrackedVoice& heardVoice(int i) const
    {
        static const g2s::TrackedVoice silent;
        return !bassMode_ ? tracker_.voice(i) : i == 0 ? bass_.voice() : silent;
    }

    void followStrings()                                            // after every tracker update
    {
        bool anyBefore = false;
        for (const Slot& s : slots_) anyBefore |= s.on;
        for (int i = 0; i < g2s::kVoices; ++i)
        {
            const g2s::TrackedVoice& t = heardVoice(i);
            Slot& s = slots_[i];
            const bool picked = t.picks != s.picks;
            const bool jumped = s.on && std::fabs(t.hz / std::max(1.0f, s.hz) - 1.0f) > 0.05f;
            if (t.on && (!s.on || (picked && jumped)))
            {
                if (!anyBefore) releaseFrozen();                    // a new phrase replaces what Hold was keeping
                if (mono_ && s.on && s.voice >= 0)                  // legato: slide the sounding voice
                {
                    voices_[s.voice].follow(t.hz, t.level); voices_[s.voice].pick();
                    startSound(s.voice, t.hz, t.level);
                }
                else
                {
                    if (s.voice >= 0) release(s.voice);
                    const int v = freeVoice();
                    for (Slot& o : slots_) if (o.voice == v) o.voice = -1;
                    voices_[v].start(i, t.hz, t.level, v);
                    if (glideMs_ > 5.0f && lastHz_ > 0.0f) voices_[v].slideFrom(lastHz_);
                    startSound(v, t.hz, t.level);
                    s.voice = v;
                }
                lastHz_ = t.hz;
            }
            else if (t.on && s.voice >= 0)
            {
                g2s::SynthVoice& v = voices_[s.voice];
                v.follow(t.hz, hold_ ? std::max(v.level, t.level) : t.level);
                if (picked) { v.level = t.level; v.pick(); startSound(s.voice, t.hz, t.level); }
                else if (getInt(kSfBend) == 0) sf_.bend(s.voice, sfNote(t.hz));
            }
            else if (!t.on && s.on && s.voice >= 0)
            {
                if (hold_) voices_[s.voice].slot = -1; else release(s.voice);
                s.voice = -1;
            }
            s.on = t.on; s.picks = t.picks; s.hz = t.hz;
        }
    }

    // ----- audio ------------------------------------------------------------------------------------------------
    void slice(mpc::ProcessContext& ctx, int at, int n)
    {
        float guitar[kSlice], l[kSlice] = {0.0f}, r[kSlice] = {0.0f};
        const float* inL = ctx.inputs[0] + at;
        const float* inR = ctx.inputs[1] + at;
        bool heard = false;
        const float atk = 0.02f, rel = 1.0f - std::exp(-1.0f / (envDecayMs_ * 0.001f * sr_));
        for (int i = 0; i < n; ++i)
        {
            guitar[i] = 0.5f * (inL[i] + inR[i]) * gInput_.process();
            heard |= bassMode_ ? bass_.push(guitar[i]) : tracker_.push(guitar[i]);
            const float e = std::fabs(guitar[i]);
            follow_ += (e > follow_ ? atk : rel) * (e - follow_);
        }
        if (heard) followStrings();

        const float wobble = lfo(n);
        const float shape = wobble * get(kLfoShape) * 0.01f;
        vs_.width = clamp(get(kWidth) * 0.01f + 0.45f * shape, 0.04f, 0.96f);
        vs_.pitchMod = std::pow(2.0f, wobble * get(kLfoPitch) / 1200.0f);
        vs_.cutoffSt = cutoffSt_ + wobble * get(kLfoCutoff) * 0.36f;
        vs_.glide = perSlice(glideMs_ * 0.35f, n, sr_);
        vs_.attack = perSlice(attackMs_ * 0.5f, n, sr_); vs_.release = perSlice(releaseMs_ * 0.35f, n, sr_);
        vs_.envAttack = perSlice(envAttackMs_ * 0.35f, n, sr_); vs_.envDecay = perSlice(envDecayMs_ * 0.45f, n, sr_);
        for (auto& v : voices_) v.render(vs_, l, r, n);
        for (int i = 0; i < n; ++i) { const float g = 1.6f * gSynth_.process(); l[i] *= g; r[i] *= g; }

        const float gtrFilt = get(kGtrFilter) * 0.01f;
        const float touch = std::min(1.0f, follow_ * 5.0f);         // how hard the guitar is being played
        if (gtrFilt > 0.0f)
        {
            const float cut = midiToHz(clamp(vs_.cutoffSt + vs_.envSt * touch, 20.0f, 134.0f));
            gtrFilter_[0].set(cut, vs_.reso); gtrFilter_[1].set(cut, 0.25f);
            const int mode = vs_.filter <= 1 ? 0 : vs_.filter - 1;  // SVF: lowpass, bandpass, highpass
            for (int i = 0; i < n; ++i)
            {
                float x = gtrFilter_[0].process(guitar[i], mode);
                if (vs_.filter == 0) x = gtrFilter_[1].process(x, 0);
                x *= gtrFilt * 1.4f; l[i] += x; r[i] += x;
            }
        }
        const float talk = get(kTalk) * 0.01f;
        talkEnv_ += perSlice(touch > talkEnv_ ? 15.0f : 120.0f, n, sr_) * (touch - talkEnv_);
        if (talk > 0.0f)
        {
            talk_.set(get(kVowel) * 0.01f + talkEnv_ * get(kTalkEnv) * 0.01f + 0.5f * shape);
            talk_.process(l, r, n, talk);
        }

        if (gSounds_.target() > 0.0f || gSounds_.value() > 1.0e-4f)
        {
            float sl[kSlice] = {0.0f}, sr[kSlice] = {0.0f};
            sf_.render(sl, sr, n, get(kSfRelease) * 0.001f);
            const float c = 1.0f - std::exp(-kTwoPi * std::min(get(kSfTone), 0.45f * sr_) / sr_);
            for (int i = 0; i < n; ++i)
            {
                sfFade_ += 0.006f * (sfTarget_ - sfFade_);
                sfLp_[0] += c * (sl[i] - sfLp_[0]); sfLp_[1] += c * (sr[i] - sfLp_[1]);
                const float g = gSounds_.process() * sfFade_;
                l[i] += sfLp_[0] * g; r[i] += sfLp_[1] * g;
            }
        }
        else sfFade_ = sfTarget_;

        float dry[kSlice];
        const bool throughFx = getBool(kGuitarFx);
        for (int i = 0; i < n; ++i) { dry[i] = guitar[i] * gGuitar_.process(); if (throughFx) { l[i] += dry[i]; r[i] += dry[i]; } }

        const float vol = 1.0f - get(kLfoVolume) * 0.01f * (0.5f - 0.5f * wobble);
        tremolo_.setTarget(vol, n);
        for (int i = 0; i < n; ++i) { const float g = tremolo_.next(); l[i] *= g; r[i] *= g; }

        drive_.process(l, r, n, getInt(kDriveType), get(kDrive) * 0.01f, get(kDriveTone) * 0.01f, get(kDriveMix) * 0.01f);
        chorus_.process(l, r, n, get(kChorusRate), get(kChorusDepth) * 0.01f, get(kChorus) * 0.01f);
        delay_.process(l, r, n, delaySec_, get(kFeedback) * 0.01f, get(kDelayTone) * 0.01f, getBool(kPingPong), get(kDelay) * 0.01f);
        reverb_.process(l, r, n, get(kDecay), get(kDamp) * 0.01f, get(kReverb) * 0.008f);

        float* outL = ctx.outputs[0] + at;
        float* outR = ctx.outputs[1] + at;
        for (int i = 0; i < n; ++i)
        {
            const float g = gOut_.process(), d = throughFx ? 0.0f : dry[i];
            outL[i] = ceiling((l[i] + d) * g); outR[i] = ceiling((r[i] + d) * g);
        }
    }

    // Untouched up to -3 dB, then rounds off below full scale.
    static float ceiling(float x)
    {
        const float a = std::fabs(x);
        if (a <= 0.7f) return x;
        const float y = 0.7f + 0.29f * fastTanh((a - 0.7f) / 0.29f);
        return x < 0.0f ? -y : y;
    }

    void addPresets();

    float sr_ = 44100.0f;
    g2s::Tracker tracker_;
    g2s::BassTracker bass_;
    bool  bassMode_ = false;
    std::atomic<int> modeNow_{0}, modeProgram_{0};                  // the mode, and the preset chosen when it was last set
    g2s::SynthVoice voices_[kSynthVoices];
    g2s::VoiceSettings vs_;
    Slot  slots_[g2s::kVoices];
    bool  mono_ = false, hold_ = false, lfoSync_ = false;
    int   sliceAt_ = 0;
    float cutoffSt_ = 80.0f, glideMs_ = 0, attackMs_ = 3, releaseMs_ = 100, envAttackMs_ = 2, envDecayMs_ = 300, lastHz_ = 0;
    float lfoHz_ = 1, lfoBeats_ = 1, lfoPhase_ = 0, lfoLast_ = 0, random_ = 0, delaySec_ = 0.3f, follow_ = 0, talkEnv_ = 0;
    uint32_t rng_ = 7;
    Smoother gInput_, gGuitar_, gSynth_, gSounds_, gOut_;
    LinearRamp tremolo_;
    SVF   gtrFilter_[2];
    g2s::Talk talk_; g2s::Drive drive_; g2s::Chorus chorus_; g2s::Delay delay_; g2s::Reverb reverb_;

    std::vector<g2s::SoundFontFile> fonts_;                         // never changes after the constructor
    g2s::SfPlayer sf_;
    float sfFade_ = 1.0f, sfTarget_ = 1.0f, sfLp_[2] = {0.0f, 0.0f};
    Loaded* current_ = nullptr;
    std::atomic<Loaded*> pending_{nullptr}, trash_{nullptr};
    int   loadedFont_ = -2, loadedSound_ = -2;
    std::mutex loadMutex_;
    std::thread loader_;
    std::atomic<bool> quit_{false};
};

#include "presets.h"

MPC_PLUGIN_ENTRY(Guitar2Synth)
