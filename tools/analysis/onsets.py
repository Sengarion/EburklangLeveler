#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 Holtackers
# SPDX-License-Identifier: AGPL-3.0-only
"""Where does the error at sudden onsets sit? First 30 ms after the input rises 10 dB above its loudest 10 ms of the last 100, first unit,
training recordings, dial 30 and up, without the first 20 s (the recordings start after long darkness).

Usage:  <python with NumPy> -I tools/analysis/onsets.py data/converted <gains.npy> <recorded.npy>      (both from leveler-fit --gains, --recorded)
"""

import pathlib
import sys

import numpy as np

root = pathlib.Path(sys.argv[1]) / "train"
model, recorded = np.load(sys.argv[2]), np.load(sys.argv[3])
n = min(model.shape[1], recorded.shape[1])
error = model[:, :n] - recorded[:, :n]
x, z, mask = np.load(root / "x.npy", mmap_mode="r"), np.load(root / "z.npy"), np.load(root / "mask.npy")[0][:n] > 0.5
level = lambda a: 10 * np.log10(np.maximum(np.mean(np.asarray(a[: n * 480], np.float64).reshape(n, 480) ** 2, axis=1), 1e-20))
rms = lambda v: float(np.sqrt(np.mean(np.square(v))))
found = []
for i in np.flatnonzero(z[:, 0] >= 3):
    f, treble = level(x[i]), level(np.diff(np.asarray(x[i], np.float64), prepend=0.0))
    before = np.concatenate([np.full(10, 99.0), np.lib.stride_tricks.sliding_window_view(f, 10).max(axis=1)[:-1]])
    for k in np.flatnonzero((f > before + 10) & (f > -35)):
        if 2000 < k < n - 3 and mask[k : k + 3].all():
            loud = np.flatnonzero(f[:k] > f[k] - 6)
            found.append((z[i, 0], z[i, 1], k, f[k] - before[k], (k - loud[-1]) / 100 if len(loud) else 99.0, treble[k] - f[k], *error[i, k : k + 3]))
r = np.array(found)
e = r[:, 6:9]
print(f"{len(r)} onsets: RMS {rms(e):.2f} dB, mean {e.mean():+.2f}")
for name, column, edges in (("rise in dB", 3, (10, 15, 20, 30, 99)), ("seconds since it was as loud", 4, (0, 0.4, 0.8, 2, 100)), ("treble (level of the difference)", 5, (-60, -20, -10, 9)),
                            ("dial", 0, (3, 5, 7, 9, 11))):
    for a, b in zip(edges, edges[1:]):
        w = (r[:, column] >= a) & (r[:, column] < b)
        if w.any():
            print(f"  {name} {a} to {b}: {w.sum()} onsets at {len(set(np.round(r[w, 2] / 5)))} places, RMS {rms(e[w]):.2f}, mean {e[w].mean():+.2f}, by 10 ms {' '.join(f'{v:+.2f}' for v in e[w].mean(axis=0))}")
pairs = {}
for q in r:
    pairs.setdefault((q[0], q[2]), {})[q[1]] = q[6:9]
both = [(p[0.0], p[1.0]) for p in pairs.values() if len(p) == 2]
print(f"Compress against Limit at the same dial and place: correlation {np.corrcoef(np.ravel([a for a, _ in both]), np.ravel([b for _, b in both]))[0, 1]:.2f} ({len(both)} pairs)")
