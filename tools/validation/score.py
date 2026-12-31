#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 Holtackers
# SPDX-License-Identifier: AGPL-3.0-only
"""Score model output against the recordings, the same way for every model.

Gain reduction here is the output/input level ratio in short frames, relative to Peak Reduction 0. It is estimated from audio
pairs; nobody measured the photocell. Reported per mode, per Peak Reduction position and per kind of material:

  envelope   10 ms frames: RMS, median, 95th percentile and largest error in dB
  onsets     the first 30 ms after the input jumps by 10 dB or more, 5 ms frames
  settled    50 ms frames whose input level held within 1 dB for 0.5 s: the static curve
  recovery   after the input drops: time to half the gain reduction, and what is left 1 and 2 s later. 3, 5 and 10 s can't be
             read: the programme returns before that
  residual   energy of (model - recording) over energy of the recording, in dB, with one constant delay per
             model taken out: the one that fits best at Peak Reduction 0, a fraction of a sample

Usage:  <python with NumPy> -I tools/validation/score.py data/converted/train out.json name=model.npy [name=model.npy ...] [--knobs 3,6,9] [--above 15]

--above HZ takes everything below that frequency out of recording and model alike, without shifting phase. The recorded units
add a slow wobble below 10 Hz under heavy reduction; nobody hears it, but it moves the level of 10 ms frames.
"""

import json
import pathlib
import sys

import numpy as np

FS = 48000
KINDS = {"train": {"sweeps": (28.0, 43.0), "programme": (43.0, 95.0), "bass": (108.0, 122.0)}, "test": {}}
DROPS = {"train": (101.05, 105.26), "test": ()}


def highpass(a, hz):
    """Eighth order in level, no phase shift."""
    if not hz:
        return a
    size = 1 << int(np.ceil(np.log2(len(a) + 2 * FS)))
    r = (np.fft.rfftfreq(size, 1 / FS) / hz) ** 8
    return np.fft.irfft(np.fft.rfft(np.asarray(a, np.float64), size) * (r / (1 + r)), size)[: len(a)]


def db(power):
    return 10.0 * np.log10(np.maximum(power, 1e-20))


def frames(a, hop):
    n = len(a) // hop
    return db(np.mean(np.asarray(a[: n * hop], np.float64).reshape(n, hop) ** 2, axis=1))


def stats(e):
    e = np.concatenate(e) if isinstance(e, list) else e
    if len(e) == 0:
        return None
    a = np.abs(e)
    return {"rms": float(np.sqrt(np.mean(e**2))), "mean": float(np.mean(e)), "median": float(np.median(a)),
            "p95": float(np.percentile(a, 95)), "max": float(a.max()), "frames": len(e)}


def recovery(x, out, reference, t0):
    """Half-recovery time and leftovers, in 5 ms frames, from the frame where the input has dropped."""
    hop = 240
    first = int((t0 - 0.3) * FS)
    part = slice(first, first + int(2.6 * FS))
    fx, fo = frames(x[part], hop), frames(out[part], hop)
    gain = fo - fx - reference
    fall = int(np.argmin(np.diff(np.convolve(fx, np.ones(3) / 3, "same")[10:80])) + 10)
    before = float(np.median(gain[fall - 12 : fall - 4]))
    if before > -2.0:
        return None
    late = np.flatnonzero(gain[fall:] > 0.5 * before)
    at = lambda s: float(np.median(gain[fall + int(s * 200) - 5 : fall + int(s * 200) + 5]))
    return {"before_db": before, "half_ms": 5.0 * float(late[0]) if len(late) else None, "left_1s": at(1.0), "left_2s": at(2.0)}


