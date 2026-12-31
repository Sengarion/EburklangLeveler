#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 Holtackers
# SPDX-License-Identifier: AGPL-3.0-only
"""Survey the SignalTrain LA2A recordings: format, delay, polarity, level, repeats. Looks at no model.

Usage:  <python with NumPy> -I tools/dataset/signaltrain_survey.py <unpacked folder> <out.json>
"""

import concurrent.futures
import hashlib
import json
import pathlib
import re
import struct
import sys

import numpy as np


def wav(path):
    """Memory-mapped first channel, rate, format. Only 32-bit float and 16-bit PCM."""
    with open(path, "rb") as f:
        head = f.read(4096)
    at, rate, fmt, ch, bits = 12, 0, 0, 0, 0
    while True:
        tag, size = head[at : at + 4], struct.unpack_from("<I", head, at + 4)[0]
        if tag == b"fmt ":
            fmt, ch, rate, _, _, bits = struct.unpack_from("<HHIIHH", head, at + 8)
        if tag == b"data":
            break
        at += 8 + size + (size & 1)
    kind = {(3, 32): "<f4", (1, 16): "<i2"}[(fmt, bits)]
    size = min(size, path.stat().st_size - at - 8)
    return np.memmap(path, kind, "r", at + 8, (size // (bits // 8) // ch, ch))[:, 0], rate, (fmt, ch, bits)


def delay(x, y, n=1 << 17):
    """Samples y is behind x, and the sign and size of the correlation."""
    X, Y = np.fft.rfft(x, 2 * n), np.fft.rfft(y, 2 * n)
    c = np.fft.irfft(np.conj(X) * Y)
    k = int(np.argmax(np.abs(c)))
    return (k if k < n else k - 2 * n), float(c[k] / np.sqrt(np.sum(x**2) * np.sum(y**2) + 1e-30))


def one(args):
    a, b, split, number, series, mode, knob = args
    x, rate, form = wav(a)
    y, rate2, form2 = wav(b)
    n = min(len(x), len(y))
    out = {"number": number, "split": split, "series": series, "mode": mode, "knob": knob, "rate": rate, "format": form, "same": rate == rate2 and form == form2,
           "samples": [len(x), len(y)], "input_md5": hashlib.md5(x[: 60 * rate].tobytes()).hexdigest()[:8], "delays": []}
    for s in np.linspace(0.05, 0.9, 8):
        p = slice(int(n * s), int(n * s) + (1 << 17))
        u, v = np.array(x[p], float), np.array(y[p], float)
        if np.sqrt(np.mean(u**2)) > 1e-3:
            out["delays"].append(delay(u, v))
    f = rate // 100
    m = n // f
    e = [10 * np.log10(np.mean(np.asarray(w[: m * f], np.float64).reshape(m, f) ** 2, axis=1) + 1e-20) for w in (x, y)]
    loud = e[0] > -50
    out.update(finite=bool(np.isfinite(x).all() and np.isfinite(y).all()), peak=[float(np.abs(x).max()), float(np.abs(y).max())],
               rms=[float(np.median(q[loud])) for q in e], loud=float(loud.mean()), quiet_output=float(np.percentile(e[1], 1)),
               gain=[float(np.percentile((e[1] - e[0])[loud], p)) for p in (1, 10, 50, 90, 99)])
    return out


def main():
    root = pathlib.Path(sys.argv[1])
    jobs = []
    for t in root.rglob("target_*.wav"):
        number, series, mode, knob = re.fullmatch(r"target_(\d+)_LA2A_(\w+?)__(\d)__(\d+)\.wav", t.name).groups()
        jobs.append((t.with_name(f"input_{number}_.wav"), t, t.parent.name, int(number), series, int(mode), int(knob)))
    with concurrent.futures.ThreadPoolExecutor(8) as pool:
        rows = sorted(pool.map(one, jobs), key=lambda r: (r["series"], r["mode"], r["knob"], r["number"]))
    pathlib.Path(sys.argv[2]).write_text(json.dumps(rows, indent=1))
    for r in rows:
        d = [k for k, _ in r["delays"]]
        c = [q for _, q in r["delays"]]
        print(r["number"], r["split"][:2], r["series"], r["mode"], f"{r['knob']:3d}", r["rate"], r["format"], r["samples"][0], r["samples"][1] - r["samples"][0], r["input_md5"],
              "delay", min(d), int(np.median(d)), max(d), f"corr {min(c):+.2f}..{max(c):+.2f}", "gain", " ".join(f"{g:6.2f}" for g in r["gain"]),
              "peak %.2f %.2f" % tuple(r["peak"]), "" if r["finite"] and r["same"] else "PROBLEM")


if __name__ == "__main__":
    main()
