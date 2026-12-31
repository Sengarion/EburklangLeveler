# Fixing deep gain reduction (2026-12-31)

## What was wrong (measured on SignalTrain 3c with model D)

The second-dataset check found too little reduction beyond 15 dB. Sorting those frames by the programme's frequency content showed it was
mainly **bass**. Compress, recorded reduction 16 to 19 dB, mean error (positive = too little reduction):

| Frame's energy centred at | 20-60 Hz | 60-100 | 100-160 | 160-300 | 300-600 | 600-1200 | 1200-2500 |
|---|---|---|---|---|---|---|---|
| Mean error, dB | +2.5 | +2.1 | +1.4 | +1.0 | +0.8 | +0.7 | +0.5 |

The output amplifier wasn't the cause: without reduction its gain is flat within 0.07 dB on the loudest passages.

## Cause, as understood at first

*Later the same day:* the panel's law was wrong, not the second unit's bass. With the panel of change 8 below both units want nearly the same bass response.

**The two recorded units differ in how their light responds to bass.** The first unit was already right. Giving the second unit its own
corner frequencies removed most of the error: 1.34 to 0.62 dB beyond 15 dB of reduction, with the photocell unchanged.

A plausible reason, not a proven one: the two published drawings differ in just the capacitors that couple the sidechain to the panel
(docs/CIRCUIT.md). Nobody has said which drawing either unit follows.

The first suspicion was a driver limit in the wrong place, before the bass boost instead of after it. Moving it made both datasets worse. It was
wrong.

## Rules, fixed before any fit

1. Fits use both datasets at once: all training recordings of the first one, and from series 3c only Peak Reduction 40, 50, 60, 70, 80,
   90 and 100, seconds 0 to 120 and 540 to 600.
2. **Choice between candidates:** series 3c, held-out Peak Reduction 55, 65, 75, 85 and 95, music in seconds 240 to 480 and 700 to 790,
   with only the dial gain matched (seconds 0 to 120); and the first dataset's held-out positions 3, 6 and 9. A candidate must improve the
   first without making the second worse by more than 0.01 dB.
3. **Final score, once, for the chosen model only:** series 3c, all positions, music after 790 s; series 2c by its old rules; the first
   dataset's test recordings.
4. The diagnosis above looked at all of series 3c, the final part included, with the old model. The final score is therefore a check
   against overfitting, not an independent test. **SignalTrain no longer counts as independent.**
5. Recording 221 isn't a short repeat, as SECOND_UNIT_CHECK first said, but four minutes of other music at Limit, Peak Reduction 100. It was
   kept aside for the final score, with the dial gain found at the same position in the long recording.
6. Frozen before the final score: model E. The second unit has its own tone (shelf, low-pass, panel corner), light sensitivity, driver limit,
   dial and reference levels; everything else is shared.

## Choosing (level error, RMS dB)

| Candidate | First dataset, 3 / 6 / 9 | 3c, choice set | 3c, beyond 15 dB |
|---|---|---|---|
| Model D as it was (its fit had seen 3 / 6 / 9) | 0.457 | 0.515 | 1.343 |
| Model D refitted, second unit with its own tone | 0.458 | 0.340 | 0.621 |
| **Model E, scored version** | 0.414 | 0.312 | 0.496 |
| Model E with changes 1 to 6 (see below) | 0.384 | 0.257 | 0.483 |
| The same model, compared above 15 Hz | 0.334 | 0.232 | 0.442 |
| With change 7, compared above 15 Hz | 0.329 | 0.221 | 0.422 |
| With change 8, compared above 15 Hz | 0.298 | 0.206 | 0.324 |
| With change 9, compared above 15 Hz | 0.297 | 0.207 | 0.332 |
| With change 10, compared above 15 Hz | 0.296 | 0.206 | 0.330 |
| With change 11, compared above 15 Hz | 0.291 | 0.201 | 0.315 |
| With change 12, compared above 15 Hz | 0.283 | 0.192 | 0.313 |
| With change 13, compared above 15 Hz | 0.278 | 0.190 | 0.308 |
| With change 14, compared above 15 Hz | 0.272 | 0.189 | 0.304 |
| With change 16, compared above 15 Hz | 0.273 | 0.192 | 0.302 |
| **Model E as it is now** (change 17), compared above 15 Hz | **0.273** | **0.189** | **0.308** |
| The same, everything compared | 0.337 | - | - |

