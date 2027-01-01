# SPDX-FileCopyrightText: 2026 Holtackers
# SPDX-License-Identifier: AGPL-3.0-only
"""Writes the test signals of docs/CAPTURE_PROTOCOL.md: python -I capture_signals.py <folder> [sample rate]

Four WAV files (24 bit, stereo) and a cue list for each, in seconds. Needs NumPy.
"""
import csv, pathlib, sys
import numpy as np

PROBE = -50.0  # dBFS of the quiet 1 kHz tone that shows the gain while nothing is compressed


def db(x):
    return 10 ** (x / 20)


class Track:
    def __init__(self, rate):
        self.rate, self.parts, self.cues, self.length = rate, [], [], 0

    def add(self, name, left, right=None):
        self.cues.append((round(self.length / self.rate, 6), round(len(left) / self.rate, 6), name))
        self.parts.append(np.array([left, left if right is None else right]))
        self.length += len(left)

    def tone(self, seconds, level, *frequencies):
        """Sines of equal level, `level` being the peak of them all; 1 ms ramps, so an edge isn't a click."""
        t = np.arange(round(seconds * self.rate)) / self.rate
        x = sum(np.sin(2 * np.pi * f * t) for f in frequencies) * db(level) / len(frequencies)
        n = max(1, round(0.001 * self.rate))
        ramp = np.minimum(1, np.minimum(np.arange(len(t)), np.arange(len(t))[::-1]) / n)
        return x * ramp

    def probe(self, seconds, name="probe"):
        self.add(name, self.tone(seconds, PROBE, 1000))

    def silence(self, seconds, name="silence"):
        self.add(name, np.zeros(round(seconds * self.rate)))

    def start(self):
        self.silence(1)
        click = np.zeros(self.rate)
        click[0] = db(-6)
        self.add("click: for lining up, and for polarity", click)
        self.add("calibration, 1 kHz, -20 dBFS", self.tone(5, -20, 1000))

    def save(self, folder, name):
        x = np.concatenate(self.parts, axis=1)
        assert np.abs(x).max() <= 1
        ints = np.round(x.T * (2**23 - 1)).astype("<i4").reshape(-1, 1).view(np.uint8).reshape(-1, 4)[:, :3].tobytes()
        u = lambda value, size: int(value).to_bytes(size, "little")
        head = b"WAVEfmt " + u(16, 4) + u(1, 2) + u(2, 2) + u(self.rate, 4) + u(self.rate * 6, 4) + u(6, 2) + u(24, 2)
        head += b"data" + u(len(ints), 4)
        (folder / f"{name}.wav").write_bytes(b"RIFF" + u(len(head) + len(ints), 4) + head + ints)
        with open(folder / f"{name}.csv", "w", newline="") as file:
            csv.writer(file).writerows([("start", "length", "what")] + self.cues)
        print(f"{name}.wav  {self.length / self.rate / 60:5.1f} min")


def main():
    folder = pathlib.Path(sys.argv[1])
    folder.mkdir(parents=True, exist_ok=True)
    rate = int(sys.argv[2]) if len(sys.argv) > 2 else 48000

    a = Track(rate)
    a.start()
    for level in range(-40, 1, 5):
        a.add(f"step, 1 kHz, {level} dBFS", a.tone(2, level - 0.1 * (level == 0), 1000))
    a.probe(10)
    for length in (0.01, 0.03, 0.1, 0.3, 1.0):
        a.add(f"burst, 1 kHz, -6 dBFS, {length} s", a.tone(length, -6, 1000))
        a.probe(6)
    for length in (0.002, 0.005, 0.02, 0.1):
        a.add(f"treble burst, 10 kHz, -6 dBFS, {length} s", a.tone(length, -6, 10000))
        a.probe(4)
    a.add("long loud tone, 1 kHz, -3 dBFS", a.tone(10, -3, 1000))
    a.probe(20, "probe: recovery at 1, 2, 3, 5 and 10 s")
    for frequency in (25, 35, 45, 60, 100):
        for level in (-12, -3):
            a.add(f"bass, {frequency} Hz, {level} dBFS", a.tone(2, level, frequency))
            a.probe(1)
    for pair in ((60, 7000), (1000, 1100), (10000, 11000)):
        for level in (-12, -3):
            a.add(f"two tones, {pair[0]} and {pair[1]} Hz, {level} dBFS", a.tone(3, level, *pair))
    for frequency in (100, 300, 1000, 3000):
        for level in (-20, -10, -3):
            a.add(f"harmonics, {frequency} Hz, {level} dBFS", a.tone(2, level, frequency))
    t = np.arange(10 * rate) / rate
    sweep = np.sin(2 * np.pi * 20 * 10 / np.log(1000) * (np.exp(t / 10 * np.log(1000)) - 1))
    for level, sign in ((-20, 1), (-6, 1), (-6, -1)):
        a.add(f"sweep, 20 Hz to 20 kHz, {level} dBFS" + (", inverted" if sign < 0 else ""), sign * db(level) * sweep)
        a.probe(2)
    a.silence(1)
    a.save(folder, "1-settings")

    b = Track(rate)
    b.start()
    b.silence(600, "ten minutes of darkness")
    b.add("loud tone, 1 kHz, -6 dBFS", b.tone(30, -6, 1000))
    b.probe(30)
    b.save(folder, "2-darkness")

    c = Track(rate)
    c.start()
    c.add("long exposure, 1 kHz, -6 dBFS", c.tone(300, -6, 1000))
    c.probe(60)
    c.save(folder, "3-exposure")

    d = Track(rate)
    d.start()
    none = np.zeros(4 * rate)
    for frequency in (100, 1000):
        x = d.tone(4, -6, frequency)
        for name, left, right in (("both alike", x, x), ("left only", x, none), ("right only", none, x),
                                  ("opposite polarity", x, -x), ("right 6 dB lower", x, x / 2)):
            d.add(f"stereo, {frequency} Hz, {name}", left, right)
            d.probe(4)
    d.save(folder, "4-linked-pair")


main()
