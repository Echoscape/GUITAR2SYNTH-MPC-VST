#!/usr/bin/env python3
"""Draws the street-art skin into assets/: page backgrounds, knobs, faders, buttons and the pictures that follow a control.

Usage: art.py [pages | controls | strips]     (nothing = all). Needs Pillow and numpy.
Everything is computed here except the logo poster, which comes from art/logo.jpg.
assets/ is copied over the SDK's own kit images, so files with a kit name (knob_uni.png ...) replace them.
SPDX-License-Identifier: MIT
"""
import math, os, random, sys, zlib
import numpy as np
from PIL import Image, ImageChops, ImageDraw, ImageFilter, ImageFont

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ASSETS = os.path.join(ROOT, "assets")
SS = 2                                                      # everything is drawn at twice the size
PAGE_W, PAGE_H = 1280, 628
X, Y, W, H = [23, 343, 663, 983], [45, 196, 346, 497], 278, 107
WHITE, RED, YELLOW, BLUE, TEAL = (238, 235, 226), (222, 44, 38), (246, 196, 40), (44, 128, 196), (60, 170, 160)
BLACK, PAPER = (18, 17, 17), (226, 212, 180)
STENCIL, MARKER, SCRAWL = "SairaStencilOne-Regular.ttf", "PermanentMarker-Regular.ttf", "RockSalt-Regular.ttf"


def font(name, size):
    return ImageFont.truetype(os.path.join(ROOT, "tools", "fonts", name), int(size * SS))


def noise(w, h, cell, seed):
    rng = np.random.default_rng(seed)
    a = rng.integers(0, 256, (max(2, int(h / cell) + 2), max(2, int(w / cell) + 2)), dtype=np.uint8)
    return np.asarray(Image.fromarray(a).resize((w, h), Image.BICUBIC), np.float32) / 255


