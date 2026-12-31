#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 Holtackers
# SPDX-License-Identifier: AGPL-3.0-only
"""First look at the converted LA-2A recordings: levels, alignment, settings, and the input's own changes.

The input (x) was recorded beside the output, and it isn't the same on every row: it gets quieter as the gain reduction grows.
The attenuator explains it: a lit photocell lowers the load on the input transformer from 68k || (68k + 50k) to 68k || 68k, so a
source with some impedance is loaded more. x is then the voltage at the unit's terminals, the right input for a model, and its
change is a second sign of the photocell's state. This script prints both sides of that comparison.

Usage:  <python with NumPy> -I tools/dataset/survey.py data/converted train [out.json]
"""

import json
import pathlib
import sys

import numpy as np

FS = 48000
HOP = 2400  # 50 ms


def db(power):
    return 10.0 * np.log10(np.maximum(power, 1e-20))


def lag(a, b):
    """Samples by which b is later than a, and the sign of the match."""
    n = 1 << 20
    c = np.fft.irfft(np.fft.rfft(b, n) * np.conj(np.fft.rfft(a, n)), n)
    k = int(np.argmax(np.abs(c)))
    return (k - n if k > n // 2 else k), float(np.sign(c[k]))


def frames(a):
    n = len(a) // HOP
    return db(np.mean(a[: n * HOP].reshape(n, HOP) ** 2, axis=1))


def main():
    root = pathlib.Path(sys.argv[1]) / sys.argv[2]
    x, y = (np.load(root / f"{k}.npy", mmap_mode="r") for k in "xy")
    z = np.load(root / "z.npy")
    part = slice(5 * FS, 15 * FS)
    first = int(np.flatnonzero((z[:, 0] == 0) & (z[:, 1] == 0))[0])
    base = np.asarray(x[first], np.float64)
    rows = []
    print("row knob mode | x peak   rms | y peak   rms | y lag, polarity | x lag to row", first, "| x change (median, 5 %) | corr with gain")
    for i in range(len(z)):
        a, b = np.asarray(x[i], np.float64), np.asarray(y[i], np.float64)
        k, sign = lag(a[part], b[part])
        shift, _ = lag(base[part], a[part])
        a0, b0 = np.roll(a, -shift), np.roll(b, -shift)
        f0, fx, fy = frames(base), frames(a0), frames(b0)
        use = f0 > -50.0
        use[-2:] = use[:2] = False
        change, gain = (fx - f0)[use], (fy - fx)[use]
        corr = float(np.corrcoef(change, gain)[0, 1]) if np.std(change) > 0.02 else float("nan")
        r = {"row": i, "knob": float(z[i, 0]), "mode": float(z[i, 1]), "x_peak_db": float(db(np.max(a * a))),
             "x_rms_db": float(db(np.mean(a * a))), "y_peak_db": float(db(np.max(b * b))), "y_rms_db": float(db(np.mean(b * b))),
             "y_lag": k, "polarity": sign, "x_lag": shift, "x_change_median_db": float(np.median(change)),
             "x_change_p5_db": float(np.percentile(change, 5)), "corr_x_change_gain": corr}
        rows.append(r)
        print(f"{i:3d} {r['knob']:4.0f} {r['mode']:4.0f} | {r['x_peak_db']:6.2f} {r['x_rms_db']:6.2f} | {r['y_peak_db']:6.2f} {r['y_rms_db']:6.2f} |"
              f" {k:3d} {sign:+.0f} | {shift:5d} | {r['x_change_median_db']:6.2f} {r['x_change_p5_db']:6.2f} | {corr:5.2f}")
    if len(sys.argv) > 3:
        pathlib.Path(sys.argv[3]).write_text(json.dumps(rows, indent=1))


if __name__ == "__main__":
    main()
