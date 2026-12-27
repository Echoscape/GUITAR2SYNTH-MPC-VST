// presets.h - the built-in presets. Each lists only what differs from the default panel. Included by Guitar2Synth.cpp.
// SPDX-License-Identifier: MIT
#pragma once

void Guitar2Synth::addPresets()
{
    struct Set { int index; float value; };
    auto preset = [this](const char* name, std::initializer_list<Set> sets) {
        std::vector<float> v;
        for (int i = 0; i < numParams(); ++i) v.push_back(param(i).def);
        for (const Set& s : sets) v[(size_t)s.index] = s.value;
        addProgram(name, std::move(v));
    };
    // Waves
    const float Saw = 0, Square = 1, Pulse = 2, Triangle = 3, Sine = 4, Super = 5, Organ = 6, Noise = 7;
    const float On = 1, Mono = 1, LP12 = 1, BP = 2, HP = 3;
    const float Tube = 1, Fuzz = 2, Fold = 3, Crush = 4;
    const float D16 = 4, D8 = 7, D8D = 9, D4 = 10;
    // The knob position of sound n (from 0) in the 13-sound starter font
    auto starter = [](int n) { return ((float)n + 0.5f) / 13.0f; };

    preset("Init", {});
    preset("Poly Brass", { {kWave2, Saw}, {kDetune, 11}, {kLevel2, 75}, {kCutoff, 900}, {kReso, 12}, {kEnvAmt, 48}, {kEnvAttack, 45}, {kEnvDecay, 900}, {kRelease, 160}, {kChorus, 35}, {kReverb, 18} });
    preset("Glass Strings", { {kWave1, Super}, {kWave2, Super}, {kPitch2, 12}, {kLevel2, 35}, {kAttack, 260}, {kRelease, 900}, {kDynamics, 35}, {kCutoff, 3800}, {kEnvAmt, 0}, {kReso, 5}, {kChorus, 55}, {kReverb, 45}, {kSpread, 80} });
    preset("Rubber Bass", { {kMode, Mono}, {kWave1, Saw}, {kPitch1, -12}, {kWave2, Square}, {kPitch2, -24}, {kLevel2, 70}, {kDetune, 3}, {kCutoff, 260}, {kReso, 45}, {kEnvAmt, 55}, {kEnvDecay, 220}, {kRelease, 60}, {kSpread, 0}, {kDriveMix, 45}, {kDrive, 25} });
    preset("Solo Glide", { {kMode, Mono}, {kGlide, 110}, {kWave2, Pulse}, {kDetune, 7}, {kCutoff, 2600}, {kReso, 30}, {kEnvAmt, 25}, {kDynamics, 45}, {kRelease, 200}, {kLfoPitch, 9}, {kLfoRate, 5.4f}, {kDelay, 28}, {kDelayDiv, D8D}, {kReverb, 15}, {kSpread, 0} });
    preset("Drawbar Combo", { {kWave1, Organ}, {kWave2, Organ}, {kPitch2, 12}, {kLevel2, 30}, {kDetune, 2}, {kDynamics, 15}, {kAttack, 4}, {kRelease, 50}, {kFilter, LP12}, {kCutoff, 9000}, {kEnvAmt, 0}, {kReso, 0}, {kLfoVolume, 22}, {kLfoPitch, 8}, {kLfoRate, 6.4f}, {kDriveMix, 40}, {kDriveType, Tube}, {kDrive, 18}, {kReverb, 15}, {kOutput, -5} });
    preset("Robot Mouth", { {kMode, Mono}, {kWave1, Saw}, {kWave2, Pulse}, {kPitch2, -12}, {kTalk, 100}, {kVowel, 10}, {kTalkEnv, 60}, {kCutoff, 7000}, {kEnvAmt, 0}, {kSpread, 0}, {kDriveMix, 60}, {kDriveType, Fuzz}, {kDrive, 30}, {kOutput, -4} });
    preset("Vowel Wobble", { {kWave1, Square}, {kWave2, Saw}, {kPitch2, -12}, {kTalk, 90}, {kVowel, 40}, {kLfoShape, 80}, {kLfoSync, On}, {kLfoDiv, D8}, {kCutoff, 8000}, {kEnvAmt, 0}, {kDriveMix, 35}, {kDrive, 35}, {kOutput, 1} });
    preset("Eight Bit", { {kWave1, Square}, {kWave2, Pulse}, {kPitch2, 12}, {kWidth, 25}, {kLevel2, 40}, {kDetune, 0}, {kDynamics, 25}, {kCutoff, 16000}, {kEnvAmt, 0}, {kReso, 0}, {kRelease, 40}, {kDriveType, Crush}, {kDrive, 45}, {kDriveMix, 70}, {kDriveTone, 90}, {kDelay, 20}, {kDelayDiv, D16}, {kOutput, -7} });
    preset("Fuzz Machine", { {kMode, Mono}, {kGuitar, 40}, {kSynth, 60}, {kWave1, Square}, {kPitch1, -12}, {kWave2, Saw}, {kSpread, 0}, {kCutoff, 1800}, {kReso, 40}, {kEnvAmt, 40}, {kDriveType, Fuzz}, {kDrive, 70}, {kDriveMix, 100}, {kDriveTone, 45}, {kOutput, -5} });
    preset("Octave Fold", { {kWave1, Triangle}, {kPitch1, -12}, {kWave2, Sine}, {kPitch2, 12}, {kLevel2, 45}, {kCutoff, 6000}, {kDriveType, Fold}, {kDrive, 45}, {kDriveMix, 75}, {kReverb, 20}, {kRelease, 250} });
    preset("Fifths Lead", { {kWave1, Saw}, {kWave2, Saw}, {kPitch2, 7}, {kLevel2, 60}, {kWave3, Square}, {kPitch3, -12}, {kLevel3, 45}, {kCutoff, 3200}, {kReso, 25}, {kEnvAmt, 30}, {kDelay, 25}, {kDelayDiv, D4}, {kChorus, 25} });
    preset("Slow Bloom", { {kWave1, Super}, {kWave2, Triangle}, {kPitch2, 12}, {kHold, On}, {kAttack, 900}, {kRelease, 3000}, {kDynamics, 20}, {kCutoff, 700}, {kEnvAmt, 35}, {kEnvAttack, 1400}, {kEnvDecay, 5000}, {kLfoCutoff, 20}, {kLfoRate, 0.18f}, {kChorus, 40}, {kDelay, 25}, {kFeedback, 55}, {kReverb, 65}, {kDecay, 7}, {kSpread, 90}, {kOutput, -7} });
    preset("Gated Trance", { {kWave1, Super}, {kWave2, Super}, {kPitch2, -12}, {kDynamics, 15}, {kHold, On}, {kCutoff, 4500}, {kEnvAmt, 0}, {kLfoWave, 3}, {kLfoSync, On}, {kLfoDiv, D16 + 1}, {kLfoVolume, 100}, {kDelay, 30}, {kDelayDiv, D8D}, {kPingPong, On}, {kReverb, 25}, {kRelease, 400}, {kOutput, -5} });
    preset("Random Steps", { {kWave1, Pulse}, {kWave2, Saw}, {kPitch2, 12}, {kLfoWave, 4}, {kLfoSync, On}, {kLfoDiv, D16}, {kLfoCutoff, 75}, {kCutoff, 1200}, {kReso, 60}, {kEnvAmt, 0}, {kHold, On}, {kDynamics, 25}, {kRelease, 300}, {kDelay, 30}, {kPingPong, On}, {kReverb, 20}, {kOutput, -7} });
    preset("Windy Strings", { {kWave1, Noise}, {kLevel1, 70}, {kWave2, Sine}, {kLevel2, 80}, {kFilter, BP}, {kCutoff, 900}, {kReso, 60}, {kKeyTrack, 100}, {kEnvAmt, 0}, {kAttack, 60}, {kRelease, 700}, {kReverb, 50}, {kDecay, 5}, {kOutput, 6} });
    // The guitar itself through the synth's filter and effects
    preset("Touch Filter", { {kGuitar, 0}, {kSynth, 0}, {kGtrFilter, 100}, {kFilter, BP}, {kCutoff, 350}, {kReso, 60}, {kEnvAmt, 70}, {kEnvDecay, 180}, {kDriveMix, 20}, {kOutput, 6} });
    preset("Filter + Sub", { {kSynth, 55}, {kGtrFilter, 80}, {kWave1, Square}, {kPitch1, -12}, {kLevel2, 0}, {kCutoff, 500}, {kReso, 45}, {kEnvAmt, 55}, {kEnvDecay, 260}, {kSpread, 0} });
    preset("Guitar + Pad", { {kGuitar, 80}, {kSynth, 40}, {kWave1, Super}, {kAttack, 400}, {kRelease, 1500}, {kDynamics, 25}, {kCutoff, 1600}, {kEnvAmt, 0}, {kReso, 0}, {kChorus, 40}, {kReverb, 45}, {kDelay, 15}, {kOutput, 2} });
    preset("Thin Air", { {kWave1, Pulse}, {kWidth, 15}, {kWave2, Super}, {kPitch2, 12}, {kFilter, HP}, {kCutoff, 900}, {kReso, 25}, {kEnvAmt, -30}, {kLfoShape, 35}, {kLfoRate, 0.6f}, {kChorus, 50}, {kReverb, 40}, {kAttack, 40}, {kRelease, 500}, {kOutput, 6} });
    // SoundFont layer (starter font)
    preset("SF Strings", { {kSynth, 0}, {kSounds, 90}, {kSound, starter(0)}, {kSfAttack, 60}, {kSfRelease, 600}, {kDynamics, 45}, {kReverb, 35} });
    preset("SF Choir + Saw", { {kSynth, 30}, {kSounds, 85}, {kSound, starter(1)}, {kWave1, Super}, {kAttack, 200}, {kRelease, 900}, {kCutoff, 1500}, {kSfRelease, 900}, {kDynamics, 35}, {kChorus, 30}, {kReverb, 50}, {kDecay, 4} });
    preset("SF Brass Stab", { {kSynth, 25}, {kSounds, 90}, {kSound, starter(3)}, {kCutoff, 1200}, {kEnvAmt, 45}, {kDynamics, 60}, {kDriveMix, 20}, {kReverb, 20} });
    preset("SF E-Piano", { {kSynth, 0}, {kSounds, 95}, {kSound, starter(7)}, {kSfBend, 1}, {kSfRelease, 350}, {kDriveMix, 25}, {kDriveType, Tube}, {kDrive, 15}, {kChorus, 45}, {kReverb, 20} });
    preset("SF Kalimba Echo", { {kSynth, 0}, {kSounds, 95}, {kSound, starter(11)}, {kSfOctave, 1}, {kSfBend, 1}, {kSfRelease, 800}, {kDelay, 40}, {kDelayDiv, D8D}, {kFeedback, 50}, {kPingPong, On}, {kReverb, 25} });
    preset("SF Bells + Gtr", { {kGuitar, 70}, {kSynth, 0}, {kSounds, 55}, {kSound, starter(12)}, {kSfOctave, 1}, {kSfBend, 1}, {kSfRelease, 2500}, {kReverb, 50}, {kDecay, 6} });
    // The effects alone
    preset("FX Only", { {kGuitar, 90}, {kSynth, 0}, {kDriveMix, 60}, {kDriveType, Tube}, {kDrive, 35}, {kChorus, 30}, {kDelay, 25}, {kReverb, 25}, {kFeedback, 40} });
    // For bass. They ask for Mono; when Tracking is on Bass it stays there, as with every preset.
    preset("Deep Sub", { {kMode, Mono}, {kGuitar, 60}, {kSynth, 60}, {kWave1, Sine}, {kWave2, Triangle}, {kLevel2, 40}, {kDetune, 0}, {kCutoff, 700}, {kEnvAmt, 0}, {kReso, 0}, {kDynamics, 50}, {kSpread, 0} });
    preset("Bass Growl", { {kMode, Mono}, {kWave1, Saw}, {kWave2, Square}, {kDetune, 6}, {kCutoff, 420}, {kReso, 50}, {kEnvAmt, 55}, {kEnvDecay, 260}, {kSpread, 0}, {kRelease, 80}, {kDriveMix, 50}, {kDriveType, Tube}, {kDrive, 35} });
    preset("Bass + Octave Up", { {kMode, Mono}, {kGuitar, 75}, {kSynth, 45}, {kWave1, Super}, {kPitch1, 12}, {kWave2, Pulse}, {kPitch2, 12}, {kCutoff, 2600}, {kEnvAmt, 20}, {kSpread, 0}, {kRelease, 160}, {kChorus, 35}, {kReverb, 15} });
}
