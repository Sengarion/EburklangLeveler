# Architecture

C++20. The model uses no framework; the plugin around it uses JUCE 9.0.5 and clap-juce-extensions.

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
  BlockDelay.h, VUMeterBallistics.h   from LustreOpto: the dry path's delay, the meter's movement
Source/                the plugin: Parameters.h, PluginProcessor, PluginEditor (drawn, no pictures)
cmake/                 Plugin.cmake (only with -DLUSTRELEVELER_BUILD_PLUGIN=ON), LustreClapState.cmake
Tests/dsp/             Catch2 tests of the model, without JUCE
Tests/plugin/          Catch2 tests of the plugin as a host sees it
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
- `leveler-fit` runs the loop at the recordings' own rate, or at twice that with `--fine`; the constants come from the latter.
- No `-ffast-math`: the check for samples that aren't numbers needs normal floating point.
- Silence in gives exact silence out.
- The loop needs 2x or more: at plain 48 kHz and extreme drive its one sample of delay makes the gain flicker from sample to sample.

## The plugin

- **Signal path:** exactly `StereoReferenceLeveler`; a test compares the two sample by sample at five block sizes. Mono runs the same code with both halves alike.
- **Stereo is two units with the same settings.** Linked (default), both hear the mean of the two channels, as the original's link does it
  (docs/CIRCUIT.md): the image stays, and what cancels between the channels isn't heard. Separate, each has its own reduction.
- **Controls:** Peak Reduction 0 to 100 (the dial's numbers; the model counts 0 to 10), Gain -20 to +40 dB, Compress or Limit, stereo, meter,
  oversampling 2x, 4x (default) or 8x. No "off": the loop needs 2x. The processing rate stays within 384 kHz, so high session rates get less.
- **Moving controls** ramp over 20 ms. Limit is a resistance of 0 or R7, so the switch ramps too.
- **Oversampling** changes only while no audio is running, as in LustreOpto; the gain reduction carries over and the host is told the new latency from the message
  thread.
- **Bypass** fades to the input, delayed by the reported latency, while the model keeps running.
- **Meter:** a VU meter's movement (99 % after 0.3 s), 0 VU = -18 dBFS. The fuller channel shows.
- **State:** JUCE's parameter tree as XML. Data that isn't a whole state is refused and changes nothing; the CLAP wrapper is adapted at build time so that it says so to the host.
- **No allocation and no waiting** in processing (tested). Nothing is installed by the build.
- **IDs, codes and choice orders are provisional** until the first real session. After that they never change.

Checks: `ctest`, plus pluginval at strictness 10 and clap-validator on the files in the build folder.

## Oversampling (model predictions, 48 kHz, Peak Reduction 10, -6 dBFS)

| Factor | Aliases of a sine at 5 / 11 / 15 kHz, dB | Gain reduction off at 10 / 15 / 18 kHz, dB | Latency, samples |
|---|---|---|---|
| 1x | -65 / -55 / -52 | 0.22 / 0.48 / 0.54 | 0 |
| 2x | -92 / -73 / -66 | 0.06 / 0.15 / 0.22 | 96 |
| 4x | -108 / -101 / -89 | 0.01 / 0.03 / 0.05 | 108 |
| 8x | -108 / -165 / -128 | 0 (the reference) | 114 |

The aliases are at the hardest setting; the second column is at Peak Reduction 7. (An earlier version of this table counted the gain's slow
settling as aliasing.) Recommendation: 4x as the default, 2x where the processor is short.

## Processor load (`leveler-speed`, this Mac, 48 kHz, share of one core)

| | 2026-12-30 | Now |
|---|---|---|
| One channel, 4x | 4.1 % | 0.56 % |
| Stereo, 4x | 8.2 % (two channels) | **0.83 %** (one pass) |
| Stereo, 2x | - | 0.50 % |
| The whole plugin, stereo, 4x | - | 0.8 % |

Where it came from, with the output unchanged for the same model (less than 0.0001 dB in the gain, from the tables):

- the oversampler skips the filter taps that are zero and works on whole registers: 617 to 32 ns per sample;
- the light loop adds up in advance what the next sample owes to the past, and needs fewer divisions: 81 to 54 ns;
- the driver's limit and the panel's light come from tables (`PanelTable.h`, 120 kB) instead of three roots, two divisions and an exponential, and
  the photocell needs one division instead of two: 54 to 35 ns. The panel's charge,
  added later, costs 2 to 5 ns;
- the attenuator is solved with constants worked out beforehand, and the photocell gives its answer first and does its bookkeeping afterwards, while the next sample is already under
  way. The answer follows a tangent instead of the exact curve: at 4x that moves the gain by 0.0003 dB RMS on music. The loop now takes 23 to 31 ns;
- both channels share one pass, two numbers to a register, for half as much again as one channel. Each keeps its own light loop.

The tests also pass as an Intel build and with address and undefined-behaviour checks. Speeds on Intel haven't been measured. The plugin switches
denormal numbers off while it works: after long silence the filters run into them.

What is left is the loop itself: every sample has to wait for the one before.

## Reused from the sister projects

Read-only study of LustreOpto and Lustre TX; neither was changed.

| Part | Verdict |
|---|---|
| Two-stage opto release (LustreOpto `ControlPath.h`, 36898f5) | Ported as model B, without its fast peak branch |
| `inspect_pickle.py`, `.clang-format`, licence text, dataset credit | Copied |
| Log and exp polynomials (Lustre TX `FastMath.h`) | Adapted in `Lanes.h` |
| Meter ballistics, block delay, CLAP state adapter, the way oversampling changes | Taken over in the plugin |
| Level match, stereo matrix, analysis rings | Candidates for later |
| Tube stage | Method fits; its constants and bypassed cathode don't, so the amplifier here was written new |
| Push-pull stage, gain computer, timing modes | Not used: they belong to a different unit |
