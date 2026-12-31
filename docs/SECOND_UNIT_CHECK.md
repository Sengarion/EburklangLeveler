# Check on a second set of recordings (SignalTrain LA2A 1.1)

This was the independent check of models A to D. Model E has since been fitted on a part of the same recordings (docs/DEEP_REDUCTION.md).

## Rules, fixed on 2026-12-31 before any model was run on it

1. Models A to D keep every fitted constant: photocell, light law, sidechain filters, driver limit, R7. No choice between models is
   made from the result.
2. Matched to this material: the output/input gain without compression (one per mode and series, median of the recordings at Peak
   Reduction 5 to 20) and **one sidechain gain per dial position**, shared by both modes. The dial's scale and the recording level
   can't be known otherwise.
3. That matching uses seconds 0 to 240 of series 3c (0 to 150 of 2c). Scores use only what comes later.
4. **Main result:** series 3c, music after 240 s, 10 ms frames. **Second result:** series 2c, music from 150 s to the start of its
   synthetic part. The synthetic blocks are reported apart: most of their energy lies between 2 and 20 Hz.
5. Left out for every model: frames more than 1 dB off in any recording at Peak Reduction 5 to 20 (3 frames either side); frames in
   which that recording's own input or output reaches digital full scale, and 1 s after a clipped input; 3 s after a synthetic block;
   input below -50 dBFS; recording 138 (another Gain setting) and 221 (taken for a short
   repeat; wrongly, see docs/DEEP_REDUCTION.md).

## Results (measured, 2026-12-31)

One run, by the rules above. RMS level error in dB, 10 ms frames.

| Series 3c, music after 240 s | A | B | C | **D** |
|---|---|---|---|---|
| **All 41 recordings (main result)** | 0.547 | 0.570 | 0.493 | **0.438** |
| Only those that compress, Peak Reduction 35 to 100 | 0.659 | 0.686 | 0.593 | **0.525** |
| Compress / Limit | 0.555 / 0.540 | 0.575 / 0.565 | 0.501 / 0.486 | **0.444 / 0.431** |
| First 30 ms of onsets | 0.784 | 0.894 | 0.738 | **0.692** |
| Recorded reduction 1 to 3 dB | 0.789 | 0.744 | 0.635 | **0.491** |
| 6 to 10 dB | 0.707 | 0.821 | 0.547 | **0.524** |
| 10 to 15 dB | 0.780 | 0.850 | 0.722 | **0.700** |
| More than 15 dB | 1.703 | **1.654** | 1.753 | **1.654** |
| Synthetic blocks | 0.748 | 0.775 | 0.671 | **0.669** |

Model D in detail: median 0.084 dB, 95th percentile 0.883, largest 9.44, mean -0.031. That is about 7 hours of scored recordings, but the
same music in each.

| Peak Reduction | 0 to 25 | 30 | 40 | 50 | 60 | 70 | 80 | 90 | 100 |
|---|---|---|---|---|---|---|---|---|---|
| Model D | 0.10 | 0.13 | 0.20 | 0.27 | 0.30 | 0.36 | 0.50 | 0.81 | 0.97 |

| Series 2c, 150 to 300 s | A | B | C | **D** |
|---|---|---|---|---|
| All 41 recordings | 0.870 | 0.908 | 0.837 | **0.810** |
| Compress | 0.711 | 0.751 | 0.596 | **0.538** |
| Limit | **0.987** | 1.024 | 1.000 | 0.988 |

## What it means

- **The photocell carries over.** Model D stays the best of the four on recordings that played no part in building or choosing it. On 3c
  its error is close to the first dataset's test result (0.419), but the two aren't strictly comparable: other music, and other shares
  of idle recordings.
- **The two-stage recovery doesn't.** It beat the single time constant on the first dataset's test recordings and loses to it here.
- **Deep reduction is too weak.** Beyond 15 dB every model gives 1.3 dB too little on average, and at Peak Reduction 100 with loud input
  more than 2 dB too little (Limit). All four miss alike, so the likely cause is what they share. *Since found:* the panel's behaviour in bass, which
  the models had wrong (docs/DEEP_REDUCTION.md, docs/OPTICAL_MODEL.md).
- **Series 2c is poor material.** Some recordings are faulty, mainly Limit at 90 and 100: in one passage the output is 17 dB louder than
  the input in the middle of heavy compression. The rules had no exclusion for that, so these frames count.
- **The dial matches between the two series** within 0.8 dB from position 50 upwards, relative to position 50.
- **Not shown here:** that these are two different units. The dataset says "Teletronix LA-2A" and gives no serial number or revision. *Since
  then:* they differ clearly in distortion, so they are two units or one in two conditions. Nor how
  well the model does without matching the dial, or on sudden isolated onsets.

## Repeat it

```bash
<python with NumPy> -I tools/dataset/signaltrain_convert.py data/raw/signaltrain/unpacked data/converted/signaltrain 3c
```
```bash
<python with NumPy> -I tools/validation/second_unit.py build/leveler-fit data/converted/signaltrain data/validation/signaltrain 3c abcd
```
```bash
<python with NumPy> -I tools/validation/second_unit_score.py data/converted/signaltrain data/validation/signaltrain out.json 3c abcd
```
