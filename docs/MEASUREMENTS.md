# Measurements

All from the recordings in docs/DATASET_SOURCE.md, 2026-12-30 and 31. Gain reduction is estimated from input/output pairs.
Peak Reduction counts from 0 to 10 here, as in the recordings; the plugin's dial shows ten times as much.

## What the hardware does (measured)

**Settled gain reduction**, input about -21 dBFS RMS, dB:

| Peak Reduction | 0 | 1 | 2 | 3 | 4 | 5 | 6 | 7 | 8 | 9 | 10 |
|---|---|---|---|---|---|---|---|---|---|---|---|
| Compress | 0 | 0 | 0 | 0.9 | 3.4 | 6.0 | 8.7 | 12.0 | 14.7 | 18.3 | 20.1 |
| Limit | 0 | 0 | 0 | 1.0 | 3.4 | 6.4 | 8.9 | 12.5 | 15.4 | 19.3 | 21.6 |

Few passages hold still for long enough, so these are 6 frames each at one level. Full input/output curves can't be read from this
material; the curves in the figures are predictions.

![Compress](figures/settled_compress.svg)

**Recovery** after the programme drops by about 12 dB (it keeps playing quietly, so this isn't a free decay):

- Half the gain reduction is gone after 72 ms (median of 28 cases). The manuals say 60 ms, and 40 to 80 ms.
- The rest takes seconds and slows down all the time. Compress, Peak Reduction 4: 3.4 dB before, 1.7 after 0.1 s, 0.9 after 0.45 s,
  0.5 after 1.2 s, 0.3 after 2.4 s.
- Leftovers after 3, 5 and 10 s: **unavailable**; the programme returns earlier.

![Peak Reduction 4](figures/recovery_pr4.svg)

**Attack:** no clean isolated onset exists in the material, so no attack time is stated. The models are scored on the first 30 ms instead.

**Frequency response** at Peak Reduction 0, mean of both modes, with a constant delay of 0.29 samples taken out (`tools/dataset/response.py`;
coherence 0.999 or better from 40 Hz to 20 kHz):

| | 20 Hz | 30 | 60 | 100 | 1 kHz | 5 | 10 | 14 | 18 | 20 |
|---|---|---|---|---|---|---|---|---|---|---|
| Level, dB | -0.20 | -0.12 | -0.06 | -0.05 | 0 | +0.06 | +0.27 | +0.54 | +0.98 | +1.24 |
| Phase, degrees | +12.5 | +6.8 | +3.8 | +2.5 | +0.3 | +0.4 | +0.5 | +0.5 | -0.3 | -0.9 |

In the audible band that is one coupling stage at 4 Hz (more exactly: see "The low end is a resonance" below) and a treble rise like that of a transformer resonating above the audio band. The second unit has two such
stages at 3.9 Hz and rises 0.33 dB at 10 kHz and 0.70 at 20.

**With gain reduction the treble runs ahead.** Divided by the reduction, the extra phase is one constant time: 2.6 to 3.0 microseconds
at Peak Reduction 5 and 7 from 3 to 17 kHz, 2.3 to 2.7 at 8 and 9, 1.9 to 2.4 at 10. The second unit shows it too, about 4. This is what the attenuator's
source resistance (28.8k, schematic) and 100 pF at the next grid would do, a usual value for that valve: a small low-pass that the photocell shunts away.

**Below 10 Hz the unit adds something of its own.** Each sudden change of gain reduction sets off a slow swing of the output, about 2 beats per
second, gone after a second or two. RMS over a drum passage, Compress, dBFS:

| Peak Reduction | 0 | 2 | 4 | 6 | 8 | 10 |
|---|---|---|---|---|---|---|
| Input below 10 Hz, times the gain | -63 | -64 | -71 | -76 | -81 | -84 |
| Output below 10 Hz | -58 | -63 | -67 | -67 | -63 | -59 |
| The whole output | -20 | -21 | -27 | -33 | -38 | -42 |

Nobody hears it, but in heavily reduced bass it is as large as the bass itself and moves the level of single 10 ms frames by several dB. The recorded
*input* shows a weaker copy, so part of it may come from the recording set-up. The model doesn't have it. Since 2026-12-31 recording
and model are compared above 15 Hz only.

**The low end is a resonance.** Between 3 and 60 Hz, both modes, coherence 0.93 or better from 5 Hz up. At Peak Reduction 0 and 1 the unit is *louder* below 10 Hz than at 100: +3.7 dB
at 5 Hz, +2.0 at 6, +1.4 at 8, and falling below 5. A second-order high-pass at 4.7 Hz with Q 1.2 describes it better than one or two coupling
stages do; an inductance (a transformer) with a coupling capacitor would behave like that, but that is a guess. It explains most of the output below 10 Hz at positions 0 and
2: what is left over drops from -5 and -6 dB to -10 and -12 dB. From position 4 up the low end looks different (about 2.8 Hz, Q 0.6), and the slow swing stays unexplained. Level scores
don't change with it and nobody hears it, so the model keeps its simple 4 Hz stage.

**Harmonics** on the rising sweep, Compress, relative to the tone:

| | 100 Hz | 1 kHz | 2 kHz |
|---|---|---|---|
| Peak Reduction 0, second / third | -68 / -69 | -70 / -83 | -68 / -83 |
| Peak Reduction 10, second / third | -48 / -31 | -63 / -43 | -64 / -48 |
| Model D at 10, second / third | - / -39 | - / -46 | - / -50 |
| **Model E** at 10, second / third | -47 / -31 | -61 / -42 | -65 / -47 |

The interface's own second harmonic is -74 to -87 dB, so the figures at Peak Reduction 0 are partly its own.

**Third harmonic (last line: second) over both sweeps, 150 Hz to 2 kHz, both modes,** RMS difference from the recording in dB:

| Peak Reduction | 2 | 3 | 4 | 5 | 6 | 7 | 8 | 9 | 10 | all |
|---|---|---|---|---|---|---|---|---|---|---|
| Model D | 13.4 | 13.3 | 14.9 | 13.6 | 7.8 | 4.8 | 5.7 | 5.2 | 4.3 | 10.1 |
| **Model E** | 1.3 | 1.7 | 2.1 | 1.9 | 0.8 | 1.3 | 0.8 | 0.8 | 0.8 | **1.4** |
| Model E, second harmonic (with amplifier) | 4.2 | 5.9 | 4.0 | 4.4 | 7.1 | 7.3 | 4.0 | 2.6 | 3.7 | **5.0** |

With positions 3, 6 and 9 left out of an earlier fit (before the middle trap) the third harmonic came to 1.9, 3.2 and 1.3 dB: nearly the same.

![Third harmonic at 3](figures/third_harmonic_pr3.svg)
![Third harmonic at 10](figures/third_harmonic_pr10.svg)

## Model comparison

Level error in dB over 10 ms frames. Same circuit, light law, freedoms and frames for each.

The training figures for E are for the model as it is now; its test column is the version scored on 2026-12-31, before the last changes
(docs/DEEP_REDUCTION.md). **The released model has 0.331 there, 0.259 above 15 Hz** (docs/VALIDATION.md, with bias, onsets, recovery and the second unit). They come from the fitting tool, without oversampling or amplifier; the finished model at 4x gives 0.239 overall, 0.143 on
settled levels and 0.644 on onsets. **Rows marked "above 15 Hz" leave out the slow swing described above, for every model alike**; A to D were fitted
with it, E without. The other rows compare everything, as they did when the test recordings were scored. E is also fitted on a part of the second dataset, A to D aren't.

| Score | A | B | C | D | **E** |
|---|---|---|---|---|---|
| Training, all positions, RMS, above 15 Hz | 0.543 | 0.511 | 0.445 | 0.376 | **0.238** |
| Held-out positions 3, 6, 9: dial gain interpolated | 0.891 | 0.859 | 0.825 | 0.784 | **0.714** |
| Held-out positions 3, 6, 9: only the dial gain refitted | 0.636 | 0.591 | 0.538 | 0.466 | **0.337** |
| The same, above 15 Hz | - | - | - | - | **0.273** |
| **Test recordings, RMS** | 0.825 | 0.581 | 0.598 | 0.419 | **0.368** |
| Test, median | 0.358 | 0.201 | 0.196 | 0.148 | **0.116** |
| Test, 95th percentile | 1.845 | 1.132 | 1.212 | **0.735** | 0.760 |
| Test, largest | **6.75** | 7.84 | 10.90 | 10.54 | 6.86 |
| Test, mean (bias) | +0.005 | -0.172 | -0.006 | -0.075 | -0.082 |
| Test, first 30 ms after onsets, RMS | 0.987 | 1.281 | 1.114 | 1.052 | **0.791** |
| Training, first 30 ms after onsets, RMS, above 15 Hz | 1.142 | 1.346 | 1.449 | 1.305 | **0.639** |
| Training, settled levels, RMS, above 15 Hz | 0.265 | 0.321 | 0.187 | 0.175 | **0.158** |
| Training, gain reduction left after 1 s, RMS error, above 15 Hz | 0.47 | 0.56 | 0.30 | 0.19 | **0.12** |
| Training, gain reduction left after 2 s, RMS error, above 15 Hz | 0.44 | 0.62 | 0.43 | 0.20 | **0.13** |
| Training, waveform difference, median, above 15 Hz | -22.6 | -22.1 | -23.0 | -23.7 | **-29.0** (finished model) |

- **Order of events:** A, B and C were frozen and scored on the test recordings once. B and C came out level. The slow tail missing from
  C was seen in the *training* recordings; D was built for it, chosen on the held-out positions, frozen, and then scored on the test
  recordings once. That is a second look at the same set. An independent dataset then confirmed the order: model D was the best of the four
  there too, 0.44 dB (docs/SECOND_UNIT_CHECK.md). E came from that dataset's shortfall in deep reduction and was scored here once: a third look.
- **Interpolated dial positions** are off by up to 0.95 dB for every model: hand-set dial positions don't lie exactly between their
  neighbours. That is the unit's dial, not the photocell.

On the test recordings, RMS dB per position:

| | 0 | 1 | 2 | 3 | 4 | 5 | 6 | 7 | 8 | 9 | 10 | Compress | Limit |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| D | 0.08 | 0.08 | 0.09 | 0.18 | 0.26 | 0.28 | 0.32 | 0.41 | 0.50 | 0.67 | 0.89 | 0.38 | 0.46 |
| **E** | 0.08 | 0.08 | 0.08 | 0.17 | 0.23 | 0.27 | 0.30 | 0.36 | 0.44 | 0.58 | 0.77 | 0.35 | 0.39 |

By material (training, E as it is now): programme 0.17, sweeps 0.27, bass 0.34. At Peak Reduction 0 and 1: 0.02.

**Waveform difference** (E with amplifier and response at 4x, programme part, Compress), dB below the recording: 54 at Peak Reduction 0, 42 at 2, 34 at 4,
30 at 6, 27 at 8, 26 at 10. Before the unit's own response was added it was 35 at Peak Reduction 0.

![Test error](figures/test_error.svg)

Eburklang Opto's 0.82 dB belongs to another unit, another dataset half and another score. It isn't comparable.

## Model predictions (not measurements)

From `leveler-synthetic`, 1 kHz.

- **Local ratio** (recalculated for 0.3.0, settled, -45 to -3 dBFS in 1 dB steps, Peak Reduction 3 to 10), Compress: rises to about 4.5 to 1. Limit: to between 5 and 16 to 1, more at higher Peak Reduction. Both fall again at very high drive, where the driver limit
  takes over.
- **Bursts** at Peak Reduction 7, -15 dBFS: 2.2 dB of reduction after 1 ms, 7.0 after 3 ms, 10.0 after 10 ms, 13.4 after 100 ms. Half
  recovery 15 ms after 3 and 10 ms bursts, 40 to 65 ms after 0.1 s or more (in steps of 5 ms). Left 1 / 3 / 5 / 10 s after a long burst: 0.9 / 0.27 / 0.14 / 0.05 dB.
- **Bass:** a steady 20 Hz tone gets 7.0 dB where 200 Hz gets 10.6 (Peak Reduction 6, -18 dBFS); 10 kHz gets 7.6.
- **Intermodulation** at Peak Reduction 10, -15 dBFS: 60 Hz and 7 kHz -23 dB; 14 and 15 kHz, third order -38 dB.

![Curves](figures/predicted_curves_compress.svg)

## Repeat it

```bash
build/leveler-fit data/converted e eval --params tools/fit/params/e.txt --render e.npy --above 15 --fine
```
```bash
<python with NumPy> -I tools/validation/score.py data/converted/train out.json E=e.npy --above 15
```
```bash
build/leveler-synthetic out.json
```
