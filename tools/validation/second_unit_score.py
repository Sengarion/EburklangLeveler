#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 Holtackers
# SPDX-License-Identifier: AGPL-3.0-only
"""Score the runs of second_unit.py by the rules of docs/SECOND_UNIT_CHECK.md: only frames after the part used for matching.

Usage:  <python with NumPy> -I tools/validation/second_unit_score.py <converted/signaltrain> <runs> <out.json> <3c|2c> <models> [score from this second]
"""

import json
import pathlib
import sys

import numpy as np

FROM = {"3c": 24000, "2c": 15000}
HOP = 441


def db(p):
    return 10 * np.log10(np.maximum(p, 1e-20))


def stats(e):
    if len(e) == 0:
        return None
    a = np.abs(e)
    return {"rms": float(np.sqrt(np.mean(e**2))), "mean": float(np.mean(e)), "median": float(np.median(a)), "p95": float(np.percentile(a, 95)),
            "max": float(a.max()), "frames": len(e)}


def main():
    root, runs, series, models = pathlib.Path(sys.argv[1]) / sys.argv[4], pathlib.Path(sys.argv[2]), sys.argv[4], sys.argv[5]
    x, y = np.load(root / "x.npy", mmap_mode="r"), np.load(root / "y.npy", mmap_mode="r")
    z, music, synth = np.load(root / "z.npy"), np.load(root / "mask_music.npy") > 0.5, np.load(root / "mask_synthetic.npy") > 0.5
    ref = json.loads((root / "reference.json").read_text())
    level = lambda a: np.concatenate([db(np.mean(np.asarray(a[k : k + HOP * 3000], np.float64).reshape(-1, HOP) ** 2, axis=1)) for k in range(0, len(a), HOP * 3000)])
    gains = {m: np.load(runs / f"{series}_{m}.npy") for m in models}
    n = gains[models[0]].shape[1]
    keep = {m: {} for m in models}
    recorded = []
    for i in range(len(z)):
        pr, mode = int(z[i, 0]), "limit" if z[i, 1] else "compress"
        fx = level(x[i, : n * HOP])
        g = level(y[i, : n * HOP]) - fx - ref[f"{mode}_db"]
        ok = music[i, :n] & (fx > -50)
        ok[: int(sys.argv[6]) * 100 if len(sys.argv) > 6 else FROM[series]] = False
        before = np.concatenate([np.full(10, 99.0), np.max(np.lib.stride_tricks.sliding_window_view(fx, 10), axis=1)[:-1]])
        jump = np.flatnonzero((fx > before + 10) & (fx > -35) & ok)
        onset = np.unique(np.concatenate([jump, jump + 1, jump + 2]))
        onset = onset[(onset < n) & ok[np.minimum(onset, n - 1)]]
        recorded.append({"pr": pr, "mode": mode, "median": float(np.median(g[ok])), "deepest": float(np.percentile(g[ok], 0.1))})
        for m in models:
            e = gains[m][i] - g
            groups = {"music": ok, "music, " + mode: ok, f"music, PR {pr}": ok}
            groups["music, compressing (PR 35-100)" if pr >= 35 else "music, idle (PR 0-30)"] = ok
            for name, w in groups.items():
                keep[m].setdefault(name, []).append(e[w])
            keep[m].setdefault("first 30 ms of onsets", []).append(e[onset])
            depth = -g
            for a, b in ((0, 1), (1, 3), (3, 6), (6, 10), (10, 15), (15, 40)):
                keep[m].setdefault(f"recorded reduction {a}-{b} dB", []).append(e[ok & (depth >= a) & (depth < b)])
            keep[m].setdefault("synthetic blocks", []).append(e[synth[i, :n] & (fx > -50)])
    report = {m: {k: stats(np.concatenate(v)) for k, v in g.items()} for m, g in keep.items()}
    pathlib.Path(sys.argv[3]).write_text(json.dumps({"scores": report, "recordings": recorded}, indent=1))
    print(f"{series}: RMS error in dB, 10 ms frames".ljust(40) + "".join(m.upper().rjust(8) for m in models) + "    (last model:)   mean  median     95%     max    frames")
    for k in report[models[0]]:
        s = report[models[-1]][k]
        if s:
            print(k.ljust(40) + "".join(f"{report[m][k]['rms']:8.3f}" for m in models) + " " * 19 + f"{s['mean']:+7.3f} {s['median']:7.3f} {s['p95']:7.3f} {s['max']:7.2f} {s['frames']:9d}")


if __name__ == "__main__":
    main()
