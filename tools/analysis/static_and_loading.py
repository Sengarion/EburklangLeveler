#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 Holtackers
# SPDX-License-Identifier: AGPL-3.0-only
"""Settled gain curves of the LA-2A recordings, and the attenuator theory checked against the input's own changes.

1. Settled curves: 50 ms frames whose input level stayed within 1 dB for the last 0.5 s, gain relative to the row's mode at Peak
   Reduction 0 (no gain reduction there), median per 2 dB of input level.
2. Loading: the photocell that turns the output down also loads the input transformer. For a cell conductance g the schematic
   gives both the gain and the transformer's load; the only unknown is the source's impedance, fitted here as one number.

Usage:  <python with NumPy> -I tools/analysis/static_and_loading.py data/converted train out.json
"""

import json
import pathlib
import sys

import numpy as np

FS, HOP, STEADY = 48000, 2400, 10


def db(power):
    return 10.0 * np.log10(np.maximum(power, 1e-20))


def frames(a):
    n = len(a) // HOP
    return db(np.mean(a[: n * HOP].reshape(n, HOP) ** 2, axis=1))


def lag(a, b):
    n = 1 << 20
    c = np.fft.irfft(np.fft.rfft(b, n) * np.conj(np.fft.rfft(a, n)), n)
    k = int(np.argmax(np.abs(c)))
    return k - n if k > n // 2 else k


def network(g, limit):
    """Audio gain and input load (ohms at the secondary) for a cell conductance."""
    r7 = 2.7e3 if limit else 0.0
    b = 1.0 / (g + 1e-5)
    a = 1.0 / (1.0 / (r7 + b) + 1e-5)
    return a / (68e3 + a) * b / (r7 + b), 1.0 / (1.0 / 68e3 + 1.0 / (68e3 + a))


def main():
    root = pathlib.Path(sys.argv[1]) / sys.argv[2]
    x, y = (np.load(root / f"{k}.npy", mmap_mode="r") for k in "xy")
    z = np.load(root / "z.npy")
    order = sorted(range(len(z)), key=lambda i: (z[i, 1], z[i, 0]))
    base_x = np.asarray(x[order[0]], np.float64)
    fb = frames(base_x)
    part = slice(5 * FS, 15 * FS)
    reference = {}
    curves, load = [], []
    for i in order:
        a, b = np.asarray(x[i], np.float64), np.asarray(y[i], np.float64)
        shift = lag(base_x[part], a[part])
        fx, fy = frames(np.roll(a, -shift)), frames(np.roll(b, -shift))
        gain = fy - fx
        mode, knob = int(z[i, 1]), int(z[i, 0])
        loud = fb > -45
        if knob == 0:
            reference[mode] = float(np.median(gain[loud]))
        gain = gain - reference[mode]
        win = np.lib.stride_tricks.sliding_window_view(fb, STEADY)
        steady = np.zeros(len(fb), bool)
        steady[STEADY - 1 :] = (win.max(1) - win.min(1)) < 1.0
        curve = []
        for lo in np.arange(-60, 0, 2.0):
            m = steady & (fx >= lo) & (fx < lo + 2)
            if m.sum() >= 4:
                curve.append((float(lo + 1), float(np.median(gain[m])), int(m.sum())))
        curves.append({"mode": mode, "knob": knob, "curve": curve})
        m = steady & (fb > -45)
        load.append((mode, knob, gain[m], (fx - fb)[m]))
    print("reference gain (dB) by mode:", reference)
    print("settled gain (dB) at input level (dBFS RMS)")
    levels = np.arange(-49, 0, 4.0)
    print("mode knob " + "".join(f"{v:7.0f}" for v in levels))
    for c in curves:
        d = {lv: g for lv, g, _ in c["curve"]}
        print(f"{c['mode']:4d} {c['knob']:4d} " + "".join(f"{d[v]:7.1f}" if v in d else "      -" for v in levels))

    # Loading: gain -> g by table, g -> load -> predicted change of the terminal voltage.
    table = np.logspace(-9, 0, 4000)
    result = {}
    for r5 in (True, False):
        for swap in (False, True):
            best = None
            for ratio in np.logspace(-2, 3, 200):  # source impedance / dark load, at the secondary
                err, n = 0.0, 0
                for mode, _, gain, change in load:
                    limit = (mode == 1) != swap
                    audio, z_load = network(table, limit)
                    a0, z0 = network(np.array(0.0), limit)
                    if not r5:
                        z_load, z0 = 1 / (1 / z_load - 1 / 68e3), 1 / (1 / z0 - 1 / 68e3)
                    zs = ratio * z0
                    predicted = 20 * np.log10(z_load / (z_load + zs) * (z0 + zs) / z0)
                    g_db = 20 * np.log10(audio / a0)
                    p = np.interp(-gain, -g_db, predicted)
                    err += float(np.sum((p - change) ** 2))
                    n += len(gain)
                rms = (err / n) ** 0.5
                if best is None or rms < best[0]:
                    best = (rms, ratio * 1.0)
            name = f"R5 {'in' if r5 else 'out'}, mode {0 if swap else 1} = Limit"
            result[name] = {"rms_db": best[0], "source_over_dark_load": best[1]}
            print(f"loading, {name}: RMS {best[0]:.3f} dB with source impedance {best[1]:.2f} x the dark load")
    print("median input change at gain (mode 0 / mode 1):")
    for lo in (-1, -2, -4, -7, -10, -15, -20, -25):
        row = []
        for mode in (0, 1):
            v = np.concatenate([c[(g <= lo + 0.5) & (g > lo - 0.5)] for md, _, g, c in load if md == mode])
            row.append(f"{np.median(v):6.2f} ({len(v)})" if len(v) else "-")
        print(f"  {lo:4d} dB: " + " / ".join(row))
    pathlib.Path(sys.argv[3]).write_text(json.dumps({"reference": reference, "curves": curves, "loading": result}, indent=1))


if __name__ == "__main__":
    main()
