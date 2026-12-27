#!/usr/bin/env python3
"""Splits the finished build (build/ECHOSCAPE - VST - Guitar2Synth) into one zip per MPC generation, in releases/."""
import json, os, zipfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
NAME = "ECHOSCAPE - VST - Guitar2Synth"
BUILD, OUT = os.path.join(ROOT, "build", NAME), os.path.join(ROOT, "releases")
GENERATIONS = {
    "Gen1": ("arm32", "file64", "MPC X, X SE, Live, Live II, One, One+, Key 61, Key 37 and Force"),
    "Gen2": ("arm64", "file32", "MPC Live III, XL, One Gen 2, Key 37 Gen 2 and MPC Sample"),
}
INSTALL = """GUITAR2SYNTH {version} by ECHOSCAPE - {gen} build
For: {models}
Needs: MPC OS 3.10.1 or later (MPC Sample: 1.4.0 or later)

INSTALL
1. On the MPC: Preferences > Enhancements (Beta). Turn on Enable Enhancements and External Plugin Support.
2. On the MPC's drive, a USB drive or an SD card, make a folder named exactly: VST2 Plugins
3. Copy the whole folder "{name}" into it.
4. Restart the MPC, or put the drive in.

PLAY
1. Plug the guitar in and set the input to instrument level.
2. Make an audio track, choose that input, and turn its monitor on.
3. Add Guitar2Synth as an insert effect on the track. It is not an instrument and does not take MIDI.
4. On the PLAY page, raise Input if quiet notes are missed; raise Gate if noise starts notes.
5. Set Tracking to Poly for chords, Mono for solos, or Bass for a 4-, 5- or 6-string bass.

YOUR OWN SOUNDFONTS
Make a folder named SoundFonts next to the VST2 Plugins folder, copy .sf2 files into it and load the plugin again.
Then choose the file with Font and the sound with Sound, on the SOUNDS page.
"""


def main():
    os.makedirs(OUT, exist_ok=True)
    version = json.load(open(os.path.join(BUILD, "plugin.json")))["version"]
    for gen, (arch, drop, models) in GENERATIONS.items():
        path = os.path.join(OUT, f"Guitar2Synth-{version}-MPC-{gen}.zip")
        with zipfile.ZipFile(path, "w", zipfile.ZIP_DEFLATED) as z:
            for folder, _, files in os.walk(BUILD):
                for f in sorted(files):
                    full = os.path.join(folder, f)
                    rel = os.path.join(NAME, os.path.relpath(full, BUILD))
                    if f.endswith(".so") and arch not in f:
                        continue
                    if rel == os.path.join(NAME, "plugin.json"):
                        info = json.load(open(full))
                        info.pop(drop, None)
                        z.writestr(rel, json.dumps(info, indent=2))
                    else:
                        z.write(full, rel)
            z.writestr("INSTALL.txt", INSTALL.format(version=version, gen=gen, models=models, name=NAME))
            z.write(os.path.join(ROOT, "LICENSE"), os.path.join(NAME, "LICENSE"))
        print(os.path.basename(path), "%.1f MB" % (os.path.getsize(path) / 1e6))


main()
