# Hypotheses about the open differences, tested

2026-12-31, on the frozen model of release 0.1.0 (docs/VALIDATION.md). Only the first unit's training recordings and the second unit's seconds 0 to 120 were used; no test recordings. **Result: nothing here justifies a
change to the model.** RMS level error in dB, 10 ms frames, above 15 Hz, unless it says otherwise. Labels as in docs/CIRCUIT.md.

**Before testing any of this again:** it takes new evidence (a measurement, another unit, a drawing) or an explanation that isn't on this page. A refuted one isn't repeated with the same recordings.

Not tested, because the recordings can't decide them: the follower valve as more than a fixed gain, the transformers' own distortion, full scale in volts, sudden treble apart from the dark start. What could is in
docs/CAPTURE_PROTOCOL.md.

## 1. R7: 2.7k in the schematic, 0.71k and 0.45k in the fits

| Test | R7 | Error |
|---|---|---|
| Unit 1, everything as it is | 0.71k | 0.238 |
| Unit 1, Limit recordings alone, dial free, started at 0.71k | 0.60k | 0.245 |
| The same, started at 2.7k | 0.60k | 0.245 |
| The same, R7 held at 2.7k | 2.7k | 0.598 |
| Unit 1, **everything fitted again** (33 constants), positions 3, 6, 9 left out | 0.72k | 0.222; left out: 0.268 |
| The same with R7 held at 2.7k | 2.7k | 0.511; left out: 0.593 |
| The same with 2.7k in Limit and a free resistance in Compress | 2.7k and 1.5k | 0.293 |
| Unit 2, Limit recordings alone, dial free | 0.55k | 0.133 |
| The same, R7 held at 2.7k | 2.7k | 0.370 |

One dial position at a time, Limit against the dial gains from Compress: 0.46k (40), 1.17k (50), 0.56k (60), 0.72k (70), 0.74k (80), 0.78k (90), 0.71k (100). Below 70 the reduction is too small for R7 to show;
from 70 up, where it does, the value holds still within 10 %.

| Explanation | Verdict |
|---|---|
| **Another resistor, or something parallel to it, in these units** | **Fits best.** The value is the same at every depth, as a resistor's would be. Two units give different values. Not proven: nobody has measured one |
| The switch leaks in Compress, so that Compress looks too much like Limit | Against it: Limit alone, without any Compress recording, already wants 0.6k. With a leak the fit is still a third worse, and the leak would have to be 1.5k |
| Transformer ratio, or the scale of the whole network | Can't do it (theory). A ratio cancels out. The photocell is only known relative to the network, so all resistors could be scaled together, but R7 relative to R6 is what the recordings show: 1 to 95 instead of 1 to 25. R6 would have to be 258k |
| Impedance of the transformer or the source, in series with R6 | Unlikely: some 190k would be needed, and the recorded input is already the voltage at the terminals |
| Loading by the two 100k dials | Already in the network's equations |
| The photocell isn't a pure resistor | Against it: the second unit shows no such effect and wants an even smaller R7 |
| Impedance of the valve's grid | Far too high to matter at audio frequencies (theory) |
| Another revision with another value | Possible. Both drawings that could be read say 2.7k |

**R7 stays as fitted.** Held at the schematic's value the model is more than twice as far off.

## 2. The output amplifier: 14 dB of feedback, +11.4 dBu

Calculated with `tools/analysis/amplifier_variants.cpp` (*theory*), one change at a time. "Full scale" is the output level that digital full scale must stand for if the variant is to have the second harmonic that was measured
without compression.

| Variant | Feedback | Counting V1A's own cathode feedback too | Gain | H2 at +10 dBu | Full scale |
|---|---|---|---|---|---|
| **As drawn, in the plugin** | 14.2 dB | 18.4 dB | 46.1 dB | -51.3 dB | +11.4 dBu |
| Follower gain 0.98 instead of 0.93 | 14.5 | 18.7 | 46.2 | -52.1 | +12.2 |
| A capacitor across R14 (not drawn) | 19.7 | 23.9 | 47.0 | -50.1 | +10.2 |
| R14 1.5k instead of 2.7k | 16.5 | 20.6 | 46.6 | -55.1 | +15.1 |
| R11 33k instead of 68k | 17.3 | 21.3 | 42.7 | -54.5 | +14.6 |
| R22 68k instead of 33k | 16.4 | 20.5 | 43.6 | -53.6 | +13.7 |

