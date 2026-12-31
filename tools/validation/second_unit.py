#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 Holtackers
# SPDX-License-Identifier: AGPL-3.0-only
"""Run frozen models on the second set of recordings, by the rules of docs/SECOND_UNIT_CHECK.md.

Only one sidechain gain per dial position is matched, on the first part of the music; every other constant comes from
tools/fit/params/<model>.txt. Writes <out>/<series>_<model>.txt (with the matched gains) and <series>_<model>.npy (gain per frame).

Usage:  <python with NumPy> -I tools/validation/second_unit.py <leveler-fit> <converted/signaltrain> <out> <3c|2c> <models, e.g. abcd>
"""

import json
import pathlib
import subprocess
import sys

import numpy as np

PARAMS = pathlib.Path(__file__).resolve().parents[1] / "fit" / "params"
MATCH_SECONDS = {"3c": 240, "2c": 150}


def main():
    tool, root, out, series, models = sys.argv[1], sys.argv[2], pathlib.Path(sys.argv[3]), sys.argv[4], sys.argv[5]
    out.mkdir(parents=True, exist_ok=True)
    data = pathlib.Path(root) / series
    positions = sorted(set(np.load(data / "z.npy")[:, 0]))
    reference = json.loads((data / "reference.json").read_text())
    common = ["--split", series, "--rate", "44100", "--mask", "mask_music.npy"]
    for m in models:
        values = dict(line.split() for line in (PARAMS / f"{m}.txt").read_text().splitlines())
        frozen = [k for k in values if not k.startswith("knob")]
        old = np.log([float(values[f"knob{k}"]) for k in range(2, 11)])
        fixed = {k: values[k] for k in frozen}
        fixed["reference"], fixed["referencelimit"] = 10 ** (reference["compress_db"] / 20), 10 ** (reference["limit_db"] / 20)
        # Starting points only: the first unit's dial, continued as a straight line below 2.
        start = {f"knob{i}": float(np.exp(np.interp(p / 10, range(2, 11), old) + min(0.0, p / 10 - 2) * (old[1] - old[0]))) for i, p in enumerate(positions)}
        saved = out / f"{series}_{m}.txt"
        saved.write_text("".join(f"{k} {v}\n" for k, v in {**fixed, **start}.items()))
        for seconds, iterations in ((60, 12), (MATCH_SECONDS[series], 6)):
            with open(out / f"{series}_{m}.log", "a") as log:
                subprocess.run([tool, root, m, "fit", *common, "--params", saved, "--save", saved, "--seconds", str(seconds), "--iterations", str(iterations),
                                "--freeze", ",".join(frozen)], stdout=log, check=True)
        with open(out / f"{series}_{m}.log", "a") as log:
            subprocess.run([tool, root, m, "eval", *common, "--params", saved, "--gains", out / f"{series}_{m}.npy"], stdout=log, check=True)
        after = dict(line.split() for line in saved.read_text().splitlines())
        for k in frozen:
            if abs(float(after[k]) / float(fixed[k]) - 1) > 1e-9:
                raise RuntimeError(f"{k} moved")
        print(series, m, "done", flush=True)


if __name__ == "__main__":
    main()
