# Recording a hardware unit for an independent test

For owners and technicians of an LA-2A-type unit who want to help. About an hour of recording for one unit. Every recording used so far has played some part in building or
scoring the model (docs/VALIDATION.md), so only a unit nobody has fitted can give an independent test. Nobody has recorded with this protocol yet.

## Before recording

1. Say so in the [issue about new recordings](https://github.com/Sengarion/EburklangLeveler/issues/9) first. The recordings must be yours to give, under a licence that
   allows use and, if you agree, publication.
2. Make the signals: `python -I tools/validation/capture_signals.py <folder> [sample rate]`. Four WAV files, each with a list of what starts when.
3. Let the unit warm up for at least 30 minutes, and write down how long.
4. **Calibrate.** Play the 1 kHz tone at -20 dBFS and measure the voltage at the unit's input with a meter. Do the same at the output, against what the converter records. Without these
   two numbers a unit that is less sensitive can't be told from a quieter recording.
5. Record the converter alone, output straight to input, with file 1 once.

## What to write down

| | |
|---|---|
| Unit | Maker, model, revision, year; serial number only if you like (it won't be published without your consent) |
| Photocell | Type and age, if known; replaced or original |
| Valves, repairs, changes | What is known |
| R7 | If someone qualified has the unit open anyway: its value, and a photograph of the board. **Never open it yourself: it holds dangerous voltages, also after it is switched off** |
| Rear adjustments | The sidechain's treble setting (R37) and the stereo adjustment (R3) |
| Converter | Model, sample rate, input and output setting, and digital full scale in dBu, both ways |
| Room | Mains voltage and frequency, rough temperature |
| For every file | Peak Reduction, Gain, Compress or Limit, time since switching on, and how long it was silent before |

## Recording

Sample rate 48 kHz or more, 24 bit, no processing, one file per pass from start to end. Set Gain once so that nothing clips, and leave it alone.

| Pass | File | Settings | Minutes |
|---|---|---|---|
| 1 | 1-settings | Peak Reduction 0, Compress: the unit without reduction | 4 |
| 2 to 9 | 1-settings | Peak Reduction 30, 50, 70 and 100, each in Compress and in Limit | 30 |
| 10 | 1-settings | 70, Compress, **once more at the end**: what the unit itself changes meanwhile | 4 |
| 11 | 2-darkness | 70, Compress, after the unit has been silent | 11 |
| 12 | 3-exposure | 70, Compress | 6 |
| 13 | 4-linked-pair | Only for two units linked as the manual says, both at 50, then both at 70 | 3 |

Then, if there is time, ten minutes of varied music that you may pass on, at 50 and 70. Always set the dial from the same side, and photograph it.

**What file 1 holds:** a click for lining up and polarity, a calibration tone, level steps from -40 to 0 dBFS, bursts from 10 ms to 1 s, treble bursts from 2 to 100 ms, ten seconds of loud tone and then
20 s of a quiet one (recovery at 1, 2, 3, 5 and 10 s), bass from 25 to 100 Hz, three pairs of tones for intermodulation, tones at three levels for harmonics, and sweeps at two levels and both
polarities. The quiet tone at -50 dBFS between them shows the gain while nothing is being compressed.

## Rules for scoring

1. The recordings stay unopened until the model is frozen (`frozen.py manifest`) and the rules are committed: what is scored, over which frames, and what may be adjusted.
2. Only the calibration, the settings and the file lengths may be looked at before. Converter and polarity errors are corrected from the calibration passes alone.
3. Tiers as in docs/VALIDATION.md, never mixed: nothing adjusted; input level from the calibration; dial matched; constants of the unit's own.
4. Pass 10 against the same setting before it gives the unit's own repeatability. No error below it means anything.
5. One run. The numbers are published whatever they are. After that the recordings count as used.
