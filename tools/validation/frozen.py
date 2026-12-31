#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 Holtackers
# SPDX-License-Identifier: AGPL-3.0-only
"""Retrospective validation of a frozen model by the rules of docs/VALIDATION.md. It fits dial gains where a tier says so and nothing else.

Usage:  python3 -I tools/validation/frozen.py manifest <checkout of the tag> <version> <out.json>
        <python with NumPy> -I tools/validation/frozen.py run <folder with leveler-fit and leveler-render> data/converted <work folder> <out.json>
        <python with NumPy> -I tools/validation/frozen.py table <out.json>
"""

import hashlib
import json
import pathlib
import subprocess
import sys

HERE = pathlib.Path(__file__).resolve().parent
PARAMS = HERE.parent / "fit" / "params" / "e.txt"
START, SECONDS = 790, 410  # 3c: scored part
WARM = 60  # the finished model starts this much earlier, so that its photocell has a past

read = lambda p: dict(line.split() for line in pathlib.Path(p).read_text().splitlines())
write = lambda p, v: pathlib.Path(p).write_text("".join(f"{k} {x}\n" for k, x in v.items()))


def manifest(root, version, out):
    root = pathlib.Path(root)
    git = lambda *a: subprocess.run(["git", "-C", root, *a], capture_output=True, text=True, check=True).stdout.strip()
    if git("status", "--porcelain"):
        raise SystemExit("the checkout has changes")
    files = ["tools/fit/params/e.txt"] + sorted(str(p.relative_to(root)) for p in (root / "Source" / "dsp").glob("*.h"))
    values = read(root / "tools/fit/params/e.txt")
    number = lambda v: float(v)
    pathlib.Path(out).write_text(json.dumps({
        "version": version, "commit": git("rev-parse", "HEAD"), "oversampling": 4,
        "fitted": {k: number(v) for k, v in values.items() if not k.startswith("u2.")},
        "second_unit_only": {k: number(v) for k, v in values.items() if k.startswith("u2.")},
        "sha256": {f: hashlib.sha256((root / f).read_bytes()).hexdigest() for f in files}}, indent=1) + "\n")