class Wall:
    """A picture (size in final pixels) that is painted on with stencils and spray cans."""

    def __init__(self, w, h, seed=1, base=None):
        self.w, self.h = w * SS, h * SS
        self.seed = seed
        self.rnd = random.Random(seed)
        self.img = base or Image.new("RGBA", (self.w, self.h), (0, 0, 0, 0))

    def mask(self):
        m = Image.new("L", (self.w, self.h), 0)
        return m, ImageDraw.Draw(m)

    def lay(self, alpha, colour, opacity=1.0):
        if not isinstance(alpha, np.ndarray):
            alpha = np.asarray(alpha, np.float32) / 255
        a = Image.fromarray(np.clip(alpha * 255 * opacity, 0, 255).astype(np.uint8))
        paint = Image.new("RGBA", self.img.size, colour + (0,))
        paint.putalpha(a)
        self.img = Image.alpha_composite(self.img, paint)

    def spray(self, mask, colour, halo=10, strength=0.6, worn=0.35, speck=0.5, opacity=1.0, inside=True):
        """Paint through a stencil: a worn solid shape, soft overspray around it, and flecks."""
        self.seed += 1
        m = np.asarray(mask, np.float32) / 255
        alpha = np.zeros_like(m)
        if inside:
            wear = noise(self.w, self.h, 5, self.seed) * 0.6 + noise(self.w, self.h, 34, self.seed + 50) * 0.4
            alpha = m * np.clip(1.25 - worn * np.clip((wear - 0.42) * 6, 0, 1), 0, 1)
        if halo:
            near = np.asarray(mask.filter(ImageFilter.GaussianBlur(halo * SS)), np.float32) / 255
            patch = np.clip(noise(self.w, self.h, 70, self.seed + 9) * 2.2 - 0.5, 0, 1)
            grain = noise(self.w, self.h, 1.6, self.seed + 3)
            alpha = np.maximum(alpha, near * patch * strength * (0.45 + 0.75 * (grain > 0.45)))
            far = np.asarray(mask.filter(ImageFilter.GaussianBlur(halo * 2.6 * SS)), np.float32) / 255
            flecks = noise(self.w, self.h, 3.2, self.seed + 5) > 0.93 - 0.12 * speck
            alpha = np.maximum(alpha, flecks * np.clip(far * 3.5, 0, 1) * patch * speck)
        self.lay(alpha, colour, opacity)

    def drips(self, places, colour, opacity=0.95):
        """places: (x, y, length, width) in final pixels."""
        m, d = self.mask()
        for x, y, n, w in places:
            x, y, n, w = [v * SS for v in (x, y, n, w)]
            d.line([(x, y), (x, y + n)], fill=255, width=max(2, int(w)))
            d.ellipse([x - w * 0.75, y + n - w * 0.6, x + w * 0.75, y + n + w * 1.1], fill=255)
        self.lay(np.asarray(m.filter(ImageFilter.GaussianBlur(0.5 * SS)), np.float32) / 255, colour, opacity)

    def text_mask(self, text, x, y, size, face=STENCIL, anchor="la", angle=0):
        m, d = self.mask()
        f = font(face, size)
        if not angle:
            d.text((x * SS, y * SS), text, font=f, fill=255, anchor=anchor)
            return m
        d.text((x * SS, y * SS), text, font=f, fill=255, anchor=anchor)
        return m.rotate(angle, Image.BICUBIC, center=(x * SS, y * SS))

    def scrawl(self, points, colour, width=3, wobble=1.6, opacity=0.9, passes=2, closed=False):
        """An oil-stick line: drawn more than once, never quite the same."""
        for _ in range(passes):
            m, d = self.mask()
            pts = points + points[:1] if closed else points
            out = []
            for (x0, y0), (x1, y1) in zip(pts, pts[1:]):
                n = max(2, int(math.hypot(x1 - x0, y1 - y0) / 7))
                out += [(x0 + (x1 - x0) * i / n + self.rnd.gauss(0, wobble * 0.5), y0 + (y1 - y0) * i / n + self.rnd.gauss(0, wobble * 0.5)) for i in range(n)]
            out.append(pts[-1])
            d.line([(x * SS, y * SS) for x, y in out], fill=255, width=int(width * SS), joint="curve")
            self.seed += 1
            rough = noise(self.w, self.h, 2.4, self.seed) > 0.24
            self.lay(np.asarray(m.filter(ImageFilter.GaussianBlur(0.4 * SS)), np.float32) / 255 * (0.35 + 0.65 * rough), colour, opacity)

    def crown(self, x, y, w, colour=YELLOW, width=3.4, opacity=0.95):
        h = w * 0.72
        self.scrawl([(x, y + h), (x - w * 0.04, y + h * 0.18), (x + w * 0.27, y + h * 0.62), (x + w * 0.49, y), (x + w * 0.73, y + h * 0.6),
                     (x + w * 1.03, y + h * 0.12), (x + w, y + h)], colour, width, opacity=opacity, closed=True)

    def image(self):
        return self.img.resize((self.w // SS, self.h // SS), Image.LANCZOS)

    def save(self, name):
        os.makedirs(ASSETS, exist_ok=True)
        self.image().save(os.path.join(ASSETS, name), optimize=True)


def concrete(seed):
    w, h = PAGE_W * SS, PAGE_H * SS
    v = 34 + 17 * (noise(w, h, 420, seed) - .5) + 13 * (noise(w, h, 90, seed + 1) - .5) + 9 * (noise(w, h, 14, seed + 2) - .5) + 9 * (noise(w, h, 2, seed + 3) - .5)
    v += 14 * np.clip((noise(w, h, 5, seed + 4) - .86) * 8, 0, 1) - 16 * np.clip((noise(w, h, 7, seed + 5) - .88) * 8, 0, 1)
    rgb = np.stack([v * 1.03, v, v * 0.97], -1)
    img = Image.fromarray(np.clip(rgb, 0, 255).astype(np.uint8)).convert("RGBA")
    d = ImageDraw.Draw(img)
    rnd = random.Random(seed)
    for _ in range(5):                                      # cracks
        x, y, a = rnd.random() * w, rnd.choice([0, h]), rnd.uniform(0.3, 2.8)
        a = a if y == 0 else -a
        for _ in range(60):
            nx, ny = x + math.cos(a) * 16, y + math.sin(a) * 16
            d.line([(x, y), (nx, ny)], fill=(12, 11, 11, 255), width=rnd.choice([1, 2, 2, 3]))
            x, y, a = nx, ny, a + rnd.gauss(0, 0.35)
    return img


TAGS = ["LOUD", "SIX WIRES", "NO MIDI", "NOISE", "1/4 INCH", "BEND", "E A D G B E", "FEEDBACK", "PLUG IN", "OHM", "SUSTAIN", "ROSIN", "AMP", "HUM 60"]


def wall(seed, washes):
    w = Wall(PAGE_W, PAGE_H, seed, concrete(seed))
    for x, y, rx, ry, colour in washes:                     # old paint under everything
        m, d = w.mask()
        for k in range(7):
            dy = (k - 3) * ry * 0.28
            d.line([((x - rx + w.rnd.uniform(-20, 30)) * SS, (y + dy) * SS), ((x + rx + w.rnd.uniform(-30, 20)) * SS, (y + dy + w.rnd.uniform(-8, 8)) * SS)], fill=255, width=int(ry * 0.36 * SS))
        brush = noise(w.w, w.h, 3, w.seed + 77) * 0.5 + np.asarray(Image.fromarray((noise(60, w.h, 1.5, w.seed + 78) * 255).astype(np.uint8)).resize((w.w, w.h), Image.BICUBIC), np.float32) / 255 * 0.5
        w.lay(np.asarray(m.filter(ImageFilter.GaussianBlur(1.2 * SS)), np.float32) / 255 * np.clip((brush - 0.28) * 3.2, 0, 1), colour, 0.72)
        w.drips([(x + w.rnd.uniform(-rx * .8, rx * .8), y + ry * 0.8, w.rnd.uniform(20, 80), w.rnd.uniform(2, 4)) for _ in range(5)], colour, 0.6)
    for _ in range(9):
        tag = w.rnd.choice(TAGS)
        w.lay(w.text_mask(tag, w.rnd.uniform(0, 1100), w.rnd.uniform(0, 560), w.rnd.uniform(22, 58), w.rnd.choice([MARKER, SCRAWL]), angle=w.rnd.uniform(-9, 9)),
              w.rnd.choice([WHITE, BLACK, WHITE, BLACK, YELLOW]), w.rnd.uniform(0.16, 0.34))
    return w


def panel(w, col, rows, title, accent, crown=False):
    """One column of controls: a stencilled frame with overspray, dark enough inside to read white text."""
    x0, y0, x1, y1 = X[col] - 10, 35, X[col] + W + 10, Y[rows - 1] + H + 10
    r = random.Random(zlib.crc32(title.encode()))
    ring, d = w.mask()
    d.rounded_rectangle([v * SS for v in (x0 + 1, y0 + 1, x1 - 1, y1 - 1)], 7 * SS, fill=255)
    fill = ImageChops.duplicate(ring)
    d.rounded_rectangle([v * SS for v in (x0 + 4, y0 + 4, x1 - 4, y1 - 4)], 5 * SS, fill=0)
    w.lay(np.asarray(fill, np.float32) / 255 * (0.74 + 0.08 * noise(w.w, w.h, 40, w.seed)), (17, 16, 16))
    outside = np.asarray(ImageChops.invert(fill), np.float32) / 255
    under = w.img
    w.spray(ring, WHITE, halo=7, strength=1.5, worn=0.55, speck=0.6)
    # overspray stays outside the panel; the frame itself stays on
    keep = Image.fromarray((np.maximum(outside, np.asarray(ring, np.float32) / 255) * 255).astype(np.uint8))
    w.img = Image.composite(w.img, under, keep)
    low = [(r.uniform(x0 + 14, x1 - 14), y1 - 3, r.uniform(5, 13 if rows == 4 else 60), r.uniform(1.6, 3.2)) for _ in range(5)]
    w.drips(low, WHITE, 0.85)
    m = w.text_mask(title.upper(), X[col] + 2, 4, 25)
    w.spray(m, accent, halo=5, strength=0.5, worn=0.25, speck=0.4)
    if crown:
        w.crown(X[col] + W - 40, 5, 32, YELLOW, 2.6)


def wave(kind, p):
    p %= 1.0
    return [2 * p - 1, 1.0 if p < 0.5 else -1.0, 1.0 if p < 0.25 else -1.0, 1 - 4 * abs(p - 0.5), math.sin(2 * math.pi * p),
            0.55 * (2 * p - 1) + 0.45 * (2 * ((p * 3.02) % 1) - 1), 0.55 * math.sin(2 * math.pi * p) + 0.45 * math.sin(4 * math.pi * p),
            random.Random(int(p * 53)).uniform(-1, 1)][kind]


def guitar(w, cx, top, s, colour):
    """A plain electric guitar of our own shape, neck up, as a two-layer stencil. s = scale."""
    P = lambda pts: [((cx + x * s) * SS, (top + y * s) * SS) for x, y in pts]
    left = [(-13, 208), (-30, 186), (-52, 176), (-66, 190), (-64, 214), (-52, 240), (-50, 262), (-64, 290), (-80, 322), (-80, 356), (-62, 384), (-32, 396), (0, 398)]
    right = [(34, 394), (62, 378), (76, 348), (72, 314), (56, 284), (50, 258), (54, 236), (60, 216), (52, 204), (34, 206), (13, 222)]
    pts = left + right

    def smooth(q, n=8):
        out = []
        for i in range(len(q)):
            a, b, c, e = q[i - 1], q[i], q[(i + 1) % len(q)], q[(i + 2) % len(q)]
            for k in range(n):
                t = k / n
                out.append(tuple(0.5 * (2 * b[j] + (c[j] - a[j]) * t + (2 * a[j] - 5 * b[j] + 4 * c[j] - e[j]) * t * t + (3 * b[j] - a[j] - 3 * c[j] + e[j]) * t ** 3) for j in (0, 1)))
        return out
    m, d = w.mask()
    d.polygon(P(smooth(pts)), fill=255)
    d.polygon(P([(-8, 52), (8, 52), (11, 236), (-11, 236)]), fill=255)
    d.polygon(P([(-9, 50), (-15, 8), (-4, -6), (16, 0), (10, 50)]), fill=255)
    for i in range(6):                                      # tuners
        d.rectangle(P([(-24 + (i % 2) * 40, 6 + (i // 2) * 14), (-16 + (i % 2) * 40, 13 + (i // 2) * 14)]), fill=255)
    cut = lambda q: d.polygon(P(q), fill=0)
    for y in (64, 80, 95, 109, 122, 134, 145, 155, 165, 174):
        cut([(-9, y), (9, y), (9, y + 1.8), (-9, y + 1.8)])
    for y, k in ((262, 0), (296, 3), (326, 0)):
        cut([(-20, y + k), (20, y - k), (20, y + 11 - k), (-20, y + 11 + k)])
    cut([(-24, 350), (24, 350), (24, 362), (-24, 362)])
    for x, y in ((44, 318), (50, 340), (40, 360)):
        d.ellipse(P([(x - 6, y - 6), (x + 6, y + 6)]), fill=0)
    w.spray(m, colour, halo=9, strength=0.8, worn=0.4, speck=0.7)
    for i in range(6):                                      # the strings carry on as waves
        x = -7.5 + 3 * i
        w.scrawl([(cx + x * s, top + 55 * s), (cx + x * s, top + 350 * s)], BLACK, 0.8, 0.0, 0.8, 1)


def torn(w, box, colour, seed):
    """The mask of a torn sheet, painted in the paper's colour."""
    x0, y0, x1, y1 = box
    r = random.Random(seed)
    edge = []
    for a, b in (((x0, y0), (x1, y0)), ((x1, y0), (x1, y1)), ((x1, y1), (x0, y1)), ((x0, y1), (x0, y0))):
        n = int(math.hypot(b[0] - a[0], b[1] - a[1]) / 9)
        edge += [(a[0] + (b[0] - a[0]) * i / n + r.gauss(0, 2.4), a[1] + (b[1] - a[1]) * i / n + r.gauss(0, 2.4)) for i in range(n)]
    m, d = w.mask()
    d.polygon([(x * SS, y * SS) for x, y in edge], fill=255)
    w.lay(np.asarray(m.filter(ImageFilter.GaussianBlur(7 * SS)), np.float32) / 255, (0, 0, 0), 0.8)
    if colour:
        w.lay(m, colour)
        stain = noise(w.w, w.h, 60, seed) * 0.6 + noise(w.w, w.h, 6, seed + 1) * 0.4
        w.lay(np.asarray(m, np.float32) / 255 * np.clip((stain - 0.5) * 1.6, 0, 1), (120, 84, 40), 0.55)
    return m


def page_osc():
    w = wall(23, [(640, 604, 420, 30, RED), (1240, 60, 90, 60, YELLOW), (160, 14, 200, 26, BLUE)])
    for i, t in enumerate(["Osc 1", "Osc 2", "Osc 3", "Voice"]):
        panel(w, i, 4, t, WHITE if i < 3 else YELLOW, i == 0)
    w.save("page_osc.png")


def page_sounds():
    w = wall(53, [(960, 120, 280, 80, BLUE), (760, 560, 160, 50, RED), (1200, 540, 110, 60, YELLOW)])
    panel(w, 0, 4, "SoundFont", WHITE, True)
    panel(w, 1, 4, "Shape", WHITE)
    m, d = w.mask()                                         # a strip of keys
    for k in range(17):
        d.rectangle([v * SS for v in (668 + k * 34.6, 60, 668 + k * 34.6 + 31, 168)], fill=255)
        if k % 7 not in (2, 6) and k < 16:
            d.rectangle([v * SS for v in (668 + k * 34.6 + 22, 56, 668 + k * 34.6 + 44, 122)], fill=0)
    for k in range(17):
        if k % 7 not in (2, 6) and k < 16:
            d.rectangle([v * SS for v in (668 + k * 34.6 + 23, 56, 668 + k * 34.6 + 43, 122)], fill=0)
    bed, d = w.mask()
    d.rectangle([v * SS for v in (664, 56, 1260, 171)], fill=255)
    w.spray(bed, BLACK, 5, 0.6, 0.0)
    w.spray(m, WHITE, 9, 0.8, 0.5)
    w.drips([(690, 166, 34, 3), (902, 166, 20, 3), (1012, 166, 44, 3.4), (1180, 166, 26, 3)], WHITE)
    m, d = w.mask()
    d.rectangle([v * SS for v in (668 + 9 * 34.6, 124, 668 + 9 * 34.6 + 31, 168)], fill=255)
    w.spray(m, RED, 8, 1.0, 0.1)
    torn(w, (672, 232, 1248, 566), PAPER, 7)
    w.lay(w.text_mask("BRING YOUR OWN SOUNDS", 700, 250, 38), BLACK, 0.95)
    for k, line in enumerate(["1. Make a folder named SoundFonts on the drive", "    that holds your VST2 Plugins folder.", "2. Copy your .sf2 files into it.",
                              "3. Load Guitar2Synth again.", "Font picks the file. Sound picks what is in it."]):
        w.lay(w.text_mask(line, 700, 312 + 39 * k + (8 if k == 4 else 0), 21.5, MARKER), BLACK if k < 4 else (168, 24, 20), 0.95)
    r = random.Random(4)
    x = 1130.0
    m, d = w.mask()
    while x < 1226:
        t = r.choice([1.5, 2, 3, 4.5])
        d.rectangle([v * SS for v in (x, 510, x + t, 548)], fill=255)
        x += t + r.choice([2, 3, 4])
    w.lay(m, BLACK, 0.85)
    w.crown(1174, 440, 52, (168, 24, 20), 3.4)
    w.save("page_sounds.png")


def poster(w):
    """The logo sheet, pasted on the wall."""
    m = torn(w, (666, 38, 1262, 602), None, 9)
    logo = Image.open(os.path.join(ROOT, "art", "logo.jpg")).convert("RGBA").resize((602 * SS, 568 * SS), Image.LANCZOS)
    sheet = Image.new("RGBA", w.img.size)
    sheet.paste(logo, (663 * SS, 36 * SS))
    sheet.putalpha(ImageChops.multiply(sheet.getchannel("A"), m))
    w.img = Image.alpha_composite(w.img, sheet)


def page_play():
    w = wall(11, [(960, 30, 330, 40, RED), (180, 600, 260, 40, TEAL), (1210, 600, 120, 26, YELLOW)])
    panel(w, 0, 4, "Mix", YELLOW, True)
    panel(w, 1, 4, "Tracking", WHITE)
    poster(w)
    w.save("page_play.png")


def page_filter():
    w = wall(37, [(1130, 20, 170, 40, YELLOW), (420, 606, 300, 26, TEAL), (820, 14, 150, 24, RED)])
    for i, (t, c) in enumerate([("Filter", YELLOW), ("Envelope", WHITE), ("Talk", WHITE), ("Level", WHITE)]):
        panel(w, i, 4, t, c, i == 0)
    w.save("page_filter.png")


def page_mod():
    w = wall(41, [(1130, 440, 150, 90, RED), (480, 606, 300, 26, BLUE), (800, 560, 110, 40, TEAL)])
    panel(w, 0, 4, "LFO", YELLOW, True)
    panel(w, 1, 4, "LFO to", WHITE)
    panel(w, 2, 3, "Chorus", WHITE)
    w.lay(w.text_mask("WOBBLE", 676, 530, 52, MARKER, angle=4), YELLOW, 0.95)
    w.scrawl([(680, 598), (770, 592), (890, 590)], WHITE, 4.5)
    guitar(w, 1122, 322, 0.70, WHITE)
    w.scrawl([(1020, 370), (1046, 352), (1038, 384), (1064, 366)], YELLOW, 4)
    w.scrawl([(1184, 350), (1208, 364), (1200, 334), (1226, 350)], YELLOW, 4)
    w.save("page_mod.png")


def page_fx():
    w = wall(79, [(1120, 590, 160, 40, BLUE), (160, 14, 180, 24, RED), (640, 606, 160, 24, YELLOW)])
    for i, (t, n, c) in enumerate([("Drive", 4, YELLOW), ("Delay", 4, WHITE), ("Echo tone", 3, WHITE), ("Reverb", 3, WHITE)]):
        panel(w, i, n, t, c, i == 0)
    x = 668
    for k in range(4):
        size = 44 - 9 * k
        w.lay(w.text_mask("ECHO", x, 512 + 8 * k, size), RED if k == 0 else WHITE, (0.95, 0.8, 0.5, 0.28)[k])
        x += size * 2.55
    w.lay(w.text_mask("big empty room", 996, 522, 27, SCRAWL, angle=4), WHITE, 0.9)
    w.save("page_fx.png")


def strip(frames, name):
    h = frames[0].height
    s = Image.new("RGBA", (frames[0].width, h * len(frames)))
    for i, f in enumerate(frames):
        s.paste(f, (0, i * h))
    s.save(os.path.join(ASSETS, name), optimize=True)


def scope(shape, w, h, seed, colour, cycles=2.0, frame=False):
    """A sprayed waveform; shape(phase) -> -1..1."""
    c = Wall(w, h, seed)
    if frame:
        m, d = c.mask()
        d.rounded_rectangle([v * SS for v in (10, 10, w - 10, h - 24)], 8 * SS, fill=255)
        inner = m.copy()
        c.lay(inner, (15, 17, 15))
        for k in range(1, 8):
            gx, gy = 10 + (w - 20) * k / 8, 10 + (h - 34) * k / 8
            ImageDraw.Draw(c.img).line([gx * SS, 12 * SS, gx * SS, (h - 26) * SS], fill=(52, 66, 54, 255), width=SS)
            ImageDraw.Draw(c.img).line([12 * SS, gy * SS, (w - 12) * SS, gy * SS], fill=(52, 66, 54, 255), width=SS)
        d.rounded_rectangle([v * SS for v in (15, 15, w - 15, h - 29)], 5 * SS, fill=0)
        c.spray(m, WHITE, 4, 0.6, 0.5)
        c.drips([(w * 0.2, h - 26, 14, 3), (w * 0.27, h - 26, 8, 2.4), (w * 0.82, h - 26, 18, 3)], WHITE)
    x0, x1, mid, amp = (26, w - 26, (h - 14) / 2, h * 0.30) if frame else (14, w - 14, h * 0.45, h * 0.32)
    pts, n = [], 240
    for i in range(n + 1):
        pts.append(((x0 + (x1 - x0) * i / n) * SS, (mid - amp * shape(i / n * cycles)) * SS))
    m, d = c.mask()
    d.line(pts, fill=255, width=int(4.5 * SS), joint="curve")
    c.spray(m, colour, 4, 0.9, 0.2, 0.5)
    low = sorted(pts, key=lambda p: -p[1])[0]
    c.drips([(low[0] / SS, low[1] / SS, h * 0.12, 2.4)], colour)
    return c.image()


def strips():
    for o, colour in enumerate((WHITE, YELLOW, RED)):
        strip([scope(lambda p, k=k: wave(k, p), W, H, 200 + k, colour) for k in range(8)], f"wave{o + 1}.png")
    lfo = [lambda p: math.sin(2 * math.pi * p), lambda p: 1 - 4 * abs(p % 1 - .5), lambda p: 1 - 2 * (p % 1), lambda p: 1 if p % 1 < .5 else -1,
           lambda p: [0.5, -0.7, 0.9, -0.2, 0.3, -0.9, 0.7, 0][int(p * 4) % 8]]
    strip([scope(s, W, 258, 300 + k, (140, 226, 120), 2.0, True) for k, s in enumerate(lfo)], "lfo.png")


    mouths = []                                             # A E I O U, and the shapes between
    keys = [(78, 66), (92, 40), (104, 20), (52, 54), (32, 26)]
    for i in range(9):
        t = i / 8 * 3.999
        k, f = int(t), t - int(t)
        a, b = [keys[k][j] + (keys[k + 1][j] - keys[k][j]) * f for j in (0, 1)]
        c = Wall(W, 258, 400)
        cx, cy = 139, 118
        lip = lambda grow, bow: [((cx + (a + grow) * math.cos(q)) * SS, (cy + (b + grow * 0.95) * math.sin(q) + (bow * math.exp(-((math.cos(q)) * 4) ** 2) if math.sin(q) < 0 else 0)) * SS) for q in [2 * math.pi * z / 90 for z in range(90)]]
        m, d = c.mask()
        d.polygon(lip(25, 11), fill=255)
        d.polygon(lip(0, 0), fill=0)
        c.spray(m, RED, 7, 0.9, 0.25)
        m, d = c.mask()
        d.polygon(lip(0, 0), fill=255)
        c.lay(m, BLACK)
        teeth, d = c.mask()
        tw = 19
        for z in range(-6, 7):
            d.rectangle([(cx + z * tw - 8.4) * SS, (cy - b - 5) * SS, (cx + z * tw + 8.4) * SS, (cy - b + min(22, b * 0.75)) * SS], fill=255)
        c.spray(ImageChops.multiply(teeth, m), WHITE, 0, 0, 0.3)
        gold, d = c.mask()
        d.rectangle([(cx + tw - 8.4) * SS, (cy - b - 5) * SS, (cx + tw + 8.4) * SS, (cy - b + min(22, b * 0.75)) * SS], fill=255)
        c.lay(ImageChops.multiply(gold, m), YELLOW)
        c.drips([(cx - 30, cy + b + 18, 46, 3.6), (cx - 18, cy + b + 21, 24, 3), (cx + 36, cy + b + 16, 34, 3.2)], RED)
        mouths.append(c.image().crop((0, 24, W, 242)).resize((136, 107), Image.LANCZOS))
    strip(mouths, "mouth.png")


def controls():
    global SS
    SS = 4
    cap = Wall(90, 90, 600)
    m, d = cap.mask()
    d.ellipse([v * SS for v in (19, 21, 73, 75)], fill=255)
    cap.lay(np.asarray(m.filter(ImageFilter.GaussianBlur(3 * SS)), np.float32) / 255, (0, 0, 0), 0.9)
    m, d = cap.mask()
    d.ellipse([v * SS for v in (18, 18, 72, 72)], fill=255)
    cap.lay(m, (24, 23, 23))
    m, d = cap.mask()
    d.ellipse([v * SS for v in (21.5, 21.5, 68.5, 68.5)], fill=255)
    yy, xx = np.mgrid[0:cap.h, 0:cap.w] / SS
    shade = 224 - 1.1 * (yy - 45) - 0.5 * (xx - 45) + 22 * (noise(cap.w, cap.h, 5, 3) - .5)
    shade -= 120 * np.clip((noise(cap.w, cap.h, 9, 4) * .6 + noise(cap.w, cap.h, 40, 5) * .4 - 0.62) * 5, 0, 1)
    face = np.stack([shade, shade * .985, shade * .95, np.asarray(m, np.float32)], -1)
    cap.img = Image.alpha_composite(cap.img, Image.fromarray(np.clip(face, 0, 255).astype(np.uint8), "RGBA"))
    ring = Wall(90, 90, 610)                                # unlit ring: broken white dashes
    m, d = ring.mask()
    for k in range(28):
        a = 135 + 270 * k / 28
        d.arc([v * SS for v in (6, 6, 84, 84)], a + 1.2, a + 270 / 28 - 1.2, fill=255, width=int(5.5 * SS))
    ring.lay(np.asarray(m, np.float32) / 255 * (0.55 + 0.45 * noise(ring.w, ring.h, 6, 8)), (98, 95, 90))
    rough = noise(ring.w, ring.h, 5, 9) > 0.2
    for bi in (False, True):
        frames = []
        for i in range(127):
            t = i / 126
            c = Wall(90, 90, 620, ring.img.copy())
            m, d = c.mask()
            a0, a1 = (270, 135 + 270 * t) if bi else (135, 135 + 270 * t)
            a0, a1 = min(a0, a1), max(a0, a1)
            if bi:
                a0, a1 = a0 - 2, a1 + 2
            if a1 - a0 > 0.5:
                d.arc([v * SS for v in (5, 5, 85, 85)], a0, a1, fill=255, width=int(7.5 * SS))
                glow = np.asarray(m.filter(ImageFilter.GaussianBlur(3 * SS)), np.float32) / 255
                c.lay(glow, RED, 0.5)
                c.lay(np.asarray(m, np.float32) / 255 * (0.72 + 0.28 * rough), RED)
            c.img = Image.alpha_composite(c.img, cap.img)
            q = math.radians(135 + 270 * t)
            ImageDraw.Draw(c.img).line([((45 + r * math.cos(q)) * SS, (45 + r * math.sin(q)) * SS) for r in (7, 22)], fill=BLACK + (255,), width=5 * SS)
            frames.append(c.image())
        strip(frames, "knob_bi.png" if bi else "knob_uni.png")
    frames = []
    for i in range(127):
        c = Wall(248, 48, 640)
        x = 16 + 216 * i / 126
        d = ImageDraw.Draw(c.img)
        for k in range(13):
            d.line([v * SS for v in (16 + 18 * k, 34, 16 + 18 * k, 40 if k % 3 else 44)], fill=(150, 146, 138, 255), width=int(1.5 * SS))
        m, d = c.mask()
        d.rounded_rectangle([v * SS for v in (10, 20, 238, 28)], 4 * SS, fill=255)
        c.lay(np.asarray(m, np.float32) / 255 * (0.6 + 0.4 * noise(c.w, c.h, 7, 4)), (98, 95, 90))
        if i:
            m, d = c.mask()
            d.rounded_rectangle([v * SS for v in (10, 19, x, 29)], 4 * SS, fill=255)
            c.lay(np.asarray(m.filter(ImageFilter.GaussianBlur(3 * SS)), np.float32) / 255, RED, 0.5)
            c.lay(np.asarray(m, np.float32) / 255 * (0.75 + 0.25 * (noise(c.w, c.h, 5, 6) > 0.2)), RED)
        m, d = c.mask()
        d.rounded_rectangle([v * SS for v in (x - 12, 6, x + 12, 43)], 4 * SS, fill=255)
        c.lay(m, (20, 19, 19))
        m, d = c.mask()
        d.rounded_rectangle([v * SS for v in (x - 10, 8, x + 10, 40)], 3 * SS, fill=255)
        c.lay(m, (222, 218, 207))
        ImageDraw.Draw(c.img).rectangle([v * SS for v in (x - 1.8, 8, x + 1.8, 40)], fill=BLACK + (255,))
        frames.append(c.image())
    strip(frames, "fader_h_uni.png")
    for n, wd in ((2, 120), (3, 77), (4, 56)):
        for on in (False, True):
            c = Wall(wd, 56, 660 + n)
            m, d = c.mask()
            d.rounded_rectangle([v * SS for v in (3, 3, wd - 3, 53)], 6 * SS, fill=255)
            if on:
                c.lay(np.asarray(m, np.float32) / 255 * (0.9 + 0.1 * noise(c.w, c.h, 4, 3)), (196, 34, 30))
            else:
                c.lay(m, (40, 38, 38))
            edge = m.copy()
            ImageDraw.Draw(edge).rounded_rectangle([v * SS for v in (6, 6, wd - 6, 50)], 4 * SS, fill=0)
            c.spray(edge, WHITE if on else (150, 146, 138), 1.5, 0.5, 0.5, 0.2)
            c.image().save(os.path.join(ASSETS, f"seg{n}_{'on' if on else 'off'}.png"))
    for on in (False, True):
        c = Wall(64, 32, 680)
        m, d = c.mask()
        d.rounded_rectangle([v * SS for v in (1, 2, 63, 30)], 8 * SS, fill=255)
        c.lay(m, RED if on else (78, 75, 72))
        m, d = c.mask()
        x = 34 if on else 5
        d.rounded_rectangle([v * SS for v in (x, 5, x + 25, 27)], 5 * SS, fill=255)
        c.lay(m, (232, 228, 217))
        ImageDraw.Draw(c.img).rectangle([v * SS for v in (x + 11, 9, x + 14, 23)], fill=BLACK + (255,))
        c.image().save(os.path.join(ASSETS, f"toggle_{'on' if on else 'off'}.png"))


if __name__ == "__main__":
    what = sys.argv[1:] or ["pages", "strips", "controls"]
    if "pages" in what:
        for p in (page_play, page_osc, page_filter, page_mod, page_sounds, page_fx):
            p()
    if "strips" in what:
        strips()
    if "controls" in what:
        controls()
