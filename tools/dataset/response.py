#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 Holtackers
# SPDX-License-Identifier: AGPL-3.0-only
"""The recorded unit's own frequency response, from the training recordings. Nothing is fitted to a model.

1. Peak Reduction 0: level and phase from input to output, one constant delay taken out.
2. Other positions: the phase the unit gains with reduction, along the louder rising sweep. A low-pass R C that the
   photocell shunts gives a lead of 2 pi f tau (1 - gain): tau should come out the same everywhere.
3. Below 10 Hz: what the unit adds that wasn't in the input. Its level per position, and its beat after the sweep's first
   loud bass at position 8.

Usage:  <python with NumPy> -I tools/dataset/response.py data/converted/train
"""

import pathlib
import sys

import numpy as np

FS = 48000


def transfer(x, y, n=32768):
    w = np.hanning(n)
    xx, yy, yx = 0, 0, 0
    for k in range(0, len(x) - n, n // 2):
        a, b = np.fft.rfft(w * x[k : k + n]), np.fft.rfft(w * y[k : k + n])
        xx, yy, yx = xx + abs(a) ** 2, yy + abs(b) ** 2, yx + b * a.conj()
    return yx / xx, abs(yx) ** 2 / (xx * yy + 1e-30)


def fundamental(v, u):
    """Output over input at the input's strongest frequency."""
    w = np.hanning(len(u))
    a, b = np.fft.rfft(u * w), np.fft.rfft(v * w)
    c = int(np.argmax(abs(a)))
    s = slice(max(1, c - 12), c + 13)
    return np.sum(b[s] * a[s].conj()) / np.sum(abs(a[s]) ** 2), c * FS / len(u)


def below(a, hz):
    """Only what lies below hz, without phase shift."""
    size = 1 << int(np.ceil(np.log2(len(a) + 2 * FS)))
    r = (np.fft.rfftfreq(size, 1 / FS) / hz) ** 8
    return np.fft.irfft(np.fft.rfft(np.asarray(a, np.float64), size) / (1 + r), size)[: len(a)]


def main():
    root = pathlib.Path(sys.argv[1])
    x, y, z = np.load(root / "x.npy", mmap_mode="r"), np.load(root / "y.npy", mmap_mode="r"), np.load(root / "z.npy")
    row = {(int(k), int(m)): i for i, (k, m) in enumerate(z[:, :2])}
    f = np.arange(16385) * FS / 32768
    for mode in (0, 1):
        i = row[(0, mode)]
        h, coherence = transfer(np.asarray(x[i], np.float64), np.asarray(y[i], np.float64))
        band = (f > 1000) & (f < 4000)
        delay = -np.polyfit(2 * np.pi * f[band], np.unwrap(np.angle(h[band])), 1)[0]
        h = h * np.exp(2j * np.pi * f * delay) / np.mean(abs(h[(f > 300) & (f < 2000)]))
        print(f"Peak Reduction 0, {'Limit' if mode else 'Compress'}; delay {delay * FS:.3f} samples")
        for hz in (20, 30, 40, 60, 100, 200, 1000, 5000, 8000, 10000, 12000, 14000, 16000, 18000, 20000):
            s = abs(f - hz) < max(1.6, 0.03 * hz)
            m = np.mean(h[s])
            print(f"  {hz:6d} Hz {20 * np.log10(abs(m)):+6.2f} dB {np.degrees(np.angle(m)):+6.2f} degrees   coherence {np.mean(coherence[s]):.4f}")
    print("Lead with reduction, as tau in microseconds; Compress")
    times = (30.2, 30.8, 31.0, 31.2, 31.4, 31.5, 31.6, 31.7)
    for knob in (5, 7, 8, 9, 10):
        out = []
        for t in times:
            s = slice(round(t * FS), round(t * FS) + 2400)
            part = lambda k: fundamental(np.asarray(y[row[(k, 0)], s], np.float64), np.asarray(x[row[(k, 0)], s], np.float64))
            (open_, hz), (now, _) = part(0), part(knob)
            q = now / open_
            out.append(f"{hz / 1000:.1f} kHz {np.angle(q) / (2 * np.pi * hz) * 1e6 / (1 - abs(q)):.2f}")
        print(f"  {knob:2d}: " + "  ".join(out))
    print("Below 10 Hz over the programme from 2 to 19 s, Compress, dBFS RMS: what the input holds times the gain, and the output")
    passage = slice(2 * FS, 19 * FS)
    level = lambda v: 10 * np.log10(np.mean(np.asarray(v[passage], np.float64) ** 2))
    for knob in range(11):
        i = row[(knob, 0)]
        a, b = below(x[i], 10.0), below(y[i], 10.0)
        gain = level(y[i]) - level(x[i])
        print(f"  {knob:2d}: expected {level(a) + gain:6.1f}   output {level(b):6.1f}   the whole output {level(y[i]):6.1f}")
        if knob == 8:
            part = b[round(36.3 * FS) : round(38.3 * FS)]
            up = np.flatnonzero((part[:-1] < 0) & (part[1:] >= 0)) / FS
            peaks = [1000 * np.max(abs(part[round(t * FS) : round((t + 0.5) * FS)])) for t in (0, 0.5, 1.0, 1.5)]
            beat = f"at 8, from 36.3 s: upward crossings {np.round(up + 36.3, 2)} s, largest swing per half second {np.round(peaks, 1)} thousandths of full scale"
    print("  " + beat)


if __name__ == "__main__":
    main()
