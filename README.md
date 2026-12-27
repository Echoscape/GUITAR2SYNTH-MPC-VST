# Guitar2Synth

**Turns a guitar or a bass into a synthesizer on Akai MPC standalone. It works from the guitar's audio alone: no special pickup, no MIDI.**

![Guitar2Synth](images/play.png)

## Download

| File | For |
|---|---|
| [Guitar2Synth-1.2.0-MPC-Gen1.zip](releases/Guitar2Synth-1.2.0-MPC-Gen1.zip) | MPC X, X SE, Live, Live II, One, One+, Key 61, Key 37, Force |
| [Guitar2Synth-1.2.0-MPC-Gen2.zip](releases/Guitar2Synth-1.2.0-MPC-Gen2.zip) | MPC Live III, XL, One Gen 2, Key 37 Gen 2, MPC Sample |

Needs MPC OS 3.10.1 or later (MPC Sample: 1.4.0). Each zip has an INSTALL.txt.

> **Version 1.2.0 has not been played on an MPC yet.** It passes the SDK's checks and its own tests on a computer, including
> recordings of real guitars. Processor load on an MPC is not measured.

## Screenshots

**OSC**

![OSC page](images/osc.png)

**FILTER**

![FILTER page](images/filter.png)

**MOD**

![MOD page](images/mod.png)

**SOUNDS**

![SOUNDS page](images/sounds.png)

**FX**

![FX page](images/fx.png)

## Playing it

1. Plug the guitar in, make an **audio track**, choose the input and turn its monitor on.
2. Add Guitar2Synth as an **insert effect**. It is not an instrument: MPC effects hear audio but receive no MIDI, and
   instruments receive MIDI but no audio, so the plugin does its own note detection.
3. On **PLAY**, raise **Input** if quiet notes are missed, and raise **Gate** if noise or handling starts notes.
4. Set **Tracking**: **Poly** for chords, **Mono** for solos, **Bass** for a 4-, 5- or 6-string bass. Bass stays on when you
   change presets.

It also works on recorded guitar, and on other melodic audio.

## What is in it

| Page | |
|---|---|
| **PLAY** | Levels of the guitar, synth, SoundFont and output; tracking |
| **OSC** | Three oscillators: saw, square, pulse, triangle, sine, super saw, organ, tuned noise. ±2 octaves each, glide |
| **FILTER** | Low-pass 24/12, band-pass, high-pass with its own envelope. **Gtr Filter** puts the guitar itself through it, as an envelope filter. **Talk** is a vowel filter that picking can move. Level envelope and **Hold** (a chord rings until your next phrase) |
| **MOD** | LFO to pitch, cutoff, volume and shape; chorus |
| **SOUNDS** | A SoundFont that plays the same notes as the synth |
| **FX** | Warm, tube, fuzz, fold and crush distortion; tempo-synced or free delay with ping-pong; reverb |

There are 30 presets. **Dynamics** sets how much the synth follows the string: at 100 % it dies away like the guitar, at 0 %
it stays full like an organ until the note ends.

## SoundFonts

The included **Echoscape Starter** font has 13 sounds (strings, choir, pad, brass, flute, organ, electric piano, felt piano,
harp, vibraphone, kalimba and bells). They are computed by `tools/make_starter_sf2.py`; no recordings are used.

To play your own, make a folder named `SoundFonts` on the drive that holds `VST2 Plugins`, copy `.sf2` files into it and load
the plugin again. Up to 64 files are listed. A project remembers the file and sound by name, so keep the file on the drive.

| Supported | Not supported |
|---|---|
| Key and velocity ranges, layers, loops, tuning, volume envelope, attenuation, pan, fixed filter cutoff | Modulators, the modulation envelope, SoundFont LFOs, compressed `.sf3` files, sounds over 64 MB |

## What to expect from the tracking

Measured on a computer:

- **Delay from pick to note:** 25 ms on average and 45 ms at most for clean single notes from E2 to D6. On real recordings of
  chords and solos the median was 13 to 48 ms, depending on the playing. The MPC's own audio buffers come on top.
- **Correct notes:** on six real recordings (rock, funk, jazz, blues, singer-songwriter), 83 to 96 % of the played notes were
  found in Poly. Of the notes it plays, 79 to 88 % were exactly right, up to 11 % were an octave off and 6 to 13 % were wrong.
  In Mono, solos were 93 to 97 % right, but Mono plays one note at a time, so it found only 58 % in a solo with many
  double stops.
- **An octave played together with its lower note** is heard as one note.
- It works best with a clean signal, before any distortion, and with strings damped when you are not playing them.
- In Poly and Mono, low tunings are followed down to F1 (44 Hz). The lowest notes take longer, up to about 60 ms.

**Bass** follows one note at a time from B0 (31 Hz) to C5 (523 Hz), the whole range of a 6-string in standard tuning:

- **Correct notes:** 99 % of the time on 90 seconds of electric bass riffs, and 93 to 100 % on 21 recordings of plucked double
  bass. With everything below 100 Hz rolled off, the electric bass stayed at 99 %.
- **Delay:** typically 40 to 60 ms around the low E, 40 to 75 ms around the low B and 20 to 35 ms on the higher strings.
- No recording of a real low B string was available: those notes were tested by slowing down recordings of the E string and with a
  simulated string.

## Building

Uses the [MPC Plugin SDK](https://github.com/inmusic-software/mpc-plugin-builder-sdk) 1.2:

```
python tools/build.py <this folder>          # in the SDK folder
python tools/make_zips.py                    # here: releases/*.zip
```

`python tools/art.py` draws the pages, knobs, faders and switches (needs Pillow and numpy). `tests/tracker_test.cpp` and `tests/plugin_test.cpp` check the tracking and the whole plugin;
the command to build each is at the top of the file.

## Credits

By ECHOSCAPE, MIT license. Inspired by guitar synth pedals; it contains no code, samples or firmware from any of them.
The tracking was checked against recordings from [GuitarSet](https://guitarset.weebly.com/) (CC BY 4.0), an [electric bass recording](https://archive.org/details/SoundSamplesFromAriaProIiSbBlacknGoldIBassGuitar) (CC0)
and double bass from the [University of Iowa Musical Instrument Samples](https://theremin.music.uiowa.edu/), none of which are included.
The artwork is original, drawn by `tools/art.py`, around the Echoscape logo in `art/`. Its lettering uses the open fonts in `tools/fonts`.