- **The gap may be a matter of counting.** "Approximately 20 dB" is 18.4 dB if the first valve's own cathode resistor counts as feedback. The manual doesn't say.
- A capacitor across the second cathode resistor would give 19.7 dB. The 1966 drawing shows that resistor without one.
- The manual also says that the stage gives 40 dB. None of the variants comes nearer than 42.7 dB.
- **The recordings can't choose.** Every variant matches the measured second harmonic at some level, and the third one stays below what can be measured (-89 to -94 dB). So +11.4 dBu isn't the unit's calibration but the number that goes with
  this amplifier. Transformer loading and the follower's own distortion would shift it as well.
- What would decide: harmonics at an output level known in dBu.

## 3. Onsets, distortion and what each part of the model does

One part at a time made neutral, dial gains matched again, nothing else (`tools/analysis/ablation.py`, numbers in `docs/validation/ablation-0.1.0.json`). Harmonics: weighted error as in the fit, dial 20 up.

| | Level | Onsets (mean) | Recovery | Harmonics |
|---|---|---|---|---|
| **The model as it is** | **0.238** | **0.69 (-0.16)** | **0.32** | **1.7** |
| The panel stores no charge | 1.055 | 2.12 (-1.11) | 1.43 | 12.4 |
| Driver limits abruptly | 0.383 | 1.06 (-0.67) | 0.48 | 1.9 |
| No treble lift in the first sidechain valve | 0.352 | 0.86 (-0.11) | 0.45 | 1.9 |
| No fast store in the photocell | 0.293 | 1.29 (-0.73) | 0.43 | 3.3 |
| No middle trap | 0.292 | 0.97 (-0.50) | 0.44 | 1.8 |
| No sensitisation | 0.265 | 0.75 (-0.27) | 0.36 | 1.8 |
| Panel's current equal both ways | 0.246 | 0.72 (-0.20) | 0.33 | 1.9 |
| No quick part | 0.242 | 0.69 (-0.08) | 0.34 | 2.4 |
| Photocell a pure resistor | 0.237 | 0.69 (-0.12) | 0.33 | 4.4 |

- **The panel's charge is by far the most important part** and stays. This isn't an ablation of a fully refitted model: a refit would make up for some of each loss. Earlier versions without it, fully fitted, were at 0.329 against 0.298 on the
  first choice set (docs/DEEP_REDUCTION.md, change 8).
- **The voltage effect and the quick part** do nothing for levels. They are there for the harmonics.
- **The loop's sample of delay isn't the cause of the onset error:** finished model at 2x, 4x and 8x, onsets 0.65, 0.64 and 0.64.

**When onsets go wrong** (`tools/analysis/onsets.py`, 340 onsets, the first 20 s left out):

| Seconds since the sound was as loud | Under 0.4 | 0.4 to 0.8 | 0.8 to 2 | Over 2 |
|---|---|---|---|---|
| Mean error (negative = too much reduction) | +0.08 | -0.33 | -0.16 | **-0.71** |
| RMS | 0.48 | 0.55 | 0.64 | **0.98** |

- Compress and Limit repeat the errors at the same places (correlation 0.99): the model's, not chance.
- After two seconds of quieter sound the hardware answers more slowly than the model. **Only four places in the programme** show it, at all dial positions, so this is a lead, not a law.
- **Tested: one more trap that empties within 5 to 20 s.** Started at 3 s it ran to its lower limit of 1 s and beside the traps that are there; started at 12 s it ran to "never". Positions left out: 0.271 without, 0.269 and 0.271 with; onsets
  after 2 s -0.71 without, -0.70 and -0.75 with. **Refuted.**
- The slow start after minutes of darkness is a different effect and stays out of the plugin (docs/DEEP_REDUCTION.md, change 17).
- Still open: programme-dependent distortion, and sudden treble. The onsets richest in treble (42) are reduced 0.3 dB too little, but all of them lie in the first 20 s, so the dark start can't be told apart from the treble.

## Repeat it

The R7 tests are ordinary runs of `leveler-fit` with `--rows limit`, `--set limitohms=2700`, `--freeze` and `--hold-out`; the leaking switch is `--free compressohms`.
