# Architecture

One mono channel, C++20, no framework. There is no plugin yet.

```
Source/dsp/            header-only model, no JUCE
  Attenuator.h         R6, R7, photocell, both dials: the network, solved exactly
  OpticalCell.h        photocell models A, B, C and D (docs/OPTICAL_MODEL.md)
  ControlPath.h        the closed light loop: attenuator -> filters -> driver limit -> panel light -> photocell
  Triode.h, OutputAmplifier.h   the 12AX7 pair with feedback, solved into a table
  Oversampler.h        1x, 2x, 4x, 8x, linear phase
  Lanes.h              eight models side by side, for the fitting tool
  FittedConstants.h    GENERATED from tools/fit/params
  ReferenceLeveler.h   everything together, one sample in, one out
Tests/dsp/             Catch2 tests
tools/dataset/         inspect, unpack, convert, mask, survey; signaltrain_*.py for the second dataset
tools/fit/             leveler-fit, parameter files, export_constants.py
tools/measurement/     leveler-render (WAV in, WAV out), leveler-synthetic, sweeps.py
tools/validation/      score.py: the same scoring for every model; second_unit*.py: frozen models on the second dataset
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

| Factor | Unwanted tones, 11 kHz sine | Latency, samples |
|---|---|---|
| 1x | -43 dB | 0 |
| 2x | -57 dB | 96 |
| 4x | -67 dB | 108 |
| 8x | -82 dB | 114 |

This is the hardest setting, not a typical one. The light loop itself behaves the same at every rate (within 0.03 dB from 44.1 to
192 kHz), so oversampling only matters for aliasing. Recommendation: 4x as the default, decided again when
the plugin exists.

Processor load on this Mac, one channel at 48 kHz, unoptimised: 0.4 % of real time at 1x, 2.1 % at 2x, 3.7 % at 4x, 6.6 % at 8x. Most
of it is the plain oversampling filter.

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
