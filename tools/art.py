#!/usr/bin/env python3
"""Draws the page backgrounds into assets/.   Usage: art.py <MPC Plugin SDK folder>     SPDX-License-Identifier: MIT"""
import math, os, sys
sys.path.insert(0, os.path.join(sys.argv[1], "tools"))
import skin_art as A

ASSETS = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "assets")
STRING, SYNTH, TEXT, MUTED = "ffe8b27a", "ff38d6c4", "fff3efe8", "ffb5aea4"

# file, headings per column (None = no panel), rows per column
PAGES = [
    ("play", ["Mix", "Tracking", "Tone", "Effects"], [4, 4, 4, 4]),
    ("osc", ["Oscillator 1", "Oscillator 2", "Oscillator 3", "Voice"], [3, 3, 3, 4]),
    ("filter", ["Filter", "Envelope", "Talk", None], [4, 4, 3, 0]),
    ("mod", ["Level", None, "LFO", "LFO to"], [4, 0, 4, 4]),
    ("sounds", ["SoundFont", "Shape", None, None], [4, 4, 0, 0]),
    ("drive", ["Drive", "Chorus", None, None], [4, 3, 0, 0]),
    ("space", ["Delay", "Echo tone", "Reverb", None], [4, 3, 3, 0]),
]


def shape(kind, phase):
    p = phase % 1.0
    return [math.sin(2 * math.pi * p), 1 - 4 * abs(p - 0.5), 2 * p - 1, 1.0 if p < 0.5 else -1.0, 0.9 if p < 0.22 else -0.5,
            0.6 * math.sin(2 * math.pi * p) + 0.4 * math.sin(6 * math.pi * p)][kind]


def strings(c, x0, x1, y0, y1, strength):
    """Six guitar strings on the left that turn into six synth waves on the right."""
    for s in range(6):
        y = y0 + (y1 - y0) * (s + 0.5) / 6
        pts = []
        n = int((x1 - x0) * 1.5)
        for i in range(n + 1):
            t = i / n
            grow = max(0.0, (t - 0.25) / 0.75) ** 1.5
            pts.append((x0 + (x1 - x0) * t, y - grow * (y1 - y0) / 17 * shape(s, t * (x1 - x0) / (46 - 3 * s))))
        cut = [int(n * k / 14) for k in range(15)]
        for k in range(14):
            colour = A.with_alpha(A.mix(STRING, SYNTH, k / 13), int(255 * strength))
            c.line(pts[cut[k]: cut[k + 1] + 1], colour, 2.4 - 0.22 * s, glow=5 if strength > 0.5 else 0)


def page(name, heads, rows):
    c = A.Canvas(A.PAGE_W, A.PAGE_H)
    c.gradient("ff1b1613", "ff0b0d0e")
    c.glow(1180, 560, 520, SYNTH, 0.28)
    c.glow(60, 40, 480, STRING, 0.22)
    free = [i for i, h in enumerate(heads) if h is None]
    for i in range(4):
        if heads[i]:
            c.panel(A.column_rect(i), radius=14, fill="b8181513", outline="22f0d8bc")
            c.heading(heads[i], A.SLOT_X[i], 9, colour=STRING, size=18)
    if name == "sounds":
        x = A.SLOT_X[2]
        strings(c, x, 1257, 60, 250, 0.9)
        c.text("Play your own SoundFonts", x, 300, 28, TEXT, "SemiBold")
        for k, line in enumerate(["Make a folder named SoundFonts on the drive", "that holds your VST2 Plugins folder, copy .sf2",
                                  "files into it, then load the plugin again.", "The Font knob steps through the files, and the",
                                  "Sound knob through the sounds in that file."]):
            c.text(line, x, 350 + 34 * k, 23, MUTED)
    elif free:
        lo, hi = A.SLOT_X[free[0]], A.SLOT_X[free[-1]] + A.SLOT_W
        strings(c, lo, hi, 70, 580, 0.9)
    c.grain(3)
    c.save(os.path.join(ASSETS, f"page_{name}.png"))


for p in PAGES:
    page(*p)
