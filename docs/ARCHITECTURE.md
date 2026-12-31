# Architecture

C++20, no framework. There is no plugin yet.

```
Source/dsp/            header-only model, no JUCE
  Attenuator.h         R6, R7, photocell, both dials: the network, solved exactly
  OpticalCell.h        photocell models A to E (docs/OPTICAL_MODEL.md)
  ControlPath.h        the closed light loop: attenuator -> filters -> driver limit -> panel light -> photocell
  Triode.h, OutputAmplifier.h   the 12AX7 pair with feedback, solved into a table
  Oversampler.h        1x, 2x, 4x, 8x, linear phase; one channel or two at once
  Lanes.h              eight numbers as one for the fitting tool, two for stereo
  FittedConstants.h    GENERATED from tools/fit/params
  ReferenceLeveler.h   everything together, one sample in, one out; StereoReferenceLeveler: two channels, two light loops
Tests/dsp/             Catch2 tests
tools/dataset/         inspect, unpack, convert, mask, survey, harmonics; signaltrain_*.py for the second dataset
tools/fit/             leveler-fit, parameter files, export_constants.py
tools/measurement/     leveler-render (WAV in, WAV out), leveler-synthetic, leveler-speed, sweeps.py
tools/validation/      score.py: the same scoring for every model; second_unit*.py: frozen models on the second dataset;
                       final_check.py: the final score of docs/DEEP_REDUCTION.md
tools/analysis/        settled curves and loading, figures
data/                  recordings, converted arrays, results: never in version control
```

## Rules the code keeps

- The loop is closed with one sample of delay at the processing rate.
- Every photocell step moves a state part of the way to its target, so states can't overshoot or go negative at any rate.
- Peak Reduction only sets the sidechain's gain. Gain only sets the level after the attenuator.
- No `-ffast-math`: the check for samples that aren't numbers needs normal floating point.
- Silence in gives exact silence out.

## Oversampling (model predictions, 48 kHz, Peak Reduction 10, -6 dBFS)

| Factor | Aliases of a sine at 5 / 11 / 15 kHz, dB | Gain reduction off at 10 / 15 / 18 kHz, dB | Latency, samples |
|---|---|---|---|
| 1x | -65 / -55 / -51 | 0.26 / 0.49 / 0.52 | 0 |
| 2x | -97 / -74 / -61 | 0.07 / 0.17 / 0.24 | 96 |
| 4x | -110 / -105 / -94 | 0.01 / 0.03 / 0.05 | 108 |
| 8x | -111 / -162 / -122 | 0 (the reference) | 114 |

The aliases are at the hardest setting; the second column is at Peak Reduction 7. (An earlier version of this table counted the gain's slow
settling as aliasing.) Recommendation: 4x as the default, 2x where the processor is short.

## Processor load (`leveler-speed`, this Mac, 48 kHz, share of one core)

| | 2026-12-30 | Now |
|---|---|---|
| One channel, 4x | 4.1 % | 1.1 % |
| Stereo, 4x | 8.2 % (two channels) | **1.2 %** (one pass) |
| Stereo, 2x | - | 0.65 % |

Where it came from, with the output unchanged to -160 dBFS for the same model:

- the oversampler skips the filter taps that are zero and works on whole registers: 617 to 32 ns per sample;
- the light loop adds up in advance what the next sample owes to the past, and needs fewer divisions: 81 to 54 ns;
- both channels share one pass, two numbers to a register, for a tenth more than one channel. Each keeps its own light loop.

What is left is the loop itself: every sample has to wait for the one before.

## Reused from the sister projects

Read-only study of LustreOpto and Lustre TX; neither was changed.

| Part | Verdict |
|---|---|
| Two-stage opto release (LustreOpto `ControlPath.h`, 36898f5) | Ported as model B, without its fast peak branch |
| `inspect_pickle.py`, `.clang-format`, licence text, dataset credit | Copied |
| Log and exp polynomials (Lustre TX `FastMath.h`) | Adapted in `Lanes.h` |
| Half-band oversampler, level match, meter ballistics, stereo matrix, block delay, analysis rings, processor structure | Good candidates for the plugin stage |
| Tube stage | Method fits; its constants and bypassed cathode don't, so the amplifier here was written new |
| Push-pull stage, gain computer, timing modes | Not used: they belong to a different unit |
