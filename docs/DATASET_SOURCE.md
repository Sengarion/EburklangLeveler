# Recordings: source, licence, inventory

## Inventory

| Dataset | Content | Licence | Status here |
|---|---|---|---|
| **Optical Dynamic Range Compressors (LA-2A, CL 1B)**, R. Simionato and S. Fasciani, Kaggle, DOI 10.34740/kaggle/dsv/8968089 | Hardware LA-2A, 48 kHz mono, 11 Peak Reduction positions x 2 modes | CC BY-SA 4.0 | **Used for fitting and testing.** Only the two hardware LA-2A files |
| Same dataset, other files | CL 1B hardware; LA-2A software emulations | CC BY-SA 4.0 | Not downloaded; emulations are excluded from fitting on principle |
| **SignalTrain LA2A 1.1**, B. Colburn and S. Hawley, Zenodo 3824876 | "Teletronix LA-2A", revision not said, 44.1 kHz, Peak Reduction 0 to 100 in steps of 5, both modes | CC BY 4.0 | **First used once as a check on finished models, since then a part of series 3c is used for fitting** (docs/DEEP_REDUCTION.md). The Hugging Face page of that name holds no audio |
| Studio Capture NAM profiles | Machine-learned captures, for sale | Commercial | No copies found on this Mac; not bought |

The two groups may have measured different units. Nothing here assumes otherwise.

## Files used

| File | Bytes | SHA-256 |
|---|---|---|
| `LA2A_analog_train.pickle` | 1,135,833,859 | `ee3507b0fcef0c8383015b898692abfe2c36252c9497b21b23772041326e2abe` |
| `LA2A_analog_test.pickle` | 513,709,587 | `72c1be99a7cbdb677272cbc242f44e90ad4c145d400e3074158515a6aa83a19f` |
| `SignalTrain_LA2A_Dataset_1.1.tgz` | 20,698,756,397 | `800ee0de48619a5f5a59577026f8ef7fa626e04e983942de29c45926e6b0c1dc` |

The SignalTrain archive also matches the MD5 on Zenodo. Downloaded 2026-12-30 and 31, unchanged since. `data/` is outside version control.

## Safe handling

Pickle files can run code when opened. `inspect_pickle.py` lists what a file would call without opening it; both files only ask for
three NumPy array functions. `convert.py` then uses an unpickler that allows exactly those three and refuses everything else.

```bash
python3 -I tools/dataset/unpack.py data/raw
```
```bash
python3 -I tools/dataset/inspect_pickle.py data/raw/LA2A_analog_train.pickle
```
```bash
<python with NumPy> -I tools/dataset/convert.py data/raw data/converted
```
```bash
<python with NumPy> -I tools/dataset/make_mask.py data/converted train
```

Run `make_mask.py` for `test` as well.

## What is in them (measured)

- Train: 22 rows of 134.4 s. Test: 22 rows of 60.8 s. All samples finite.
- **`z` column 0 is Peak Reduction (0 to 10), column 1 the switch: 0 Compress, 1 Limit.** The paper speaks of 10 positions; the files
  hold 11. Row order within a mode is 0, 1, 10, 2, 3 ... 9.
- Input and output are aligned to the sample, same polarity. Insertion gain at Peak Reduction 0: -3.39 dB (Compress), -3.46 dB (Limit).
- Rows start up to 1024 samples apart, so compare `x[i]` with `y[i]` only.
- The input's level depends on the row, up to 2.2 dB: real loading by the unit (docs/CIRCUIT.md). Never level-match the pairs.
- Below about 10 Hz and around edits some frames have no usable gain, even without compression. `make_mask.py` leaves out frames that
  are more than 1 dB off **at Peak Reduction 0**: 4.5 % of train, 1.7 % of test. It never looks at a model or a compressed row.
- Dynamic range limits: there is no silence or steady carrier long enough to follow recovery beyond about 2.4 s.

## SignalTrain (measured)

- 85 usable pairs: series 3c (20 minutes each) and 2c (15 minutes). 32-bit float, aligned to the sample, same polarity.
- Within a series every recording holds the same programme. Five of 3c start 8600 samples later in it.
- 3c is music, with synthetic blocks at about 265 to 334, 643 to 737 and 997 to 1087 s that are mostly 2 to 20 Hz energy. 2c turns
  synthetic after about 5 minutes, and its input is clipped there in about 6 % of samples; it is clipped in places before that too.
- Without compression the gain is steady within a few hundredths of a dB in the music. 138 was made at another Gain setting.

## What the numbers are

Gain reduction in these documents is the output/input level ratio in short frames. **It is estimated from audio pairs.** Nobody
measured the photocell or the meter.

## Licence of the fitted numbers

As in Eburklang Opto: the fitted constants (`Source/dsp/FittedConstants.h`, `tools/fit/params/`) come from the CC BY-SA 4.0 recordings.
As far as they are an adaptation of them, they are licensed under GPLv3, which Creative Commons lists as compatible, and combined
with the AGPLv3 rest under section 13. `CREDITS.md` carries the credit. No recording is distributed. Get advice before any
closed-source or commercial release.
