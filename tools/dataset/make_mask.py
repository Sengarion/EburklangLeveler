#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 Holtackers
# SPDX-License-Identifier: AGPL-3.0-only
"""Mark the 10 ms frames that can't be scored, from the recordings without compression only.

At Peak Reduction 0 the unit is an amplifier with a flat response, so a frame there whose gain is more than 1 dB off its median is
a fault of the recording (a splice, a click, sub-audio content), whatever a compressor model says. Those frames, with 3 frames
either side for the rows' small time offsets, are left out for every row and every model. The rule never looks at a model or at a
compressed recording.

Output: mask.npy in the split's folder, float32 (1, frames): 1 = scored.

Usage:  <python with NumPy> -I tools/dataset/make_mask.py data/converted train
"""

import pathlib
import sys

import numpy as np

HOP, LIMIT_DB, GUARD, QUIET_DB = 480, 1.0, 3, -60.0


def main():
    root = pathlib.Path(sys.argv[1]) / sys.argv[2]
    x, y = (np.load(root / f"{k}.npy", mmap_mode="r") for k in "xy")
    z = np.load(root / "z.npy")
    n = x.shape[1] // HOP
    bad = np.zeros(n, bool)
    for i in np.flatnonzero(z[:, 0] == 0):
        level = [10 * np.log10(np.maximum(np.mean(np.asarray(v[i, : n * HOP], np.float64).reshape(n, HOP) ** 2, axis=1), 1e-20)) for v in (x, y)]
        gain = level[1] - level[0]
        loud = level[0] > QUIET_DB
        bad |= loud & (np.abs(gain - np.median(gain[loud])) > LIMIT_DB)
    for k in range(1, GUARD + 1):
        bad[k:] |= bad[:-k].copy()
        bad[:-k] |= bad[k:].copy()
    np.save(root / "mask.npy", (~bad).astype(np.float32)[None])
    print(f"{sys.argv[2]}: {bad.sum()} of {n} frames left out ({100 * bad.mean():.1f} %)")


if __name__ == "__main__":
    main()
