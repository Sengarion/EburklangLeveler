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
- The loop needs 2x or more: at plain 48 kHz and extreme drive its one sample of delay makes the gain flicker from sample to sample.

## Oversampling (model predictions, 48 kHz, Peak Reduction 10, -6 dBFS)

| Factor | Aliases of a sine at 5 / 11 / 15 kHz, dB | Gain reduction off at 10 / 15 / 18 kHz, dB | Latency, samples |
|---|---|---|---|
| 1x | -64 / -57 / -56 | 0.24 / 0.46 / 0.51 | 0 |
| 2x | -93 / -77 / -65 | 0.07 / 0.16 / 0.24 | 96 |
| 4x | -109 / -106 / -91 | 0.01 / 0.03 / 0.05 | 108 |
| 8x | -110 / -167 / -130 | 0 (the reference) | 114 |

The aliases are at the hardest setting; the second column is at Peak Reduction 7. (An earlier version of this table counted the gain's slow
settling as aliasing.) Recommendation: 4x as the default, 2x where the processor is short.

## Processor load (`leveler-speed`, this Mac, 48 kHz, share of one core)

| | 2026-12-30 | Now |
|---|---|---|
| One channel, 4x | 4.1 % | 0.78 % |
| Stereo, 4x | 8.2 % (two channels) | **0.95 %** (one pass) |
| Stereo, 2x | - | 0.56 % |

Where it came from, with the output unchanged for the same model (less than 0.0001 dB in the gain, from the tables):

- the oversampler skips the filter taps that are zero and works on whole registers: 617 to 32 ns per sample;
- the light loop adds up in advance what the next sample owes to the past, and needs fewer divisions: 81 to 54 ns;
- the driver's limit and the panel's light come from tables (`PanelTable.h`, 120 kB) instead of three roots, two divisions and an exponential, and
  the photocell needs one division instead of two: 54 to 35 ns. The panel's charge,
  added later, costs 2 to 5 ns;
- both channels share one pass, two numbers to a register, for a quarter more than one channel. Each keeps its own light loop.

The tests also pass as an Intel build and with address and undefined-behaviour checks. Speeds on Intel haven't been measured. The plugin has to switch
denormal numbers off, as JUCE's `ScopedNoDenormals` does: after long silence the filters run into them.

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
