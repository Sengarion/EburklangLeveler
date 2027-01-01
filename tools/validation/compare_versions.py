# SPDX-FileCopyrightText: 2026 Holtackers
# SPDX-License-Identifier: AGPL-3.0-only
"""Renders the same sound through the model of two versions and counts the samples that differ.

Usage:  python3 -I tools/validation/compare_versions.py <repository with the tags> <before> <after> [out.json]

before, after: tags or commits. The units of 0.3.0 and later are set to Tolerance 0, where they are all the fitted model.
Takes some seconds. The exit code is 1 if a sample differs.
"""
import json, os, pathlib, platform, re, subprocess, sys, tempfile

HERE = pathlib.Path(__file__).resolve().parent
COMPILER = os.environ.get("CXX", "clang++")
FLAGS = ["-std=c++20", "-O3", "-DNDEBUG"]  # as CMake's Release


def text(*command):
    return subprocess.run([str(c) for c in command], capture_output=True, text=True, check=True).stdout.strip()


def main():
    repository, *versions = sys.argv[1:4]
    report = {"tool": "tools/validation/compare_versions.py"}
    with tempfile.TemporaryDirectory() as folder:
        work = pathlib.Path(folder)
        objects = []
        for side, version in zip(("before", "after"), versions):
            commit = text("git", "-C", repository, "rev-parse", version + "^{commit}")
            (work / side).mkdir()
            archive = subprocess.run(["git", "-C", repository, "archive", commit, "Source/dsp"], capture_output=True, check=True).stdout
            subprocess.run(["tar", "x", "-C", work / side], input=archive, check=True)
            header = (work / side / "Source/dsp/ReferenceLeveler.h").read_text()
            namespace = re.search(r"namespace (\w+)::dsp", header)[1]
            units = "setUnits" in header
            defines = [f"-DSIDE={side}", f"-D{namespace}={side}_version", f"-DNAMESPACE={namespace}"] + ["-DHAS_UNITS"] * units
            objects.append(work / f"{side}.o")
            subprocess.run([COMPILER, *FLAGS, *defines, f"-I{work / side / 'Source'}", "-c", HERE / "compare_versions.cpp", "-o", objects[-1]], check=True)
            report[side] = {"version": version, "commit": commit, "tolerance": 0 if units else "none in this version"}
        subprocess.run([COMPILER, *FLAGS, "-DMAIN", HERE / "compare_versions.cpp", *objects, "-pthread", "-o", work / "compare"], check=True)
        result = json.loads(text(work / "compare"))
    report |= {
        "compiler": text(COMPILER, "--version").splitlines()[0], "flags": " ".join(FLAGS),
        "system": f"{platform.system()} {platform.machine()}",
        "sample_rates_hz": [44100, 48000, 88200, 96000, 176400, 192000],
        "oversampling": "2, 4 and 8, as far as the processing rate stays within 384 kHz",
        "modes": ["Compress", "Limit"], "stereo": ["Dual-Mono", "Linked"],
        "peak_reduction": [0, 30, 50, 70, 100], "gain_db": [0, 20],
        "input": "one second from silence, made by makeInput() in compare_versions.cpp: decaying beats, a rising tone, a 3.1 kHz tone "
                 "and noise from a fixed xorshift generator, different on left and right",
        "compared": "the model's output in double precision, both channels, bit for bit"} | result
    print(json.dumps(report, indent=1))
    if len(sys.argv) > 4:
        pathlib.Path(sys.argv[4]).write_text(json.dumps(report, indent=1) + "\n")
    sys.exit(1 if result["non_identical_samples"] else 0)


main()
