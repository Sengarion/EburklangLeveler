#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 Holtackers
# SPDX-License-Identifier: AGPL-3.0-only
"""Second and third harmonic of the recorded sine sweeps, with their phase, as targets for leveler-fit --harmonics.

Each window of a sweep is compared with e^(i h phase), where phase is that of the row's own input at every sample, so the sweep's
movement within the window doesn't smear anything. A harmonic is stated relative to the fundamental and at the moment the
fundamental peaks: c_h = H_h |H_1|^(h-1) / H_1^h. A pure delay leaves it alone. 180 degrees means flattened peaks.

Writes in <folder>: sweep_phase.npy (rows, samples: both sweeps one after the other) and harmonics.npy (rows, windows * 8:
first sample in the recording, first sample in sweep_phase, length, Hz, Re c2, Im c2, Re c3, Im c3).

Usage:  <python with NumPy> -I tools/dataset/harmonics.py data/converted/train
"""

import pathlib
import sys

import numpy as np

FS = 48000
SWEEPS = ((28.0, 31.0), (35.7, 38.5))  # seconds in the training recording
RANGE = (70.0, 2500.0)


def analytic(v):
    n = len(v)
    f = np.fft.fft(v)
    f[0] = 0
    f[n // 2 + 1 :] = 0
    f[1 : n // 2] *= 2
    return np.fft.ifft(f)


def harmonics(y, phase):
    w = np.blackman(len(y))
    h1, h2, h3 = (np.sum(y * w * np.exp(-1j * h * phase)) for h in (1, 2, 3))
    turn = h1 / abs(h1)
    return h2 / abs(h1) / turn**2, h3 / abs(h1) / turn**3


def main():
    root = pathlib.Path(sys.argv[1])
    x, y = (np.load(root / f"{k}.npy", mmap_mode="r") for k in "xy")
    phases, windows, targets = [], [], []
    for i in range(len(x)):
        row, offset, all_phases = [], 0, []
        for a, b in SWEEPS:
            a, b = int(a * FS), int(b * FS)
            e = analytic(np.asarray(x[i, a:b], np.float64))
            phase = np.unwrap(np.angle(e))
            at = 2400
            while at + 6000 < b - a:
                hz = (phase[at + 2400] - phase[at]) / 2400 * FS / 2 / np.pi
                n = 2400 if hz > 250 else 6000
                part = slice(at, at + n)
                level = 20 * np.log10(np.sqrt(np.mean(np.asarray(x[i, a + at : a + at + n], np.float64) ** 2)) + 1e-9)
                steady = np.ptp(np.abs(e[part])) < 0.5 * np.mean(np.abs(e[part]))
                # Windows are chosen on row 0's input, so every row has the same number of them.
                if i == 0 and RANGE[0] < hz < RANGE[1] and level > -30 and steady:
                    windows.append((a, at, n, offset))
                at += 1500
            all_phases.append((a, phase, offset))
            offset += b - a
        phases.append(np.concatenate([np.mod(p, 2 * np.pi) for _, p, _ in all_phases]))
        for a, at, n, o in windows:
            phase = next(p for start, p, _ in all_phases if start == a)[at : at + n]
            c2, c3 = harmonics(np.asarray(y[i, a + at : a + at + n], np.float64), phase)
            row += [a + at, o + at, n, (phase[-1] - phase[0]) / (n - 1) * FS / 2 / np.pi, c2.real, c2.imag, c3.real, c3.imag]
        targets.append(row)
    np.save(root / "sweep_phase.npy", np.array(phases, np.float32))
    np.save(root / "harmonics.npy", np.array(targets, np.float32))
    h = np.array(targets).reshape(len(x), -1, 8)
    print(h.shape[1], "windows per row,", np.round(np.sort(h[0, :, 3])).astype(int).tolist(), "Hz")


if __name__ == "__main__":
    main()
