#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 Holtackers
# SPDX-License-Identifier: AGPL-3.0-only
"""Frequency response, gain reduction against frequency, and harmonics, from the sine sweeps in the recordings.

The training recording holds rising sine sweeps. In each short window the sweep is one tone whose frequency is read from the input.
Its level and those of its 2nd and 3rd harmonics are taken in input and output with the same window; the input's own harmonics are
printed beside the output's, because the interface, not only the unit, makes some.

With --model FILE, a (rows, samples) .npy of model output, the same is measured on the model.

Usage:  <python with NumPy> -I tools/measurement/sweeps.py data/converted out.json [--model FILE]
"""

import json
import pathlib
import sys

import numpy as np

FS = 48000
SWEEPS = {"low": (28.1, 30.6), "high": (35.8, 38.3)}  # seconds in the training recording
BANDS = [30, 45, 70, 100, 150, 250, 400, 700, 1000, 2000, 4000, 7000, 10000, 15000]


def db(power):
    return 10.0 * np.log10(np.maximum(power, 1e-20))


def tone(spectrum, f, bin_hz, half):
    k = f / bin_hz
    lo, hi = int(max(0, round(k - half))), int(round(k + half)) + 1
    return float(np.sum(np.abs(spectrum[lo:hi]) ** 2)) if hi < len(spectrum) else 0.0


def measure(x, y, start, stop):
    out = []
    t = start
    while t < stop:
        # Longer windows at low frequencies, where the sweep moves by few Hz.
        n = 8192 if t < start + 0.35 * (stop - start) else 2048
        i = int(t * FS)
        w = np.blackman(n)
        X, Y = np.fft.rfft(np.asarray(x[i : i + n], np.float64) * w), np.fft.rfft(np.asarray(y[i : i + n], np.float64) * w)
        p = np.abs(X) ** 2
        k = int(np.argmax(p))
        half = 6
        if p[max(0, k - half) : k + half + 1].sum() > 0.95 * p.sum() and k > 2:
            f = k * FS / n
            hx, hy = [tone(X, h * f, FS / n, half * (1 if h == 1 else 1.5)) for h in (1, 2, 3)], [tone(Y, h * f, FS / n, half * (1 if h == 1 else 1.5)) for h in (1, 2, 3)]
            clean = k > 3 * half  # the harmonics are clear of the fundamental's window
            out.append((f, float(db(hx[0]) - db(np.sum(w) ** 2 / 4)), float(db(hy[0]) - db(hx[0])),
                        *(float(db(hy[h]) - db(hy[0])) if clean and hy[h] > 0 else None for h in (1, 2)),
                        *(float(db(hx[h]) - db(hx[0])) if clean and hx[h] > 0 else None for h in (1, 2))))
        t += 0.02
    return out


def main():
    root = pathlib.Path(sys.argv[1]) / "train"
    model = np.load(sys.argv[sys.argv.index("--model") + 1], mmap_mode="r") if "--model" in sys.argv else None
    x, y = np.load(root / "x.npy", mmap_mode="r"), np.load(root / "y.npy", mmap_mode="r")
    z = np.load(root / "z.npy")
    y = model if model is not None else y
    result = []
    for name, (a, b) in SWEEPS.items():
        print(f"\nsweep '{name}': output/input gain (dB) by frequency (Hz), then H2 and H3 of the output (and of the input), dB re fundamental")
        print("knob mode level " + "".join(f"{f:7d}" for f in BANDS))
        for i in sorted(range(len(z)), key=lambda i: (z[i, 1], z[i, 0])):
            m = measure(x[i], y[i], a, b)
            result.append({"sweep": name, "knob": int(z[i, 0]), "mode": int(z[i, 1]), "points": m})
            rows = {k: [] for k in ("g", "h2", "h3", "x2", "x3")}
            for f in BANDS:
                near = [p for p in m if abs(np.log2(p[0] / f)) < 0.25]
                for key, c in zip(("g", "h2", "h3", "x2", "x3"), (2, 3, 4, 5, 6)):
                    v = [p[c] for p in near if p[c] is not None]
                    rows[key].append(f"{np.median(v):7.1f}" if v else "      -")
            level = np.median([p[1] for p in m]) if m else float("nan")
            print(f"{int(z[i, 0]):4d} {int(z[i, 1]):4d} {level:5.1f} " + "".join(rows["g"]))
            if z[i, 0] in (0, 5, 10) and z[i, 1] == 0:
                for key, text in (("h2", "H2 out"), ("x2", "H2 in "), ("h3", "H3 out"), ("x3", "H3 in ")):
                    print(f"        {text}  " + "".join(rows[key]))
    pathlib.Path(sys.argv[2]).write_text(json.dumps(result))


if __name__ == "__main__":
    main()