## Final score (once, scored version of model E)

| | Model D | **Model E** |
|---|---|---|
| First dataset, test recordings | 0.419 | **0.368** |
| 3c, music after 790 s, all positions | 0.388 | **0.285** |
| 3c, there beyond 15 dB of reduction | 0.897 | **0.452** |
| 3c, there, first 30 ms of onsets | **0.725** | 0.783 |
| 2c, music | 0.810 | **0.579** |
| 2c, beyond 15 dB | 1.966 | **0.961** |
| Recording 221, other music, Limit at 100 | 1.109 | **0.810** |
| Recording 221, beyond 15 dB: mean error | +1.23 | **-0.12** |

## Changed after the final score

Seventeen changes came later. None was prompted by the final score, and the final sets **haven't been scored again**, so the table above belongs to the
version before them. Their effect was judged on the choice sets only (last row of the table before).

1. The sidechain's low-pass keeps its shape near the top of the band, so high frequencies are reduced alike at every sample rate.
2. The distortion terms (docs/OPTICAL_MODEL.md): fitted to the first dataset's sweeps.
3. The high-pass came back. Without it the model fed its own even harmonics back as DC.
4. A fast trap in the photocell: 0.412 to 0.404 dB on the first choice set, 0.304 to 0.271 on the second.
5. The second unit has its own slow traps (how much, how fast) and R7: 0.392 and 0.269. Its own density, decay, sensitisation, fast trap or
   falling light brought nothing, so those stay shared.
6. The units' own frequency response, measured without compression: 0.384 and 0.257.
7. Recording and model are compared above 15 Hz only, and the model is fitted that way: the units add a slow swing below 10 Hz that had pulled at the
   fit (docs/MEASUREMENTS.md). Most of this step is a fairer comparison, not a better model: 0.384 to 0.334 without touching the model, then to 0.329 by
   refitting; 0.257 to 0.232, then to 0.221.
8. A panel that stores charge (docs/OPTICAL_MODEL.md) instead of a dimming filter and the "falling light" factor: 0.329 to 0.298 and 0.221 to 0.206; beyond 15 dB 0.422 to
   0.324. The comparison that includes the slow swing improves as well, 0.385 to 0.355. Tried around it without gain: only part of the charge counting, light that also
   grows with the field, another exponent, a leak faster than a second. The harmonics' weight went from 0.01 to 0.02.
9. The panel's current is larger one way than the other; the driver valve's asymmetry is gone. It leaves the levels as they were and brings the second harmonic from
   11 to 14 dB off to 3 to 4 dB at Peak Reduction 8 to 10.
10. The photocell's voltage effect follows the cube root of its conductance instead of the square root. Levels as before; third harmonic at positions 2 and 3 from 6.4
   and 4.1 dB off to 3.3 and 1.7.
11. One more trap in the photocell, between the fast one and the slow ladder: 0.296 to 0.291, 0.206 to 0.201, beyond 15 dB 0.330 to 0.315. Recovery after 1 and 2 s
    is slightly worse on the training recordings (0.13 to 0.16 and 0.12 to 0.14 dB).
12. The first sidechain valve's cathode capacitor lifts the treble (docs/OPTICAL_MODEL.md): 0.291 to 0.283, 0.201 to 0.192. Its corner is the schematic's.
13. The driver's limit sets in more gradually: the knee's exponent is fitted (2.5) instead of set to 4, and the photocell's term for recombination in pairs went to zero
    and is gone. As many constants as before: 0.283 to 0.278, 0.192 to 0.190, beyond 15 dB 0.313 to 0.308. The largest single error grew, 5.8 to 6.8 dB.
14. The photocell's quick part follows light **times the free electrons already there** instead of light squared. For a steady tone both do the same, but a cell that was
    dark has no free electrons to work on, so the first moment of a sudden sound is left alone, as in the recordings. Errors in the first 30 ms after onsets went from
    0.77 to 0.65 dB on the training recordings, the largest single error from 6.8 to 3.3 dB; first choice set 0.278 to 0.272. The price: the second harmonic, 4.5 to 5.0 dB off.