def delayed(v, samples):
    n = 1 << int(np.ceil(np.log2(len(v) + 64)))
    return np.fft.irfft(np.fft.rfft(v, n) * np.exp(-2j * np.pi * np.arange(n // 2 + 1) * samples / n), n)


def delay_at_zero(model, recording):
    """Samples by which the recording lags the model: slope of the cross-spectrum's phase, 1 to 10 kHz."""
    n = 8192
    w = np.hanning(n)
    cross = sum(np.fft.rfft(w * recording[k : k + n]) * np.fft.rfft(w * model[k : k + n]).conj() for k in range(0, len(model) - n, n // 2))
    f = np.arange(len(cross)) * FS / n
    band = (f > 1000) & (f < 10000)
    turn = 2 * np.pi * f[band] / FS
    return float(-np.sum(np.angle(cross[band]) * turn * abs(cross[band])) / np.sum(turn**2 * abs(cross[band])))


def main():
    root = pathlib.Path(sys.argv[1])
    split = root.name
    knobs, above = None, 0.0
    names = {}
    args = sys.argv[3:]
    while args:
        a = args.pop(0)
        if a == "--knobs":
            knobs = {int(k) for k in args.pop(0).split(",")}
        elif a == "--above":
            above = float(args.pop(0))
        else:
            k, v = a.split("=", 1)
            names[k] = np.load(v, mmap_mode="r")
    x, y = np.load(root / "x.npy", mmap_mode="r"), np.load(root / "y.npy", mmap_mode="r")
    z, mask = np.load(root / "z.npy"), np.load(root / "mask.npy")[0] > 0.5
    reference = {}
    for m in (0, 1):
        i = int(np.flatnonzero((z[:, 0] == 0) & (z[:, 1] == m))[0])
        fx, fy = frames(x[i], 480), frames(y[i], 480)
        reference[m] = float(np.median((fy - fx)[fx > -45]))
    report = {}
    for name, model in names.items():
        groups = {}
        settled, onsets, rec, energy = {}, {}, [], {}
        zero = int(np.flatnonzero((z[:, 0] == 0) & (z[:, 1] == 0))[0])
        delay = delay_at_zero(np.asarray(model[zero], np.float64), np.asarray(y[zero], np.float64))
        for i in range(len(z)):
            knob, mode = int(z[i, 0]), int(z[i, 1])
            if knobs is not None and knob not in knobs:
                continue
            n = min(model.shape[1], x.shape[1]) // 480 * 480
            a, b, c = x[i, :n], highpass(y[i, :n], above), highpass(model[i, :n], above)
            fx, fy, fm = frames(a, 480), frames(b, 480), frames(c, 480)
            ok = (fx > -50) & mask[: len(fx)]
            ok[:100] = False
            e = fm - fy
            groups.setdefault("all", []).append(e[ok])
            groups.setdefault("limit" if mode else "compress", []).append(e[ok])
            groups.setdefault(f"knob {knob}", []).append(e[ok])
            for kind, (t0, t1) in KINDS[split].items():
                s = slice(int(t0 * 100), int(t1 * 100))
                groups.setdefault(kind, []).append(e[s][ok[s]])
            hx, hy, hm = frames(a, 2400), frames(b, 2400), frames(c, 2400)
            steady = np.zeros(len(hx), bool)
            steady[9:] = np.ptp(np.lib.stride_tricks.sliding_window_view(hx, 10), axis=1) < 1.0
            steady &= np.min(ok[: len(hx) * 5].reshape(-1, 5), axis=1)
            settled.setdefault("all", []).append((hm - hy)[steady])
            gx, gy, gm = frames(a, 240), frames(b, 240), frames(c, 240)
            before = np.array([np.max(gx[max(0, k - 20) : k]) if k > 20 else 0.0 for k in range(len(gx))])
            jump = np.flatnonzero((gx > before + 10) & (gx > -35))
            for k in jump:
                if k + 6 < len(gx) and ok[k // 2] and ok[min(len(ok) - 1, k // 2 + 3)]:
                    onsets.setdefault("all", []).append((gm - gy)[k : k + 6])
            for t0 in DROPS[split]:
                r, q = recovery(a, b, reference[mode], t0), recovery(a, c, reference[mode], t0)
                if r and q:
                    rec.append({"knob": knob, "mode": mode, "drop_s": t0, "recorded": r, "model": q})
            keep = np.repeat(ok, 480)
            d = delayed(np.asarray(c, np.float64), delay)[: len(b)][keep] - np.asarray(b, np.float64)[keep]
            energy[f"{knob}/{mode}"] = float(db(np.sum(d**2)) - db(np.sum(np.asarray(b, np.float64)[keep] ** 2)))
        report[name] = {"envelope": {k: stats(v) for k, v in groups.items()}, "settled": stats(settled.get("all", [])) if settled else None,
                        "delay_samples": delay, "onsets": stats(onsets["all"]) if onsets else None, "recovery": rec, "residual_db": energy}
    pathlib.Path(sys.argv[2]).write_text(json.dumps(report, indent=1))
    width = max(len(n) for n in names) + 2
    f = lambda s: f"{s['rms']:6.3f} {s['mean']:+6.3f} {s['median']:6.3f} {s['p95']:6.3f} {s['max']:6.2f} {s['frames']:7d}" if s else "unavailable"
    print("group         model".ljust(14 + width) + "   RMS   mean  median   95%    max   frames")
    for g in next(iter(report.values()))["envelope"]:
        for n in names:
            print(g.ljust(14) + n.ljust(width) + f(report[n]["envelope"][g]))
    for g in ("settled", "onsets"):
        for n in names:
            print(g.ljust(14) + n.ljust(width) + f(report[n][g]))
    for n in names:
        rec = report[n]["recovery"]
        if rec:
            d = [(q["model"]["half_ms"] or np.nan) - (q["recorded"]["half_ms"] or np.nan) for q in rec]
            l1 = [q["model"]["left_1s"] - q["recorded"]["left_1s"] for q in rec]
            l2 = [q["model"]["left_2s"] - q["recorded"]["left_2s"] for q in rec]
            h = [q["recorded"]["half_ms"] for q in rec if q["recorded"]["half_ms"]]
            print(f"recovery      {n.ljust(width)}half time: recorded median {np.median(h):.0f} ms, model error median {np.nanmedian(np.abs(d)):.0f} ms;"
                  f" gain reduction left after 1 s: error RMS {np.sqrt(np.mean(np.square(l1))):.2f} dB, 2 s: {np.sqrt(np.mean(np.square(l2))):.2f} dB ({len(rec)} drops)")
        r = list(report[n]["residual_db"].values())
        print(f"residual      {n.ljust(width)}median {np.median(r):.1f} dB, worst {max(r):.1f} dB (delay {report[n]['delay_samples']:.3f} samples)")


if __name__ == "__main__":
    main()