def run(tools, converted, work, out):
    import numpy as np

    sys.path.insert(0, str(HERE.parent / "dataset"))
    from harmonics import harmonics as measure

    tools, converted, work = (pathlib.Path(p) for p in (tools, converted, work))
    work.mkdir(parents=True, exist_ok=True)
    shipped = {k: v for k, v in read(PARAMS).items() if not k.startswith("u2.")}
    second = {k: v for k, v in read(PARAMS).items() if k.startswith("u2.")}
    dials = np.log([float(shipped[f"knob{k}"]) for k in range(2, 11)])
    db = lambda p: 10 * np.log10(np.maximum(p, 1e-20))
    call = lambda tool, *a: subprocess.run([tools / tool, *map(str, a)], stdout=subprocess.DEVNULL, check=True)

    def dial_gain(d):
        """As sidechainGain() in ReferenceLeveler.h."""
        g = float(np.exp(np.interp(d, range(2, 11), dials) + min(0.0, d - 2) * (dials[1] - dials[0])))
        return max(g * min(d, 1.0), 1e-6)

    def above(a, rate, hz):
        if not hz:
            return a
        size = 1 << int(np.ceil(np.log2(len(a) + 2 * rate)))
        r = (np.fft.rfftfreq(size, 1 / rate) / hz) ** 8
        return np.fft.irfft(np.fft.rfft(np.asarray(a, np.float64), size) * (r / (1 + r)), size)[: len(a)]

    def level(a, hop):
        n = len(a) // hop
        return db(np.mean(np.asarray(a[: n * hop], np.float64).reshape(n, hop) ** 2, axis=1))

    def stats(parts):
        e = np.concatenate(parts) if parts else np.array([])
        if not len(e):
            return None
        a = np.abs(e)
        return {"rms": round(float(np.sqrt(np.mean(e**2))), 4), "mean": round(float(e.mean()), 4), "median": round(float(np.median(a)), 4),
                "p95": round(float(np.percentile(a, 95)), 4), "max": round(float(a.max()), 2), "frames": len(e)}

    def score(model, recorded, fx, ok, z, full):
        """model, recorded: gain per frame in dB, relative to no compression."""
        groups = {}
        add = lambda name, e: groups.setdefault(name, []).append(e)
        for i in range(len(z)):
            e, good, x = model[i] - recorded[i], ok[i] & (fx[i] > -50), fx[i]
            dial = z[i, 0] * 10 / full
            add("all", e[good])
            add("limit" if z[i, 1] else "compress", e[good])
            add(f"dial {dial * 10:.0f}", e[good])
            for a, b in ((-9, 1), (1, 3), (3, 6), (6, 10), (10, 15), (15, 99)):
                add(f"reduction {max(a, 0)}-{b} dB" if b < 99 else "reduction over 15 dB", e[good & (-recorded[i] >= a) & (-recorded[i] < b)])
            if dial < 3:
                continue
            before = np.concatenate([np.full(10, 99.0), np.max(np.lib.stride_tricks.sliding_window_view(x, 10), axis=1)[:-1]])
            rise = np.zeros(len(x), bool)
            for k in np.flatnonzero((x > before + 10) & (x > -35)):
                rise[k : k + 3] = True
            power = np.concatenate([[0.0], np.cumsum(10 ** (x / 10))])
            wide = db((power[20:] - power[:-20]) / 20)  # from frame k on, 200 ms
            fall = np.zeros(len(x), bool)
            for k in np.flatnonzero(wide[:-20] > wide[20:] + 10) + 20:
                fall[k : k + 100] = True
            add("onsets", e[good & rise])
            add("recovery", e[good & fall])
        return {k: stats(v) for k, v in groups.items()}

    def finished(folder, z, fx, rate, scale, start, seconds, warm, hz, recorded_db):
        """Gains of the finished model at 4x and of the recording, both through the same filter; its amplifier is linear here, as harmonics are scored apart."""
        path = work / f"{folder.name}_4x.npy"
        if not path.exists():
            call("leveler-render", "--rows", folder, path, "--rate", rate, "--dial-scale", scale, "--from", start - warm, "--seconds", seconds + warm)
        y = np.load(path, mmap_mode="r")
        own = {0: 20 * np.log10(0.6766), 1: 20 * np.log10(0.6711)}
        real, first = np.load(folder / "y.npy", mmap_mode="r"), (start - warm) * rate
        gain = lambda a, i, zero: level(above(a, rate, hz), rate // 100)[warm * 100 :][: fx.shape[1]] - fx[i] - zero[int(z[i, 1])]
        return [np.array(v) for v in zip(*((gain(y[i], i, own), gain(real[i, first : first + y.shape[1]], i, recorded_db)) for i in range(len(z))))]

    report = {"kind": "retrospective", "parameters_sha256": hashlib.sha256(PARAMS.read_bytes()).hexdigest(), "scores": {}, "matched_dial_gains": {}}
    everything = ",".join(k for k in shipped if not k.startswith("knob"))

    # First unit, test recordings.
    folder = converted / "test"
    z, mask = np.load(folder / "z.npy"), np.load(folder / "mask.npy")[0] > 0.5
    x = np.load(folder / "x.npy", mmap_mode="r")
    params = work / "shipped.txt"
    write(params, shipped)
    for hz, band in ((15, "above 15 Hz"), (0, "full band")):
        extra = ["--fine"] + (["--above", hz] if hz else [])
        tool = lambda p, name: (call("leveler-fit", converted, "e", "eval", "--split", "test", "--params", p, *extra, "--gains", work / f"{name}.npy",
                                     "--recorded", work / "recorded.npy"), np.load(work / f"{name}.npy"))[1]
        frozen = tool(params, "first_frozen")
        recorded = np.load(work / "recorded.npy")
        n = recorded.shape[1]
        fx = np.array([level(x[i], 480)[:n] for i in range(len(z))])
        ok = np.tile(mask[:n], (len(z), 1))
        ok[:, :100] = False
        late = ok.copy()
        late[:, :2000] = False
        report["scores"][f"1 frozen, first unit | finished 4x | {band}"] = score(*finished(folder, z, fx, 48000, 1, 0, 0, 0, hz, {0: 20 * np.log10(0.6766), 1: 20 * np.log10(0.6711)}), fx, ok, z, 10)
        report["scores"][f"1 frozen, first unit | fitting tool | {band}"] = score(frozen, recorded, fx, ok, z, 10)
        matched = work / f"first_matched_{hz}.txt"
        if not matched.exists():
            call("leveler-fit", converted, "e", "fit", "--split", "test", "--params", params, "--save", matched, "--seconds", 20, "--iterations", 8, "--freeze", everything, *extra)
        report["matched_dial_gains"][f"first unit | {band}"] = {k: float(v) for k, v in read(matched).items() if k.startswith("knob")}
        report["scores"][f"2 the same after 20 s, frozen | fitting tool | {band}"] = score(frozen, recorded, fx, late, z, 10)
        report["scores"][f"2 dial matched, first unit | fitting tool | {band}"] = score(tool(matched, "first_matched"), recorded, fx, late, z, 10)
        print("first unit", band, flush=True)

    # Second unit, series 3c after 790 s.
    root = converted / "signaltrain"
    folder = root / "3c"
    z, x = np.load(folder / "z.npy"), np.load(folder / "x.npy", mmap_mode="r")
    positions = sorted({float(p) for p in z[:, 0]})
    reference = json.loads((folder / "reference.json").read_text())
    levels = {"reference": 10 ** (reference["compress_db"] / 20), "referencelimit": 10 ** (reference["limit_db"] / 20)}
    part = slice(START * 100, (START + SECONDS) * 100)
    fx = np.array([level(x[i, START * 44100 : (START + SECONDS) * 44100], 441) for i in range(len(z))])
    n = fx.shape[1]
    ok = np.load(folder / "mask_music.npy")[:, part][:, :n] > 0.5
    common = ["--split", "3c", "--rate", 44100, "--mask", "mask_music.npy", "--fine"]
    literal = {k: v for k, v in shipped.items() if not k.startswith("knob")} | levels | {f"knob{i}": dial_gain(p / 10) for i, p in enumerate(positions)}
    write(work / "second_literal.txt", literal)
    for hz, band in ((15, "above 15 Hz"), (0, "full band")):
        extra = common + (["--above", hz] if hz else [])

        def tool(p, name, *more):
            call("leveler-fit", root, "e", "eval", *extra, *more, "--params", p, "--from", START - WARM, "--gains", work / f"{name}.npy", "--recorded", work / "recorded.npy")
            return [np.load(work / f)[:, WARM * 100 :][:, :n] for f in (f"{name}.npy", "recorded.npy")]

        frozen, recorded = tool(work / "second_literal.txt", "second_frozen")
        report["scores"][f"3 frozen, second unit | finished 4x | {band}"] = score(*finished(folder, z, fx, 44100, 0.1, START, SECONDS, WARM, hz, {0: reference["compress_db"], 1: reference["limit_db"]}), fx, ok, z, 100)
        report["scores"][f"3 frozen, second unit | fitting tool | {band}"] = score(frozen, recorded, fx, ok, z, 100)
        matched = work / f"second_matched_{hz}.txt"
        if not matched.exists():
            call("leveler-fit", root, "e", "fit", *extra, "--params", work / "second_literal.txt", "--save", matched, "--seconds", 120, "--iterations", 8, "--freeze", everything)
        gains = {k: float(v) for k, v in read(matched).items() if k.startswith("knob")}
        report["matched_dial_gains"][f"second unit | {band}"] = gains
        report["scores"][f"4a dial matched, second unit | fitting tool | {band}"] = score(*tool(matched, "second_matched"), fx, ok, z, 100)

        # Added after the first run (docs/VALIDATION.md): one number for the whole unit, the mean distance between the matched and the literal dial from 40 up.
        level_db = 20 * np.mean([np.log10(gains[f"knob{i}"] / literal[f"knob{i}"]) for i, p in enumerate(positions) if p >= 40])
        report.setdefault("second_unit_level_db", {})[band] = round(float(level_db), 2)
        write(work / "second_level.txt", {k: float(v) * 10 ** (level_db / 20) if k.startswith("knob") else v for k, v in literal.items()})
        report["scores"][f"3b one level matched, second unit | fitting tool | {band}"] = score(*tool(work / "second_level.txt", "second_level"), fx, ok, z, 100)

        # Its own constants. The dial starts from 4a, moved to the scale of the gains fitted together with them.
        own = {k: v for k, v in shipped.items() if not k.startswith(("knob", "reference"))} | {k: v for k, v in second.items() if "knob" not in k}
        own |= {f"u2.{k}": v for k, v in levels.items()}
        shift = np.exp(np.mean([np.log(float(second[f"u2.knob{k}"]) / gains[f"knob{k}"]) for k in range(8, 21, 2)]))
        own |= {f"u2.{k}": v * shift for k, v in gains.items()}
        calibrated = work / f"second_own_{hz}.txt"
        if not calibrated.exists():
            write(work / "start.txt", own)
            call("leveler-fit", root, "e", "fit", *extra, "--unit", 2, "--params", work / "start.txt", "--save", calibrated, "--seconds", 120, "--iterations", 8,
                 "--freeze", ",".join(k for k in own if "knob" not in k))
        report["scores"][f"4b calibrated to the second unit | fitting tool | {band}"] = score(*tool(calibrated, "second_own", "--unit", 2), fx, ok, z, 100)
        print("second unit", band, flush=True)

    # Harmonics of the first unit's sweeps, finished model with its amplifier.
    folder = converted / "train"
    path = work / "train_amplifier_4x.npy"
    if not path.exists():
        call("leveler-render", "--rows", folder, path, "--amplifier", "--seconds", 45)
    y, phases, windows, z = np.load(path, mmap_mode="r"), np.load(folder / "sweep_phase.npy", mmap_mode="r"), np.load(folder / "harmonics.npy"), np.load(folder / "z.npy")
    table = {}
    for i in range(len(z)):
        for a, p, length, hz, *c in windows[i].reshape(-1, 8):
            a, p, length = int(a), int(p), int(length)
            for name, model, unit in zip(("second", "third"), measure(np.asarray(y[i, a : a + length], np.float64), np.asarray(phases[i, p : p + length], np.float64)),
                                         (complex(c[0], c[1]), complex(c[2], c[3]))):
                size, turn = 20 * np.log10(abs(model) / abs(unit)), np.degrees(np.angle(model / unit))
                for group in ("dial 20-100" if z[i, 0] >= 2 else "dial 0-10", f"dial {z[i, 0] * 10:.0f}"):
                    table.setdefault(name, {}).setdefault(group, []).append((size, turn, 20 * np.log10(abs(unit))))
    report["harmonics"] = {name: {g: {"size_db": stats([np.array(v)[:, 0]]), "phase_degrees": stats([np.array(v)[:, 1]]), "recorded_median_db": round(float(np.median(np.array(v)[:, 2])), 1)}
                                  for g, v in groups.items()} for name, groups in table.items()}
    pathlib.Path(out).write_text(json.dumps(report, indent=1) + "\n")


def table(path):
    report = json.loads(pathlib.Path(path).read_text())
    line = lambda name, s: f"| {name} | " + (f"{s['rms']:.3f} | {s['mean']:+.3f} | {s['median']:.3f} | {s['p95']:.3f} | {s['max']:.2f} | {s['frames']:,} |" if s else "- | - | - | - | - | 0 |")
    for title, groups in report["scores"].items():
        print(f"\n{title}\n\n| Group | RMS | Mean | Median | 95 % | Largest | Frames |\n|---|---|---|---|---|---|---|")
        for g, s in groups.items():
            print(line(g, s))
    for name, groups in report["harmonics"].items():
        print(f"\n{name} harmonic\n\n| Group | Recorded | Size: RMS, dB | mean | median | 95 % | Phase: RMS, degrees | mean | median | 95 % | Windows |\n" + "|---" * 11 + "|")
        for g, s in groups.items():
            a, b = s["size_db"], s["phase_degrees"]
            print(f"| {g} | {s['recorded_median_db']} | {a['rms']:.1f} | {a['mean']:+.1f} | {a['median']:.1f} | {a['p95']:.1f} | {b['rms']:.0f} | {b['mean']:+.0f} | {b['median']:.0f} | {b['p95']:.0f} | {a['frames']} |")


if __name__ == "__main__":
    {"manifest": manifest, "run": run, "table": table}[sys.argv[1]](*sys.argv[2:])
