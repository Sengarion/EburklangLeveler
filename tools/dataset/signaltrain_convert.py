#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 Holtackers
# SPDX-License-Identifier: AGPL-3.0-only
"""Turn the SignalTrain WAV files into the arrays leveler-fit reads, with masks by the rules of docs/SECOND_UNIT_CHECK.md.

Writes <out>/<series>/: x.npy, y.npy (rows, samples at 44.1 kHz), z.npy (Peak Reduction 0 to 100, mode), mask_music.npy and
mask_synthetic.npy (rows, 10 ms frames; 1 = may be scored), numbers.npy, reference.json. No model is involved.

Usage:  <python with NumPy> -I tools/dataset/signaltrain_convert.py <unpacked folder> <out> <3c|2c>
"""

import concurrent.futures
import importlib.util
import json
import pathlib
import re
import sys

import numpy as np

here = pathlib.Path(__file__).resolve().parent
spec = importlib.util.spec_from_file_location("survey", here / "signaltrain_survey.py")
survey = importlib.util.module_from_spec(spec)
spec.loader.exec_module(survey)

FS, HOP = 44100, 441
SAMPLES = {"3c": 52911417 // HOP * HOP, "2c": 300 * FS}
LEFT_OUT = {138, 221}
SHIFTED = {147, 148, 149, 150, 152}  # start 8600 samples later in the programme than the others (measured)
SHIFT_FRAMES = 20
REFERENCE_KNOBS = (5, 10, 15, 20)


def power(a):
    return np.mean(np.asarray(a, np.float64).reshape(-1, HOP) ** 2, axis=1)


def db(p):
    return 10 * np.log10(np.maximum(p, 1e-20))


def spread(bad, before, after):
    """Marks also `before` frames ahead of and `after` frames behind every bad one."""
    c = np.concatenate([[0], np.cumsum(np.concatenate([np.zeros(after, int), bad.astype(int), np.zeros(before, int)]))])
    w = before + after + 1
    return (c[w:] - c[:-w]) > 0


def synthetic(x):
    """1 s windows with more than a tenth of their energy below 20 Hz, joined over gaps of up to 20 s; music stays under a hundredth."""
    n = len(x) // FS
    low = np.zeros(n, bool)
    f = np.fft.rfftfreq(FS, 1 / FS)
    for k in range(n):
        p = np.abs(np.fft.rfft(np.asarray(x[k * FS : (k + 1) * FS], np.float64) * np.hanning(FS))) ** 2
        low[k] = p[f < 20].sum() > 0.1 * p.sum() and p.sum() > 1
    density = np.convolve(low, np.ones(11) / 11, "same") > 0.3
    density = np.repeat(density, 100)
    return np.pad(density, (0, len(x) // HOP - len(density)), "edge")


def main():
    root, out, series = pathlib.Path(sys.argv[1]), pathlib.Path(sys.argv[2]) / sys.argv[3], sys.argv[3]
    out.mkdir(parents=True, exist_ok=True)
    rows = []
    for t in root.rglob(f"target_*_LA2A_{series}__*.wav"):
        number, mode, knob = map(int, re.fullmatch(r"target_(\d+)_LA2A_\w+?__(\d)__(\d+)\.wav", t.name).groups())
        if number not in LEFT_OUT:
            rows.append((mode, knob, number, t))
    rows.sort()
    n = SAMPLES[series]
    frames = n // HOP
    X, Y = (np.lib.format.open_memmap(out / f"{k}.npy", "w+", np.float32, (len(rows), n)) for k in "xy")

    def load(i):
        mode, knob, number, t = rows[i]
        X[i], Y[i] = survey.wav(t.with_name(f"input_{number}_.wav"))[0][:n], survey.wav(t)[0][:n]
        if not (np.isfinite(X[i]).all() and np.isfinite(Y[i]).all()):
            raise ValueError(f"{t}: not finite")
        a, b = np.abs(X[i]).reshape(-1, HOP).max(axis=1) >= 0.999, np.abs(Y[i]).reshape(-1, HOP).max(axis=1) >= 0.999
        fx, fy = db(power(X[i])), db(power(Y[i]))
        return spread(a, 0, 100) | b, fx, fy - fx, synthetic(X[i])

    with concurrent.futures.ThreadPoolExecutor(8) as pool:
        loaded = list(pool.map(load, range(len(rows))))
    reference, bad = {}, np.zeros(frames, bool)
    for mode in (0, 1):
        gains = [loaded[i][2][(loaded[i][1] > -50) & ~loaded[i][3]] for i, r in enumerate(rows) if r[0] == mode and r[1] in REFERENCE_KNOBS]
        reference[mode] = float(np.median(np.concatenate(gains)))
        for i, r in enumerate(rows):
            if r[0] == mode and r[1] in REFERENCE_KNOBS:
                bad |= (loaded[i][1] > -60) & (np.abs(loaded[i][2] - np.median(loaded[i][2][loaded[i][1] > -50])) > 1.0)
    bad = spread(bad, 3, 3)
    music, synth = np.zeros((len(rows), frames), np.float32), np.zeros((len(rows), frames), np.float32)
    for i, (mode, knob, number, _) in enumerate(rows):
        clipped, _, _, s = loaded[i]
        b = np.concatenate([bad[SHIFT_FRAMES:], np.zeros(SHIFT_FRAMES, bool)]) if number in SHIFTED else bad
        music[i] = ~(b | clipped | spread(s, 100, 300))
        synth[i] = ~(b | clipped) & s
    np.save(out / "z.npy", np.array([[r[1], r[0]] for r in rows], np.float32))
    np.save(out / "numbers.npy", np.array([r[2] for r in rows]))
    np.save(out / "mask_music.npy", music)
    np.save(out / "mask_synthetic.npy", synth)
    (out / "reference.json").write_text(json.dumps({"compress_db": reference[0], "limit_db": reference[1]}))
    s = loaded[0][3].astype(int)
    edges = np.flatnonzero(np.diff(np.pad(s, 1)))
    print(series, "rows", len(rows), "reference", reference, "synthetic blocks (s):", [(a // 100, b // 100) for a, b in edges.reshape(-1, 2)])
    print("  faulty at PR 5-20: %.2f %% of all frames; music scored: %.1f to %.1f %% of a row; synthetic scored: %.1f %%"
          % (100 * bad.mean(), 100 * music.mean(axis=1).min(), 100 * music.mean(axis=1).max(), 100 * synth.mean()))


if __name__ == "__main__":
    main()
