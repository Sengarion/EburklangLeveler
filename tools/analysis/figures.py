#!/usr/bin/env python3
# SPDX-FileCopyrightText: 2026 Holtackers
# SPDX-License-Identifier: AGPL-3.0-only
"""Draw the figures in docs/figures as plain SVG (no plotting library).

Usage:  <python with NumPy> -I tools/analysis/figures.py data/converted/train data/validation docs/figures A=a.npy B=b.npy C=c.npy D=d.npy E=e.npy
"""

import importlib.util
import json
import pathlib
import sys

import numpy as np

INK, SOFT, GRID, SURFACE = "#191919", "#666666", "#e6e6e6", "#ffffff"
COLOURS = {"A": "#257de0", "B": "#f47230", "C": "#00b894", "D": "#f2a600", "E": "#6a4ce2"}
NAMES = {"A": "A single state", "B": "B two-stage", "C": "C photoconductor", "D": "D with full traps", "E": "E trapping"}
FS = 48000


def db(p):
    return 10 * np.log10(np.maximum(p, 1e-20))


def frames(a, hop):
    n = len(a) // hop
    return db(np.mean(np.asarray(a[: n * hop], np.float64).reshape(n, hop) ** 2, axis=1))


class Chart:
    def __init__(self, title, subtitle, xlabel, ylabel, xs, ys, xticks, yticks, w=760, h=420, log=False, right=150):
        self.l, self.t, self.r, self.b, self.w, self.h = 62, 74, right, 50, w, h
        self.xs, self.ys, self.log = xs, ys, log
        self.out = [f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {w} {h}" width="{w}" height="{h}" font-family="system-ui, -apple-system, Helvetica, Arial, sans-serif" font-size="12">',
                    f'<rect width="{w}" height="{h}" fill="{SURFACE}"/>',
                    self.text(16, 26, title, INK, 16, weight=600), self.text(16, 45, subtitle, SOFT)]
        for v in yticks:
            self.out += [f'<line x1="{self.l}" x2="{w - self.r}" y1="{self.y(v):.1f}" y2="{self.y(v):.1f}" stroke="{GRID}"/>',
                         self.text(self.l - 8, self.y(v) + 4, f"{v:g}", SOFT, anchor="end")]
        for v, label in xticks:
            self.out.append(self.text(self.x(v), h - self.b + 18, label, SOFT, anchor="middle"))
        self.out += [self.text((self.l + w - self.r) / 2, h - 10, xlabel, SOFT, anchor="middle"),
                     self.text(self.l - 46, self.t - 10, ylabel, SOFT)]

    def x(self, v):
        a, b = self.xs
        f = np.log(v / a) / np.log(b / a) if self.log else (v - a) / (b - a)
        return self.l + f * (self.w - self.r - self.l)

    def y(self, v):
        a, b = self.ys
        return self.h - self.b - (v - a) / (b - a) * (self.h - self.b - self.t)

    @staticmethod
    def text(x, y, s, fill, size=12, anchor="start", weight=400):
        s = str(s).replace("&", "&amp;").replace("<", "&lt;")
        return f'<text x="{x:.1f}" y="{y:.1f}" fill="{fill}" font-size="{size}" text-anchor="{anchor}" font-weight="{weight}">{s}</text>'

    def line(self, xs, ys, colour, width=2, dash=None):
        p = " ".join(f"{self.x(a):.1f},{self.y(b):.1f}" for a, b in zip(xs, ys))
        self.out.append(f'<polyline points="{p}" fill="none" stroke="{colour}" stroke-width="{width}" stroke-linejoin="round"' + (f' stroke-dasharray="{dash}"' if dash else "") + "/>")

    def dot(self, x, y, colour, r=4):
        self.out.append(f'<circle cx="{self.x(x):.1f}" cy="{self.y(y):.1f}" r="{r}" fill="{colour}" stroke="{SURFACE}" stroke-width="2"/>')

    def label(self, x, y, s, dx=8):
        self.out.append(self.text(self.x(x) + dx, self.y(y) + 4, s, INK))

    def legend(self, items):
        x = self.w - self.r + 16
        for i, (name, colour, kind) in enumerate(items):
            y = self.t + 8 + 20 * i
            self.out.append(f'<circle cx="{x + 9}" cy="{y}" r="4" fill="{colour}"/>' if kind == "dot" else f'<line x1="{x}" x2="{x + 18}" y1="{y}" y2="{y}" stroke="{colour}" stroke-width="2"/>')
            self.out.append(self.text(x + 25, y + 4, name, INK))

    def save(self, path):
        path.write_text("\n".join(self.out + ["</svg>"]) + "\n")


