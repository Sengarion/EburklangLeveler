#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 Holtackers
# SPDX-License-Identifier: AGPL-3.0-only
"""What does each part of the model do for the first unit's training recordings? One part at a time is made neutral, the dial gains are
matched again, nothing else. A part that matters makes the scores worse; it doesn't show that the part is the hardware's real cause.

Usage:  <python with NumPy> -I tools/analysis/ablation.py build/leveler-fit data/converted <work folder> <out.json> [jobs at once]
"""

import concurrent.futures
import json
import pathlib
import re
import subprocess
import sys

import numpy as np

PARAMS = pathlib.Path(__file__).resolve().parents[1] / "fit" / "params" / "e.txt"
VARIANTS = {
    "the model as it is": {},
    "panel stores no charge": {"chargerate": 1},
    "panel's current equal both ways": {"asymmetry": 1},
    "no sensitisation": {"sensitisation": 1e-6},
    "no quick part": {"quick": 1e-9},
    "cell a pure resistor (no voltage effect)": {"nonohmic": 1e-6},
    "neither quick part nor voltage effect": {"quick": 1e-9, "nonohmic": 1e-6},
    "no treble lift in the first sidechain valve": {"cathodelift": 1},
    "driver limits abruptly (knee 12)": {"knee": 12},
    "no middle trap": {"middledensity": 1e-9},
    "no fast store": {"bound": 1e-9},
}


def main():
    tool, root, work, out = sys.argv[1], pathlib.Path(sys.argv[2]), pathlib.Path(sys.argv[3]), sys.argv[4]
    jobs = int(sys.argv[5]) if len(sys.argv) > 5 else 4
    work.mkdir(parents=True, exist_ok=True)
    shipped = {k: v for k, v in (line.split() for line in PARAMS.read_text().splitlines()) if not k.startswith("u2.")}
    x, z = np.load(root / "train/x.npy", mmap_mode="r"), np.load(root / "train/z.npy")
    mask = np.load(root / "train/mask.npy")[0] > 0.5
    n = x.shape[1] // 480
    fx = 10 * np.log10(np.maximum(np.array([np.mean(np.asarray(r[: n * 480], np.float64).reshape(n, 480) ** 2, axis=1) for r in x]), 1e-20))

    def one(item):
        name, change = item
        tag = re.sub(r"\W+", "_", name)
        file = work / f"{tag}.txt"
        file.write_text("".join(f"{k} {v}\n" for k, v in (shipped | change).items()))
        common = [tool, str(root), "e"]
        frozen = ",".join(k for k in shipped if not k.startswith("knob"))
        threads = ["--threads", str(max(2, 14 // jobs)), "--fine", "--above", "15"]
        if change:
            subprocess.run([*common, "fit", "--params", file, "--save", file, "--iterations", "4", "--freeze", frozen, *threads], stdout=subprocess.DEVNULL, check=True)
        text = subprocess.run([*common, "eval", "--params", file, "--gains", work / f"{tag}.npy", "--recorded", work / f"{tag}.rec.npy", "--harmonics", "0.02", "--second", "0.5",
                               *threads], capture_output=True, text=True, check=True).stdout
        harmonics = [float(line.split()[-1]) for line in text.splitlines() if line.startswith("harmonics") and int(line.split()[3]) >= 2]
        e = np.load(work / f"{tag}.npy")[:, :n] - np.load(work / f"{tag}.rec.npy")[:, :n]
        ok = (fx > -50) & mask[:n]
        ok[:, :100] = False
        first, recovery, onsets = [], [], []
        by_dial = {}
        for i in range(len(z)):
            by_dial.setdefault(int(z[i, 0]), []).append(e[i][ok[i]])
            if z[i, 0] < 3:
                continue
            before = np.concatenate([np.full(10, 99.0), np.max(np.lib.stride_tricks.sliding_window_view(fx[i], 10), axis=1)[:-1]])
            jump = np.flatnonzero((fx[i] > before + 10) & (fx[i] > -35))
            jump = jump[jump + 3 < n]
            for k in jump:
                if ok[i, k : k + 3].all():
                    onsets.append(e[i, k : k + 3])
            power = np.concatenate([[0.0], np.cumsum(10 ** (fx[i] / 10))])
            wide = 10 * np.log10(np.maximum((power[20:] - power[:-20]) / 20, 1e-20))
            fall = np.zeros(n, bool)
            for k in np.flatnonzero(wide[:-20] > wide[20:] + 10) + 20:
                fall[k : k + 100] = True
            recovery.append(e[i][fall & ok[i]])
        rms = lambda v: round(float(np.sqrt(np.mean(np.square(v)))), 3)
        onsets = np.array(onsets)
        return name, {"level": rms(e[ok]), "onsets": rms(onsets), "onsets_mean": round(float(onsets.mean()), 3), "onset_frames_rms": [rms(onsets[:, k]) for k in range(3)],
                      "onset_frames_mean": [round(float(onsets[:, k].mean()), 3) for k in range(3)], "onsets_counted": len(onsets), "recovery": rms(np.concatenate(recovery)),
                      "harmonics_weighted": round(float(np.sqrt(np.mean(np.square(harmonics)))), 2), "by_dial": {k: rms(np.concatenate(v)) for k, v in sorted(by_dial.items())}}

    with concurrent.futures.ThreadPoolExecutor(jobs) as pool:
        results = dict(pool.map(one, VARIANTS.items()))
    pathlib.Path(out).write_text(json.dumps(results, indent=1) + "\n")
    for name, r in results.items():
        print(f"{name:46s} level {r['level']:.3f}  onsets {r['onsets']:.3f} ({r['onsets_mean']:+.2f}; frames {r['onset_frames_rms']} {r['onset_frames_mean']})  recovery {r['recovery']:.3f}  harmonics {r['harmonics_weighted']:.2f}")


if __name__ == "__main__":
    main()
