# Architecture

C++20. The model uses no framework; the plugin around it uses JUCE 9.0.5 and clap-juce-extensions.

```
Source/dsp/            header-only model, no JUCE
  Attenuator.h         R6, R7, photocell, both dials: the network, solved exactly
  OpticalCell.h        photocell models A to E (docs/OPTICAL_MODEL.md)
  ControlPath.h        the closed light loop: attenuator -> filters -> driver limit -> panel light -> photocell
  Triode.h, OutputAmplifier.h   the 12AX7 pair with feedback, solved into a table
  Oversampler.h        1x, 2x, 4x, 8x, linear phase; one channel or two at once
  OutputResponse.h     the recorded unit's frequency response
  PanelTable.h         tables for slow functions in the light loop
  UnitVariations.h     the 25 units
  Lanes.h              eight numbers as one for the fitting tool, two for stereo
  FittedConstants.h    GENERATED from tools/fit/params
  ReferenceLeveler.h   everything together, one sample in, one out; StereoReferenceLeveler: two channels, two light loops
  Analysis.h           what the analysis drawer shows: the clean twin, and the rings that carry it to the interface
  BlockDelay.h, SlidingDelay.h, VUMeterBallistics.h   the dry path's delay, the delay that slides after a change of oversampling, the meter's movement
Source/                the plugin: Parameters.h, PluginProcessor, PluginEditor, AnalysisDrawer, Pictures, PluginLayout.h (where things are), UnitPool.h (deals the units)
Resources/ui/          the front's pictures, rendered by tools/ui/render_ui.py and built into the plugin
cmake/                 Plugin.cmake (only with -DEBURKLANGLEVELER_BUILD_PLUGIN=ON), EburklangClapState.cmake
Tests/dsp/             Catch2 tests of the model, without JUCE; AliasingTests.cpp holds the limits for aliasing and intermodulation
Tests/plugin/          Catch2 tests of the plugin as a host sees it; TransitionTests.cpp for changes of oversampling
Tests/clap/            a minimal CLAP host without JUCE that loads the finished file: automation through the wrapper
tools/dataset/         inspect, unpack, convert, mask, survey, harmonics; signaltrain_*.py for the second dataset
tools/fit/             leveler-fit, parameter files, export_constants.py
tools/measurement/     leveler-render (WAV in, WAV out), leveler-synthetic, leveler-speed, sweeps.py
tools/validation/      score.py: the same scoring for every model; second_unit*.py: frozen models on the second dataset;
                       final_check.py: the final score of docs/DEEP_REDUCTION.md; frozen.py: docs/VALIDATION.md;
                       capture_signals.py: test signals of docs/CAPTURE_PROTOCOL.md; compare_versions.py: two versions' output
tools/docs/            check_wiki.py: the wiki's figures against the code
tools/release/         packing, validating, licence notices
tools/ui/              render_ui.py: the front as a Blender scene
tools/hosts/           the plugin inside REAPER, automatically (docs/HOST_TESTS.md)
tools/analysis/        settled curves and loading, figures, what each part of the model does (ablation.py), variants of the amplifier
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
  (docs/CIRCUIT.md): the image stays, and what cancels between the channels isn't heard. Dual-Mono ("Separate" up to 0.2.1; same ID, same place), each has its own reduction.
- **Mono** is a parameter of its own (`mono`, since 0.3.0), not a third choice of `stereo`: VST3 automation is stored as 0 to 1, and a third choice would turn "Dual-Mono" (1) into "Mono". The mean of left and
  right goes in, and the first unit's output, gain and meter go to both sides. So both are equal to the last bit 20 ms after the switch, however differently the two were reduced before. Bypass stays stereo.
  The link is off in Mono and on a mono track: through it the unheard second unit would pull at the first.
- **Units** (`dsp/UnitVariations.h`, `UnitPool.h`; since 0.3.0, after Eburklang Opto). A new instance draws two of 25 units, from those the fewest open instances in the process hold, and saves their numbers as `unitA` and `unitB`
  (1 to 25) in its state. `Tolerance` (`tolerance`, default 100 %) scales how far they are from the fitted model. At 0 the output is bit-identical to the model without units. New units, or a new Tolerance, come in over 50 ms; for other
  units Tolerance goes to 0 first, where all are the same, and back. A state without `tolerance` is from before and opens at 0. The table is part of the saved projects: never change it. Tests of the model run at Tolerance 0
  (`Tests/plugin/FittedProcessor.h`).
- **Controls:** Peak Reduction 0 to 100 (the dial's numbers; the model, its tools and most of these documents count 0 to 10, as the recordings do: 7 there is 70 on the dial), Gain -20 to +40 dB, Compress or Limit, stereo, mono, tolerance, meter,
  oversampling 2x, 4x (default) or 8x. No "off": the loop needs 2x. The processing rate stays within 384 kHz, so high session rates get less.
- **Moving controls** ramp over 20 ms. Limit is a resistance of 0 or R7, so the switch ramps too.
- **The first block** after `prepareToPlay()` or `reset()` has nothing to glide from: it starts at the values, units and bypass of that moment (`resetEverything()`). Hosts, CLAP ones above all, prepare the plugin and load
  the project then. Up to 0.3.1 only units, Tolerance and bypass did this; the other controls glided from their former values, and the photocell remembered it for up to 2 s (docs/VALIDATION.md). A call without samples isn't a block.
  The photocell's state at rest is always worked out with the fitted unit, as in a new instance, so every start sounds the same. Tests: `FirstBlockTests.cpp`, and `Tests/clap/AutomationTests.cpp` for changes inside that block.
- **Oversampling** has four engines, one per factor, all prepared in advance. A change waits while the transport plays or a render runs, because it moves the latency (96, 108 or
  114 samples; 0 at 1x). What happens otherwise:
  - *Sound goes on with the transport stopped* (live monitoring): the new engine runs silently beside the old one for 0.2 s until its filters are full, takes over the old photocell's state, and
    is faded in over 20 ms with both delays aligned, so nothing doubles or drops out. Then the delay slides to the new latency over 0.1 s, by 18 samples at most, and the host is
    told. Bypass and the dry signal move along with it.
  - *No sound is running:* the message thread leaves a note, and the next block starts on the new engine.
  - *The host gives no transport:* the change waits until the host restarts the plugin.
  - *An offline render* runs on one engine from start to end, the one whose delay the host was last told, and no new delay is reported meanwhile: a host may restart the plugin for it in the middle
    of the file, as REAPER did. A state loaded before the first block takes effect and is reported at once.
  - The interface shows what is running and what it waits for (`getOversamplingStatus()`).
- **Automation, CLAP:** the wrapper cuts the host's block at every change, so each one starts at its own sample (`CLAP_PROCESS_EVENTS_RESOLUTION_SAMPLES 1`). See below.
- **Automation, VST3:** JUCE's wrapper applies the last point of a block at the block's start: up to one block early. Measured in REAPER (docs/HOST_TESTS.md).
- **One lock,** and only `prepareToPlay()` takes it. The audio thread tries it and never waits; it can only fail while the host prepares the plugin and processes at the same time, which
  hosts mustn't do. Setting changes, latency reports and `reset()` use atomics.
- **Bypass** fades to the input, delayed by the reported latency, while the model keeps running.
- **Meter:** a VU meter's movement (99 % after 0.3 s), 0 VU = -18 dBFS. The fuller channel shows.
- **The front** is one Blender scene (4.5, Cycles), so shadows and reflections fall where they would: powder-coated steel, phenolic knobs with turned aluminium, a lit meter, lamps behind the
  buttons. The editor adds what moves or is lettered: needle, pointers, scales, text. A knob has 32 flutes, so eight pictures of one flute's turn are a whole turn, and the light stays where it is. Lit
  buttons are cut from a second picture with every lamp on. Render again after a change of `PluginLayout.h` or the script, about two minutes on a recent Mac:
  `<blender> -b --factory-startup --python tools/ui/render_ui.py -- --out Resources/ui`. Each picture is scaled once per window size.
- **Analysis:** a drawer beneath the front, with the tab, chevron, title line and 180 ms slide of the sister plugins. There it covers the lower part of the front; here the window grows before it slides out
  and shrinks once it is in, so the host is asked for one new size each way. Open and view aren't parameters and aren't saved; a reopened interface shows them as they were left.
  - *Harmonics* come from a clean twin (`dsp::CleanTwin`): the same input through a straight amplifier and the same output filter, its gain the real one averaged over 25 ms (a triangle, lined up in time).
    Added = real output minus twin. So the second and third harmonic shown are those in the output, within 0.3 dB in the tests (200 Hz and 1 kHz, 2x to 8x), and the twin has none. Under 40 Hz the average
    follows the ripple partly: the third harmonic shows 1 dB low at 30 Hz and 4 dB low at 20 Hz. Both channels' mean, as the title line says: in opposite channels the tone and its odd harmonics cancel, the even ones stay.
    Fully bypassed it gets the input and nothing added. It runs only while the view is open. Left, right and the sum of both powers as further views were considered and left out for now.
  - *Gain reduction*: the largest reduction and the input's peak of every 5 ms, always kept. Two traces in stereo, linked as well: the units differ (up to 2.6 dB after silence), and even at Tolerance 0 unlike channels
    part by up to 1 dB at an onset, through the photocell's bend. One trace with the larger value was the alternative; two also say which side it is, and alike channels lie on each other. In Mono it is one,
    once what came before has left the window. The numbers are the larger of the two, as on the meter.
  - Tests: the output is bit-identical with the harmonics shown or not, also through changes of oversampling; nothing is allocated.
- **State:** JUCE's parameter tree as XML. Data that isn't a whole state is refused and changes nothing; the CLAP wrapper is adapted at build time so that it says so to the host.
- **No allocation and no waiting** in processing (tested). Nothing is installed by the build.
- **IDs, codes, parameter IDs and choice orders are final** since version 0.1.0. They never change.

Checks: `ctest`, plus pluginval at strictness 10 and clap-validator on the files in the build folder.

## Oversampling (model predictions, 48 kHz, Peak Reduction 10, which is 100 on the dial, -6 dBFS)

| Factor | Aliases of a sine at 5 / 11 / 15 kHz, dB | Gain reduction off at 10 / 15 / 18 kHz, dB | Latency, samples |
|---|---|---|---|
| 1x | -65 / -55 / -52 | 0.21 / 0.47 / 0.52 | 0 |
| 2x | -92 / -73 / -66 | 0.05 / 0.15 / 0.22 | 96 |
| 4x | -108 / -101 / -89 | 0.01 / 0.03 / 0.05 | 108 |
| 8x | -108 / -165 / -128 | 0 (the reference) | 114 |

The aliases are at the hardest setting; the second column is at Peak Reduction 7 (70 on the plugin's dial, as the wiki says) and is the light loop's own gain reduction (`getGainReductionDb()`) against 8x.
In the output it is 0.05 / 0.39 / 0.68 dB at 2x and 0.01 / 0.07 / 0.13 dB at 4x, because the treble that comes with gain reduction (`OutputResponse.h`) also depends on the rate a little. (An earlier version of this table counted the gain's slow
settling as aliasing.) Recommendation: 4x as the default, 2x where the processor is short.

`Tests/dsp/AliasingTests.cpp` holds these figures down, 3 dB above what was measured, also for tones that don't fit the analysis window, for five tones at once and for noise. An outside
review measured the same aliases independently, to a tenth of a dB. **Intermodulation is a different thing and is tested apart:** two tones make products in the photocell and the valves that the
hardware makes too. They are the same at 2x, 4x and 8x (-35 and -45 dB at Peak Reduction 10, -57 and -52 dB at 0), so they aren't an error of calculation.

## Processor load

`leveler-speed`, release build, 48 kHz, loud and quiet stretches of low-passed noise at Peak Reduction 50; the fastest of several passes over two seconds, as a share of one core.

| | Developer's Mac (Apple Silicon) | Outside review, Apple M5 Max |
|---|---|---|
| Stereo, 2x | 0.51 % | 0.61 % |
| **Stereo, 4x** | **0.81 to 0.82 %** | **1.07 to 1.10 %** |
| Stereo, 8x | 1.50 to 1.59 % | 2.05 to 2.06 % |

The harmonics view adds to this while it is open. The whole plugin with a steady tone, one core of the developer's Mac (`EburklangLevelerPluginTests "[load]"`): 0.55 to 0.73 % at 2x, 0.84 to
1.12 % at 4x, 1.53 to 2.09 % at 8x. Drawing isn't included.

So "about 1 % at 4x" is what may be said. For a moment after a live change of oversampling two engines run, and the load is the sum of both.

| How it got there | 2026-12-30 | 2026-12-31 |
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

## The 25 units

**Design values, not a fit and not measured.** Two hardware units were recorded. They differ in light sensitivity, slow recovery, R7 and distortion (docs/DEEP_REDUCTION.md), which is why these are the things that vary here;
how much units usually differ can't be told from two. The sizes are chosen so that two units are about as far apart as those of Eburklang Opto.

| Varies | At most | What it does |
|---|---|---|
| The photocell's conductance for the same light | 3 % | The settled reduction |
| Its time constant | 7 % | Attack, and the first part of the release |
| The bound electrons a dark cell takes up first | 7 % | The first milliseconds of an attack |
| How much the traps hold | 8 % | The slow part of the release |
| R7 | 10 % | Limit at heavy settings |
| The output amplifier's drive | 15 % | Second harmonic |
| The photocell's bend | 45 % | Third harmonic |

Each column holds 25 evenly spaced levels once, so the average unit is the fitted model. None changes the gain of a small signal (test: within 0.0005 dB between two units), so channels stay balanced at ordinary levels while nothing is reduced.
Driven into saturation the tubes differ in level too, on purpose: units 12 and 16, no reduction, a 1 kHz sine with a peak of 0.1: 0.003 dB at Gain +20 (output at full scale), 0.025 at +26, 0.30 at +30, 0.61 at +35, 0.88 at +40 (tested).
How long the traps hold was tried and left out: 15 % moves the release by no more than 0.03 dB, because the traps cover all times anyway.

All 300 pairs at 100 %, linked, the same beats and tones on both channels (`EburklangLevelerDSPTests "[units][report]"`); smallest / middle / largest:

| Compress, Peak Reduction | Reduced by | Mean gain difference, dB | Largest at any moment, dB | Side against mid, dB |
|---|---|---|---|---|
| 30 | 3.5 dB | 0.00 / 0.09 / 0.33 | 0.05 / 0.49 / 1.16 | -60 / -40 / -31 |
| 50 | 10.1 dB | 0.00 / 0.12 / 0.39 | 0.05 / 0.31 / 0.82 | -63 / -42 / -32 |
| 70 | 16.3 dB | 0.00 / 0.14 / 0.44 | 0.04 / 0.24 / 0.56 | -62 / -41 / -32 |
| 100 | 23.9 dB | 0.02 / 0.17 / 0.51 | 0.03 / 0.27 / 0.76 | -63 / -41 / -30 |

Limit gives nearly the same. The harmonics of a steady 200 Hz tone at Peak Reduction 60 lie within 1 dB of each other over all units.

The table leaves out the first half second. At the first sound after silence, while the cells fill, two units part further: 0.7 to 0.9 dB for the middle pair and up to 2.6 dB. Most pairs never pass 1 dB there;
the worst stay above it for up to about 0.1 s. With 10 and 15 % instead of 7 and 8 % it was up to 3.5 dB, which is why those ranges are narrower than Opto's.
The units cost no measurable processor time.

`UnitPool` deals them: at random among those the fewest open instances hold. A redraw leaves out both former units and, for the second, the new first one, in one locked step; before, with 12 or more instances, about 1 redraw in 12 gave a former unit back.

## Automation timing (CLAP)

Up to 0.1.2 the resolution was 16. An outside review found that events at samples 385 and 511 of a block acted at sample 0. The wrapper rounds the stretch up to the next event **up** to a multiple of the resolution and applies
every event inside it at its start; so only events at multiples of 16 kept their place, and the others moved to the start of the stretch, up to a whole block.

Gain to its maximum, blocks of 512, 48 kHz: first sample that differs by more than 0.0001. About 52 samples are the filters' own delay.

| Event at sample | 0 | 1 | 15 | 16 | 17 | 256 | 385 | 511 |
|---|---|---|---|---|---|---|---|---|
| Resolution 16 (0.1.2) | 52 | 52 | 52 | 69 | 52 | 309 | 52 | 52 |
| Always cut into 16s | 52 | 52 | 52 | 69 | 69 | 309 | 438 | 549 |
| **Resolution 1** | 52 | 53 | 68 | 69 | 70 | 309 | 438 | 566 |

Processor load of the finished CLAP, stereo, 4x, share of one core (developer's Mac, which was busy with other work; the fastest of six seconds). One changing control / all four:

| A change every | never | 512 | 64 | 16 | 4 | 1 sample |
|---|---|---|---|---|---|---|
| Resolution 16 | 0.96 / 0.96 % | 0.99 / 1.03 | 1.05 / 1.04 | 1.07 / 1.14 | 1.11 / 1.25 | 1.23 / 1.73 |
| Always cut into 16s | 0.95 / 0.94 | 0.95 / 1.03 | 1.00 / 1.03 | 1.00 / 1.08 | 1.09 / 1.19 | 1.19 / 1.57 |
| **Resolution 1** | 0.95 / 0.94 | 0.94 / 1.02 | 0.97 / 1.03 | 0.97 / 1.08 | 1.12 / 1.31 | 1.61 / 2.24 |

Exact places cost nothing until something changes every few samples. `Tests/clap/AutomationTests.cpp` holds it: for Gain, Peak Reduction, Mode, Stereo and Mono, a change anywhere in a block gives bit for bit what a host gets that starts
a new block there, and nothing before it changes. In the very first block a change at sample 0 counts at once, and from sample 1 on it glides (docs/VALIDATION.md lists what is covered). `EburklangLevelerClapTests "[report]"` prints both tables; `EBURKLANGLEVELER_CLAP=<bundle>` points it at another version.

## Reused from the sister projects

Read-only study of Eburklang Opto and Eburklang TX; neither was changed.

| Part | Verdict |
|---|---|
| Two-stage opto release (Eburklang Opto `ControlPath.h`, 36898f5) | Ported as model B, without its fast peak branch |
| `inspect_pickle.py`, `.clang-format`, licence text, dataset credit | Copied |
| Log and exp polynomials (Eburklang TX `FastMath.h`) | Adapted in `Lanes.h` |
| Meter ballistics, block delay, CLAP state adapter, the way oversampling changes | Taken over in the plugin |
| Level match, stereo matrix, analysis rings | Candidates for later |
| Tube stage | Method fits; its constants and bypassed cathode don't, so the amplifier here was written new |
| Push-pull stage, gain computer, timing modes | Not used: they belong to a different unit |
