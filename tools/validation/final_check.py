#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 Holtackers
# SPDX-License-Identifier: AGPL-3.0-only
"""The final score of docs/DEEP_REDUCTION.md: models D and E on SignalTrain material neither was fitted on.

  3c    music after 790 s, all positions; dial gains matched on seconds 0 to 120 (E) and 0 to 240 (D, from second_unit.py)
  2c    by the rules of docs/SECOND_UNIT_CHECK.md; dial gains matched on seconds 0 to 150
  221   four minutes of other music at Limit, Peak Reduction 100; nothing matched, the dial gain is 3c's at 100

E uses the second unit's own constants ("u2." in tools/fit/params/e.txt). Needs second_unit.py's runs of model D.

Usage:  <python with NumPy> -I tools/validation/final_check.py <leveler-fit> <converted/signaltrain> <unpacked> <runs of second_unit.py> <out>
"""

import importlib.util
import json
import pathlib
import subprocess
import sys

import numpy as np

here = pathlib.Path(__file__).resolve().parent
PARAMS = here.parent / "fit" / "params" / "e.txt"


def load(path):
    spec = importlib.util.spec_from_file_location(path.stem, path)
    m = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(m)
    return m


convert = load(here.parent / "dataset" / "signaltrain_convert.py")
read = lambda p: dict(line.split() for line in pathlib.Path(p).read_text().splitlines())
write = lambda p, v: pathlib.Path(p).write_text("".join(f"{k} {x}\n" for k, x in v.items()))
db = lambda v: 10 * np.log10(np.maximum(v, 1e-20))


def one_more(unpacked, out):
    """Recording 221 as a set of one row, with a mask by the same rules."""
    folder = out / "221"
    folder.mkdir(parents=True, exist_ok=True)
    target = next(unpacked.rglob("target_221_*.wav"))
    n = 240 * convert.FS
    x, y = convert.survey.wav(target.with_name("input_221_.wav"))[0][:n], convert.survey.wav(target)[0][:n]
    a, b = (np.abs(v).reshape(-1, convert.HOP).max(axis=1) >= 0.999 for v in (x, y))
    synthetic = convert.synthetic(x)
    mask = ~(convert.spread(a, 0, 100) | b | convert.spread(synthetic, 100, 300))
    for name, v in (("x", x), ("y", y), ("mask_music", mask)):
        np.save(folder / f"{name}.npy", np.asarray(v, np.float32)[None])
    np.save(folder / "z.npy", np.array([[100, 1]], np.float32))
    return x, y, mask


def main():
    tool, root, unpacked, runs, out = sys.argv[1], *(pathlib.Path(a) for a in sys.argv[2:6])
    out.mkdir(parents=True, exist_ok=True)
    e = read(PARAMS)
    common = ["--unit", "2", "--rate", "44100", "--mask", "mask_music.npy"]
    run = lambda *a: subprocess.run([tool, *map(str, a)], stdout=subprocess.DEVNULL, check=True)
    frozen = ",".join(k for k in e if "knob" not in k and not k.startswith("u2.reference"))
    for series, seconds in (("3c", 120), ("2c", 150)):
        reference = json.loads((root / series / "reference.json").read_text())
        values = {k: v for k, v in e.items() if k.startswith("u2.") or "knob" not in k and "reference" not in k}
        values["u2.reference"], values["u2.referencelimit"] = (10 ** (reference[m] / 20) for m in ("compress_db", "limit_db"))
        start = read(runs / f"{series}_d.txt")  # the dial's shape, from the earlier model, moved to this one's scale
        first = read(runs / "3c_d.txt")
        fitted = [k for k in range(8, 21, 2)]
        shift = np.mean([np.log(float(e[f"u2.knob{k}"]) / float(first[f"knob{k}"])) for k in fitted])
        for k in range(21):
            values[f"u2.knob{k}"] = float(start[f"knob{k}"]) * np.exp(shift)
        saved = out / f"{series}_e.txt"
        write(saved, values)
        run(root, "e", "fit", "--split", series, *common, "--params", saved, "--save", saved, "--seconds", seconds, "--iterations", 8, "--freeze", frozen)
        run(root, "e", "eval", "--split", series, *common, "--params", saved, "--gains", out / f"{series}_e.npy")
        np.save(out / f"{series}_d.npy", np.load(runs / f"{series}_d.npy"))
        subprocess.run([sys.executable, "-I", here / "second_unit_score.py", root, out, out / f"{series}.json", series, "de",
                        *(["790"] if series == "3c" else [])], check=True)

    x, y, mask = one_more(unpacked, out)
    level = lambda v: db(np.mean(np.asarray(v, np.float64).reshape(-1, convert.HOP) ** 2, axis=1))
    fx = level(x)
    ok = mask & (fx > -50)
    ok[:300] = False
    for m, params, pre in (("d", read(runs / "3c_d.txt"), ""), ("e", read(out / "3c_e.txt"), "u2.")):
        values = {k: v for k, v in params.items() if "knob" not in k}
        values[pre + "knob0"] = params[pre + "knob20"]
        write(out / f"221_{m}.txt", values)
        run(out, m, "eval", "--split", "221", *(common if m == "e" else common[2:]), "--params", out / f"221_{m}.txt", "--gains", out / f"221_{m}.npy")
        recorded = level(y) - fx - 20 * np.log10(float(values[pre + "referencelimit"]))
        error = np.load(out / f"221_{m}.npy")[0] - recorded
        deep = ok & (recorded < -15)
        print(f"221 {m.upper()}: RMS {np.sqrt(np.mean(error[ok] ** 2)):.3f}  mean {error[ok].mean():+.3f}  median {np.median(np.abs(error[ok])):.3f}  "
              f"95% {np.percentile(np.abs(error[ok]), 95):.3f} | beyond 15 dB: RMS {np.sqrt(np.mean(error[deep] ** 2)):.3f}  mean {error[deep].mean():+.3f} | frames {ok.sum()}, deep {deep.sum()}")


if __name__ == "__main__":
    main()
