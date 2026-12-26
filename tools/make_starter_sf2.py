#!/usr/bin/env python3
"""Generates Content/SoundFonts/Echoscape Starter.sf2 from nothing but arithmetic: no recordings, no third-party sounds.

Sustained sounds are built as one long loop whose partials all fit it exactly, so the loop has no seam.
Struck and plucked sounds are sums of decaying partials.      Usage: make_starter_sf2.py <out.sf2>
SPDX-License-Identifier: MIT
"""
import struct, sys
import numpy as np

RATE = 32000
LOOP = 65536
ROOTS = [36, 48, 60, 72, 84]
hz = lambda note: 440.0 * 2 ** ((note - 69) / 12)


def bump(f, centre, width, gain):
    return gain * np.exp(-0.5 * ((f - centre) / width) ** 2)


def sustained(note, spectrum, cents, noise=0.0, seed=0):
    """spectrum(harmonic number, frequency) -> amplitude. Each harmonic is spread over a few cents, like an ensemble."""
    rng = np.random.default_rng(1000 * seed + note)
    bins = np.zeros(LOOP // 2 + 1, complex)
    f0 = hz(note)
    grid = np.arange(len(bins)) * RATE / LOOP
    h = 1
    while h * f0 < RATE * 0.45:
        f = h * f0
        a = spectrum(h, f)
        if a > 1e-5:
            w = max(f * (2 ** (cents / 1200) - 1), RATE / LOOP * 0.35)
            lo, hi = max(1, int((f - 4 * w) * LOOP / RATE)), int((f + 4 * w) * LOOP / RATE) + 2
            hi = min(hi, len(bins))
            shape = np.exp(-0.5 * ((grid[lo:hi] - f) / w) ** 2)
            shape *= a / np.sqrt(np.sum(shape ** 2) + 1e-12)
            bins[lo:hi] += shape * np.exp(2j * np.pi * rng.random(hi - lo))
        h += 1
    if noise:
        n = bump(grid, min(f0 * 2.2, 6000), min(f0, 2500), 1.0)
        n *= noise * np.sqrt(np.sum(np.abs(bins) ** 2) / np.sum(n ** 2))
        bins += n * np.exp(2j * np.pi * rng.random(len(bins)))
    return np.fft.irfft(bins)


def struck(note, partials, seconds, hammer=0.0, seed=0):
    """partials: (frequency ratio, level, seconds to fall by 60 dB at middle C)."""
    rng = np.random.default_rng(1000 * seed + note)
    n = int(seconds * RATE)
    t = np.arange(n) / RATE
    f0, scale = hz(note), 2 ** ((60 - note) / 24)
    x = np.zeros(n)
    for ratio, level, fall in partials:
        if ratio * f0 < RATE * 0.45:
            x += level * np.sin(2 * np.pi * ratio * f0 * t + rng.random() * 0.6) * np.exp(-6.9 * t / (fall * scale))
    if hammer:
        k = np.convolve(rng.standard_normal(n), np.ones(9) / 9, "same") * np.exp(-t * 220)
        x += hammer * k
    x[:24] *= np.linspace(0, 1, 24)
    fade = int(0.08 * RATE)
    x[-fade:] *= np.linspace(1, 0, fade)
    return x


def strings_like(b, count, slope, fall, damp):
    """Stiff-string partials: slightly sharp upper harmonics that die sooner."""
    return [(h * np.sqrt(1 + b * h * h), h ** -slope, fall / (1 + damp * (h - 1))) for h in range(1, count + 1)]


def epiano(note, seconds=3.6):
    t = np.arange(int(seconds * RATE)) / RATE
    f, s = hz(note), 2 ** ((60 - note) / 24)
    tine = np.sin(2 * np.pi * f * 14 * t) * np.exp(-t * 14) * (0.35 if f * 14 < RATE * 0.45 else 0)
    x = np.sin(2 * np.pi * f * t + 1.3 * np.exp(-t * 2.2 / s) * np.sin(2 * np.pi * f * t) + tine) * np.exp(-t * 1.5 / s)
    x[:32] *= np.linspace(0, 1, 32)
    x[-2560:] *= np.linspace(1, 0, 2560)
    return x


lowpass = lambda f, c, p=4: 1 / (1 + (f / c) ** p)
strings = lambda h, f: h ** -0.9 * lowpass(f, 3800) * (1 + bump(f, 1100, 350, 0.7) + bump(f, 2700, 500, 0.8))
aah = lambda h, f: h ** -0.7 * (0.06 + bump(f, 750, 110, 1.0) + bump(f, 1150, 130, 0.7) + bump(f, 2850, 250, 0.35) + bump(f, 200, 180, 0.5)) * lowpass(f, 4500)
pad = lambda h, f: h ** -1.5 * lowpass(f, 1600)
brass = lambda h, f: h ** -0.45 * lowpass(f, 1900, 3) * (1 + bump(f, 1300, 400, 0.6))
flute = lambda h, f: {1: 1.0, 2: 0.32, 3: 0.14, 4: 0.05, 5: 0.02}.get(h, 0.0)
pipes = lambda h, f: {1: 1, 2: .8, 3: .28, 4: .55, 6: .22, 8: .36, 12: .1, 16: .14}.get(h, 0.0) * lowpass(f, 7000)
glass = lambda h, f: {1: 1, 2: .12, 4: .3, 7: .08, 10: .05}.get(h, 0.0)

# name, sample maker, looped, attack s, release s
SOUNDS = [
    ("String Ensemble", lambda n: sustained(n, strings, 14, 0.02, 1), True, 0.09, 0.45),
    ("Choir Aah", lambda n: sustained(n, aah, 16, 0.05, 2), True, 0.12, 0.5),
    ("Warm Pad", lambda n: sustained(n, pad, 20, 0, 3), True, 0.25, 0.9),
    ("Brass Section", lambda n: sustained(n, brass, 7, 0.01, 4), True, 0.035, 0.18),
    ("Breath Flute", lambda n: sustained(n, flute, 5, 0.22, 5), True, 0.05, 0.2),
    ("Pipe Organ", lambda n: sustained(n, pipes, 1.5, 0.02, 6), True, 0.02, 0.3),
    ("Glass Drone", lambda n: sustained(n, glass, 6, 0.01, 7), True, 0.15, 1.2),
    ("Electric Piano", epiano, False, 0.001, 0.25),
    ("Felt Piano", lambda n: struck(n, strings_like(0.0004, 14, 1.5, 5.5, 0.35), 4.0, 0.25, 8), False, 0.001, 0.25),
    ("Harp", lambda n: struck(n, strings_like(0.0001, 18, 1.1, 3.2, 0.5), 3.0, 0.05, 9), False, 0.001, 0.4),
    ("Vibraphone", lambda n: struck(n, [(1, 1, 7), (3.98, .28, 2.2), (10.1, .1, .5)], 4.0, 0.06, 10), False, 0.001, 0.6),
    ("Kalimba", lambda n: struck(n, [(1, 1, 2.2), (2.0, .1, 1.1), (5.6, .22, .35), (9.3, .1, .15)], 1.8, 0.2, 11), False, 0.001, 0.3),
    ("Tubular Bell", lambda n: struck(n, [(.5, .3, 9), (1, 1, 7), (1.19, .35, 5), (1.5, .3, 4), (2, .55, 4), (2.74, .3, 2.5), (3.76, .2, 1.6), (5.4, .12, .9)], 4.5, 0.08, 12), False, 0.001, 1.0),
]

chunk = lambda tag, body: tag + struct.pack("<I", len(body)) + body + (b"\0" if len(body) & 1 else b"")
name20 = lambda s: s.encode()[:19].ljust(20, b"\0")
cents = lambda seconds: int(round(1200 * np.log2(max(seconds, 0.001)))) & 0xFFFF


def main(out):
    pcm, shdr, inst, ibag, igen, phdr, pbag, pgen = [], b"", b"", b"", b"", b"", b"", b""
    pos = nib = nig = 0
    for p, (name, make, looped, attack, release) in enumerate(SOUNDS):
        inst += name20(name) + struct.pack("<H", nib)
        phdr += name20(name) + struct.pack("<HHHIII", p, 0, p, 0, 0, 0)
        pbag += struct.pack("<HH", p, 0)
        pgen += struct.pack("<HH", 41, p)
        for k, root in enumerate(ROOTS):
            x = make(root)
            head = x if looped else x[: int(0.5 * RATE)]
            x = x * 0.16 / np.sqrt(np.mean(head ** 2))
            x *= min(1.0, 0.97 / np.max(np.abs(x)))
            if looped:
                x = np.concatenate([x, x[:8]])
            d = np.round(x * 32767).astype("<i2")
            pcm.append(np.concatenate([d, np.zeros(46, "<i2")]))
            end = pos + len(d)
            loop = (pos, pos + LOOP) if looped else (pos, end)
            shdr += name20(f"{name[:14]} {root}") + struct.pack("<IIIIIBbHH", pos, end, *loop, RATE, root, 0, 0, 1)
            pos = end + 46
            lo = 0 if k == 0 else root - 5
            hi = 127 if k == len(ROOTS) - 1 else root + 6
            gens = [(43, lo | hi << 8), (34, cents(attack)), (38, cents(release)), (54, 1 if looped else 0), (53, p * len(ROOTS) + k)]
            ibag += struct.pack("<HH", nig, 0)
            nib += 1
            nig += len(gens)
            for g in gens:
                igen += struct.pack("<HH", *g)
    count = len(SOUNDS)
    phdr += name20("EOP") + struct.pack("<HHHIII", 0, 0, count, 0, 0, 0)
    pbag += struct.pack("<HH", count, 0)
    inst += name20("EOI") + struct.pack("<H", nib)
    ibag += struct.pack("<HH", nig, 0)
    shdr += name20("EOS") + bytes(26)
    empty, mod = struct.pack("<HH", 0, 0), bytes(10)
    info = chunk(b"ifil", struct.pack("<HH", 2, 1)) + chunk(b"isng", b"EMU8000\0") + chunk(b"INAM", b"Echoscape Starter\0") \
        + chunk(b"IENG", b"ECHOSCAPE\0") + chunk(b"ICMT", b"Computed from scratch, no recordings used.\0")
    pdta = chunk(b"phdr", phdr) + chunk(b"pbag", pbag) + chunk(b"pmod", mod) + chunk(b"pgen", pgen + empty) \
        + chunk(b"inst", inst) + chunk(b"ibag", ibag) + chunk(b"imod", mod) + chunk(b"igen", igen + empty) + chunk(b"shdr", shdr)
    body = b"sfbk" + chunk(b"LIST", b"INFO" + info) + chunk(b"LIST", b"sdta" + chunk(b"smpl", np.concatenate(pcm).tobytes())) \
        + chunk(b"LIST", b"pdta" + pdta)
    with open(out, "wb") as f:
        f.write(chunk(b"RIFF", body))


if __name__ == "__main__":
    main(sys.argv[1])
