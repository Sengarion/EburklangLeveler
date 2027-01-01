# SPDX-FileCopyrightText: 2026 Holtackers
# SPDX-License-Identifier: AGPL-3.0-only
"""Compares the wiki's (and some of the README's) figures with the code and the stored reports.

Usage:  python3 -I tools/docs/check_wiki.py <folder of the wiki> [--quick]

Needs clang++ for the calculated tables (wiki_figures.cpp, some seconds); --quick leaves them out. Changes nothing. The exit
code is 1 if something doesn't agree. What is checked is in main(); everything else in the wiki is written and read by hand.
"""
import json, os, pathlib, re, subprocess, sys, tempfile

ROOT = pathlib.Path(__file__).resolve().parents[2]
problems, count = [], 0


def check(good, what):
    global count
    count += 1
    if not good:
        problems.append(what)


def source(name):
    return (ROOT / "Source" / name).read_text()


def numbers(text):
    text = text.replace("−", "-").replace("±", "").replace("\\,", "")
    return [float(x) for x in re.findall(r"(?<![\w.])[+-]?\d+(?:\.\d+)?", text)]


def table(page, before, skip=1):
    """Rows (lists of cells) of the first table after a text, without its heading and the first `skip` columns."""
    at = page.find(before)
    if at < 0:
        raise SystemExit(f"the wiki has no passage '{before}' any more; change check_wiki.py")
    lines = page[at + len(before):].splitlines()
    start = next(i for i, line in enumerate(lines) if line.startswith("|"))
    rows = []
    for line in lines[start:]:
        if not line.startswith("|"):
            break
        rows.append([cell.strip() for cell in line.strip().strip("|").split("|")][skip:])
    return rows[2:]


def flat(rows):
    return [n for row in rows for cell in row for n in numbers(cell)]


def same(found, wanted, tolerance, what):
    check(len(found) == len(wanted), f"{what}: {len(found)} figures instead of {len(wanted)}")
    for i, (a, b) in enumerate(zip(found, wanted)):
        check(abs(a - b) <= tolerance, f"{what}, figure {i + 1}: says {a:g}, is {b:.5g}")


def slug(heading):
    heading = re.sub(r"\[([^\]]*)\]\([^)]*\)", r"\1", heading.strip().lower())
    return re.sub(r"[^\w\- ]", "", heading).replace(" ", "-")


def check_units(wiki):
    header = source("dsp/UnitVariations.h")
    page = wiki["Units-and-Tolerance"]
    body = header[header.index("levels{{"):]
    levels = [[int(x) for x in row.split(",")] for row in re.findall(r"\{\s*(-?\d+(?:\s*,\s*-?\d+){6})\s*\}", body)]
    check(len(levels) == 25, f"units in the code: {len(levels)}")
    rows = table(page, "## The table", 0)
    same(flat(rows), [x for u, row in enumerate(levels) for x in (u + 1, *row)], 0, "table of the units")
    ranges = [100 * float(x) for x in re.search(r"range\{([^}]*)\}", header)[1].split(",")]
    same([numbers(row[2])[0] for row in table(page, "Each unit scales seven constants", 0)], ranges, 1e-9, "ranges of the units")


def check_parameters(wiki):
    header = source("Parameters.h")
    value = lambda name: float(re.search(rf"float {name} = ([-\d.]+)f", header)[1])
    choices = lambda name: re.findall(r'"([^"]+)"', re.search(rf"{name}Choices\(\) \{{ return (.*?);", header)[1])
    rows = {row[0].strip("*"): row[1:3] for before in ("## Controls", "## Settings and display")
            for row in table(wiki["Parameters"], before, 0)}
    names = re.findall(r'add(?:Float|Choice)\(\w+, "([^"]+)"', header) + re.findall(r'ParameterID\{mono, \w+\}, "([^"]+)"', header)
    check(sorted(names) == sorted(rows), f"parameters: {sorted(rows)} in the wiki, {sorted(names)} in the code")
    same(numbers(" ".join(rows["Peak Reduction"])), [0, value("peakReductionMax"), value("peakReductionDefault")], 0, "Peak Reduction")
    same(numbers(" ".join(rows["Gain"])), [value("gainMinDb"), value("gainMaxDb"), value("gainDefaultDb")], 0, "Gain")
    same(numbers(" ".join(rows["Tolerance"])), [0, 100, value("toleranceDefault")], 0, "Tolerance")
    for name, default in {"mode": "Compress", "stereo": "Linked", "meter": "GainReduction", "oversampling": "x4"}.items():
        title = name.capitalize()
        check(rows[title][0].split(", ") == choices(name), f"{title}: {rows[title][0]}")
        start = re.search(rf"{name}Choices\(\), static_cast<int>\(\w+::(\w+)\)", header)[1]
        check(start == default and rows[title][1].replace(" ", "") == default.replace("x4", "4x"), f"{title}: default {rows[title][1]}")