15. Errors of calculation at 48 kHz, where the fit runs. Under heavy reduction the fast trap lost electrons to a safety limit (gain up to 0.4 dB off at Peak Reduction 10;
    it hardly happened at 4x, where the plugin runs), and the light is now averaged over the sample in which the panel's charge moves. The fit now runs the loop at twice the
    recordings' rate (`--fine`), which brings it within 0.03 dB of the finished model up to 15 kHz.
16. The fast trap became a store that is always in balance with the free electrons: its time ran to every lower limit it was given, 1 ms and then 0.1 ms. One constant fewer. Changes 15 and 16
    leave the choice sets where they were (0.273, 0.192, beyond 15 dB 0.302). What they bring is that the finished model is now as good as the fit: 0.239 dB on the training
    recordings against 0.238, where it was 0.249 against 0.240.
17. A deep trap, in the fitting tool only. The recordings start after long darkness, and both units then need up to a second to reach heavy reduction: at Peak Reduction 9 and 10
    the model was 2.5 to 4 dB ahead of the first unit for almost a second, and in all 18 recordings of the second unit from 60 up it was ahead for some five seconds. One more trap that fills with the
    first loud music and then stays full explains part of it. At positions left out of the fit, the first two seconds go from 0.94 to 0.82 dB (first unit) and from 1.57 to 1.16 dB (second). How long it takes
    to empty can't be read from the recordings: 40 seconds or more all do as well. At Peak Reduction 10 the model is still about 2 dB ahead between 0.4 and 1 s.
    A unit in use has played before and a full trap does nothing, so the plugin leaves it out. The dial gains are therefore matched once more without it; only position 2 moved by more than half a percent.

**Tried in the same round, without gain (nothing taken over):** the panel's carriers left over from earlier half waves, an afterglow of the phosphor and a shift of the
driver's bias under overload (each went to zero, or left 0.296 to 0.297 and 0.206 to 0.207); recombination that saturates (0.296, 0.205); the unit's
5 Hz resonance before or behind the attenuator (training 0.259 to 0.260 and 0.261; docs/MEASUREMENTS.md).

**Tried with changes 12 and 13, without gain:** a second high-pass in the sidechain (went to 0 Hz), a low-pass behind the driver for the panel's own capacitance (went to
68 kHz; 0.283, 0.192), a limit of its own for the first sidechain valve and recombination that saturates (both stopped early: the fit itself stood still at 0.234 dB).

**Tried with change 14, without gain:** the quick part following light squared times the fast trap's filling (0.276, 0.189), a free exponent for the free electrons (came out at 1.3;
0.272, 0.189), a ceiling on it (stopped early), a quick part of its own for the second unit (0.273, 0.189) and one shared by both (0.274, 0.192, beyond 15 dB 0.317).

**Tried with change 17, without gain:** different thresholds for the panel's two directions, meant to bring the second harmonic that is missing at Peak Reduction 5 to 7. The fit turned the difference
the other way round, the levels stayed the same (training 0.241 and 0.241) and the harmonic got no closer.

## Repeat it

```bash
<python with NumPy> -I tools/dataset/harmonics.py data/converted/train
```
```bash
build/leveler-fit data/converted e fit --params tools/fit/params/e.txt --set deepdensity=40 --fine --from-start --above 15 --harmonics 0.02 --second 0.5 --free limitohms,nonohmic,quick,quickseconds,asymmetry,cathodelift,knee,middledensity,middlecapture,middleseconds,bound,boundhalf,deepdensity,deepcapture,u2.ladder,u2.capture,u2.limitohms --freeze u2.nonohmic,u2.quick,ladderslope,deepseconds --also data/converted/signaltrain,3c,44100,mask_music.npy,0,120 --also data/converted/signaltrain,3c,44100,mask_music.npy,540,60 --also-hold-out 0,1,2,3,4,5,6,7,9,11,13,15,17,19
```

Then once more with `--set deepdensity=1e-9`, without `--from-start`, and with everything but the dial gains (`knob...`) frozen.

`tools/validation/final_check.py` made the final score. Running it now would score the changed model: a second look, to be marked as one.