def main():
    root, val, out = map(pathlib.Path, sys.argv[1:4])
    models = {a.split("=")[0]: np.load(a.split("=")[1], mmap_mode="r") for a in sys.argv[4:]}
    out.mkdir(parents=True, exist_ok=True)
    x, y, z = np.load(root / "x.npy", mmap_mode="r"), np.load(root / "y.npy", mmap_mode="r"), np.load(root / "z.npy")
    row = {(int(z[i, 0]), int(z[i, 1])): i for i in range(len(z))}

    # 1. Settled gain reduction by position, recording against model E.
    hop, need = 2400, 10
    for mode, name in ((0, "Compress"), (1, "Limit")):
        c = Chart(f"Settled gain reduction, {name}", "Input held within 1 dB for 0.5 s, between -23 and -19 dBFS RMS. Dots: recording. Line: model E.",
                  "Peak Reduction position", "dB", (0, 10), (-26, 1), [(k, str(k)) for k in range(11)], range(-25, 1, 5), right=130)
        rec, mod = [], []
        base = row[(0, mode)]
        f0 = frames(x[base], hop)
        steady = np.zeros(len(f0), bool)
        steady[need - 1:] = np.ptp(np.lib.stride_tricks.sliding_window_view(f0, need), axis=1) < 1.0
        steady &= (f0 > -23) & (f0 < -19)
        ref = np.median((frames(y[base], hop) - f0)[steady])
        for k in range(11):
            i = row[(k, mode)]
            fx = frames(x[i], hop)[steady]
            rec.append(float(np.median(frames(y[i], hop)[steady] - fx - ref)))
            mod.append(float(np.median(frames(models["E"][i], hop)[steady] - fx - ref)))
        c.line(range(11), mod, COLOURS["E"])
        for k in range(11):
            c.dot(k, rec[k], INK)
        c.legend([("Recording", INK, "dot"), ("Model E", COLOURS["E"], "line")])
        c.save(out / f"settled_{name.lower()}.svg")
        print(name, "settled frames", int(steady.sum()), "| recording", np.round(rec, 1).tolist(), "| model", np.round(mod, 1).tolist())

    # 2. Recovery after one drop, three positions, recording against models D and E.
    t0, before, after = 105.26, 0.25, 2.1
    for knob in (4, 7, 10):
        i = row[(knob, 0)]
        s = slice(int((t0 - before) * FS), int((t0 + after) * FS))
        ref = -3.39
        fx = frames(x[i, s], 480)
        t = np.arange(len(fx)) * 0.01 - before
        g = frames(y[i, s], 480) - fx - ref
        low = 5 * np.floor(min(g) / 5)
        c = Chart(f"Recovery at Peak Reduction {knob}, Compress", "10 ms frames after the programme drops by 12 dB. It keeps playing quietly, so this isn't a free decay.",
                  "seconds after the drop", "gain, dB", (-before, after), (low, 1), [(v, f"{v:g}") for v in (0, 0.5, 1, 1.5, 2)], np.arange(low, 1, 5 if low < -9 else 1), right=165)
        shown = [n for n in models if n in "DE"]  # the last two; more lines hide the recording
        for name in shown:
            c.line(t, frames(models[name][i, s], 480) - fx - ref, COLOURS[name])
        c.line(t, g, INK, 2)
        c.legend([("Recording", INK, "line")] + [(NAMES[n], COLOURS[n], "line") for n in shown])
        c.save(out / f"recovery_pr{knob}.svg")

    # 3. Error by position on the test recordings, all models.
    test = json.loads((val / "test.json").read_text())
    c = Chart("Error on the test recordings", "RMS of the 10 ms level error, both modes. Parameters were frozen first. A to C scored once, D and E in later rounds.",
              "Peak Reduction position", "dB RMS", (0, 10), (0, 1.4), [(k, str(k)) for k in range(11)], (0, 0.2, 0.4, 0.6, 0.8, 1.0, 1.2, 1.4), right=165)
    for name in models:
        e = [test[name]["envelope"][f"knob {k}"]["rms"] for k in range(11)]
        c.line(range(11), e, COLOURS[name])
        for k in range(11):
            c.dot(k, e[k], COLOURS[name])
    c.legend([(NAMES[n], COLOURS[n], "line") for n in models])
    c.save(out / "test_error.svg")

    # 4. Third harmonic along the sweeps, two positions: harmonics.npy is written by tools/dataset/harmonics.py.
    spec = importlib.util.spec_from_file_location("harmonics", pathlib.Path(__file__).resolve().parents[1] / "dataset" / "harmonics.py")
    tool = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(tool)
    windows, phase = np.load(root / "harmonics.npy").reshape(len(z), -1, 8), np.load(root / "sweep_phase.npy", mmap_mode="r")
    for knob in (3, 10):
        i = row[(knob, 0)]
        w = sorted((v for v in windows[i] if v[0] / FS > 33), key=lambda v: v[3])  # the louder sweep
        hz = [np.log10(v[3]) for v in w]
        level = lambda c: 20 * np.log10(abs(c))
        c = Chart(f"Third harmonic at Peak Reduction {knob}, Compress", "The louder rising sine sweep of the training recordings. 0 dB would be as loud as the tone itself.",
                  "Hz", "dB", (np.log10(70), np.log10(1200)), (-90, -20), [(np.log10(v), str(v)) for v in (100, 200, 500, 1000)], range(-90, -19, 10), right=165)
        for name in ("D", "E"):
            part = lambda v: (np.asarray(models[name][i, int(v[0]) : int(v[0] + v[2])], np.float64), np.asarray(phase[i, int(v[1]) : int(v[1] + v[2])], np.float64))
            c.line(hz, [level(tool.harmonics(*part(v))[1]) for v in w], COLOURS[name])
        c.line(hz, [level(complex(v[6], v[7])) for v in w], INK, 2)
        c.legend([("Recording", INK, "line")] + [(NAMES[n], COLOURS[n], "line") for n in ("D", "E")])
        c.save(out / f"third_harmonic_pr{knob}.svg")

    # 5. Model predictions: static curves.
    syn = json.loads((val / "synthetic.json").read_text())
    for mode in ("compress", "limit"):
        c = Chart(f"Predicted 1 kHz curves, {mode.capitalize()}", "MODEL PREDICTION, not a measurement. Output without make-up gain; one line per Peak Reduction position.",
                  "input, dBFS RMS", "output, dBFS RMS", (-60, -3), (-60, 0), [(v, str(v)) for v in range(-60, 0, 10)], range(-60, 1, 10), right=70)
        for pr in (2, 4, 6, 8, 10):
            p = [(q["in"], q["in"] + q["gain"]) for q in syn["static"] if q["mode"] == mode and q["pr"] == pr]
            c.line(*zip(*p), COLOURS["A"])
            c.label(p[-1][0], p[-1][1], f"PR {pr}")
        c.save(out / f"predicted_curves_{mode}.svg")


if __name__ == "__main__":
    main()