def check_constants(wiki):
    fitted = source("dsp/FittedConstants.h")
    value = lambda name: float(re.search(rf"\b{name} = (?:splat<T>\()?([-\d.e+]+)", fitted)[1])
    control, cell = wiki["Control-Path-and-Light-Panel"], wiki["Optical-Cell-and-Timing"]
    dial = [float(x) for x in re.search(r"peakReductionGain\{([^}]*)\}", fitted)[1].split(",")]
    same(flat(table(control, "## Peak Reduction")), dial, 1e-9, "Peak Reduction's factors")
    everything = "\n".join(wiki.values()).replace("{,}", "").replace(",", "")
    for name, scale in {"limitOhms": 1, "scale": 1, "driverLimit": 1, "asymmetry": 1, "highpassHz": 1, "shelfHz": 1, "shelfGain": 1, "lowpassHz": 1,
                        "cathodeLift": 1, "nonOhmic": 1, "decaySeconds": 1000, "sensitisation": 1, "sensitisationSeconds": 1}.items():
        text = f"{value(name) * scale:.6g}"
        check(re.search(rf"(?<![\d.]){re.escape(text)}(?!\d)", everything), f"{name} = {text} isn't in the wiki")
    check("14.1756" in cell, "the cell's time constant isn't on its own page")


def check_processor(wiki):
    header = source("PluginProcessor.h")
    value = lambda name: float(re.search(rf"double {name} = ([\d.]+)", header)[1])
    ramps = {name: numbers(text) for name, text in re.findall(r"^\| ([^|]+) \| ([^|]+) \|$", wiki["Signal-Flow"], re.M)}
    usual, units = 1000 * value("rampSeconds"), 1000 * value("unitRampSeconds")
    for name, wanted in {"Peak Reduction, Gain, Compress/Limit, Linked/Dual-Mono, Mono, bypass": [usual], "Tolerance": [units],
                         "New units (Redraw)": [units, units]}.items():
        check(ramps.get(name) == wanted, f"ramp of {name}: {ramps.get(name)}, is {wanted}")
    limit = f"{value('maxProcessingRate') / 1000:g} kHz"
    check(limit in wiki["Oversampling-and-Latency"], f"the highest processing rate, {limit}, isn't on the oversampling page")


def check_reports(wiki):
    page = wiki["Accuracy-and-Limits"]
    identity = json.loads((ROOT / "docs/validation/identity-0.1.0-0.3.0.json").read_text())
    check(identity["non_identical_samples"] == 0, "the two versions aren't identical")
    for name, text in {"wiki": page, "docs/VALIDATION.md": (ROOT / "docs/VALIDATION.md").read_text()}.items():
        found = re.findall(r"(\d+) combinations", text)
        check(found == [str(identity["combinations"])], f"{name}: combinations compared {found}, the report says {identity['combinations']}")
    scores = json.loads((ROOT / "docs/validation/frozen-0.1.0.json").read_text())["scores"]
    first = scores["1 frozen, first unit | finished 4x | above 15 Hz"]
    full = scores["1 frozen, first unit | finished 4x | full band"]
    same(flat(table(page, "## Results")),
         [first["all"]["rms"], first["all"]["median"], first["onsets"]["rms"], first["recovery"]["rms"],
          first["reduction over 15 dB"]["rms"], full["all"]["rms"]], 0.0051, "results")
    same(flat(table(page, "By Peak Reduction, RMS:")),
         [first[f"dial {d}"]["rms"] for d in range(30, 101, 10)], 0.0051, "results by Peak Reduction")
    second = [scores[k]["all"]["rms"] for k in ("3 frozen, second unit | finished 4x | above 15 Hz", "3b one level matched, second unit | fitting tool | above 15 Hz",
                                                "4a dial matched, second unit | fitting tool | above 15 Hz", "4b calibrated to the second unit | fitting tool | above 15 Hz")]
    same(flat(table(page, "### The second unit")), second, 0.0051, "results of the second unit")


def check_versions(wiki):
    version = re.search(r"project\(EburklangLeveler VERSION ([\d.]+)", (ROOT / "CMakeLists.txt").read_text())[1]
    stated = re.search(r"It describes version ([\d.]+\d)", wiki["Home"])
    check(stated and stated[1] == version, f"Home describes version {stated and stated[1]}, the code is {version}")


def check_links(wiki):
    anchors = {}
    for name, page in wiki.items():
        text = re.sub(r"```.*?```", "", page, flags=re.S)
        anchors[name] = {slug(h) for h in re.findall(r"^#+ +(.*)$", text, re.M)}
    for name, page in wiki.items():
        for target in re.findall(r"\]\(([^)\s]+)\)", page):
            if re.match(r"\w+:", target):
                inside = re.match(r"https://github\.com/Sengarion/EburklangLeveler/blob/main/([^#]+)", target)
                check(not inside or (ROOT / inside[1]).exists(), f"{name}: no file {target}")
                continue
            to, _, anchor = target.partition("#")
            to = to or name
            check(to in wiki, f"{name}: no page {to}")
            check(not anchor or anchor in anchors.get(to, ()), f"{name}: no heading {target}")


def check_figures(wiki):
    with tempfile.TemporaryDirectory() as folder:
        program = pathlib.Path(folder) / "figures"
        subprocess.run([os.environ.get("CXX", "clang++"), "-std=c++20", "-O3", "-DNDEBUG", f"-I{ROOT / 'Source'}",
                        pathlib.Path(__file__).with_name("wiki_figures.cpp"), "-pthread", "-o", program], check=True)
        figures = json.loads(subprocess.run([program], capture_output=True, text=True, check=True).stdout)
    rounding = 0.06  # the tables have one decimal
    same(flat(table(wiki["Levels-and-Calibration"], "Settled gain reduction of a 1 kHz sine")), figures["levels"], rounding, "levels")
    same(flat(table(wiki["Attenuator-and-Limit"], "What the switch does to a settled")), figures["modes"], rounding, "Compress and Limit")
    same(flat(table(wiki["Control-Path-and-Light-Panel"], "## How the reduction depends on frequency", 0)), figures["frequency"], rounding, "frequency")
    same(flat(table(wiki["Stereo-Modes"], "Settled gain reduction of a 1 kHz sine")), figures["stereo"], rounding, "stereo")
    same(flat(table(wiki["Optical-Cell-and-Timing"], "Gain reduction after a 1 kHz sine starts")), figures["attack"], 0.16, "attack")
    amplifier = [n for row in table(wiki["Output-Stage"], "for a sine (**calculated**; the amplifier alone)") for cell in row for n in numbers(cell)[:1]]
    same(amplifier, figures["amplifier"], 0.11, "harmonics of the amplifier")
    rows = table(wiki["Output-Stage"], "Settled sine at −18 dBFS with the complete model", 2)
    same(flat(rows), figures["harmonics"], 1.0, "harmonics of the whole model")
    compress, limit = figures["ratio"][:4], figures["ratio"][4:]
    rows = table(wiki["Attenuator-and-Limit"], "No ratio is written into the model")
    same(numbers(rows[0][0])[:2], [min(compress), max(compress)], 0.06, "steepest ratio in Compress")
    same(numbers(rows[1][0])[:2], [min(limit), max(limit)], 0.5, "steepest ratio in Limit")
    same([n for row in table(wiki["Units-and-Tolerance"], "## Loud signals") for n in numbers(row[0])], figures["drive"], 0.0051, "units under heavy drive")
    same([numbers(row[0])[0] for row in table(wiki["Oversampling-and-Latency"], "")], figures["latency"], 0, "latency")


def main():
    wiki = {p.stem: p.read_text() for p in pathlib.Path(sys.argv[1]).glob("*.md")}
    for part in (check_units, check_parameters, check_constants, check_processor, check_reports, check_versions, check_links):
        part(wiki)
    if "--quick" not in sys.argv:
        check_figures(wiki)
    print("\n".join(problems) or "everything agrees", f"({count} comparisons)")
    sys.exit(1 if problems else 0)


main()
