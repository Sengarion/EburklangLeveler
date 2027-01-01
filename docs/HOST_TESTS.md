# The plugin in real hosts

What has been tried, and how to try the rest. **Automatic tests aren't a listening test, and nobody has reported on the plugin's sound yet.** Empty means: not tried.

## Matrix

Version: 0.3.2, macOS on Apple Silicon. A = measured automatically, H = by hand.

| | REAPER 7.86, VST3 | REAPER 7.86, CLAP | Cubase / Nuendo | Studio One | Ableton Live | Bitwig Studio | Others |
|---|---|---|---|---|---|---|---|
| 1. Saved session recall | A: bit-identical | A: bit-identical (one exception below) | | | | | |
| 2. Automation | A: up to a block early (below), none missing | A: at its own sample, none missing | | | | | |
| 3. Offline rendering | A | A | | | | | |
| 4. Transport changes | | | | | | | |
| 5. Live input monitoring | | | | | | | |
| 6. Sample rates | A: 44.1, 48, 96, 192 kHz | A: the same | | | | | |
| 7. Bypass | A: the input, bit for bit | A: the same | | | | | |
| 8. Oversampling changes | A: before a render only | A: the same | | | | | |
| 9. Stereo buses | A: Linked, Dual-Mono, Mono | A: the same | | | | | |
| 10. Many instances | A: 16 tracks | A: 16 tracks | | | | | |

Windows and Linux: nothing tried in a host; both are built, tested and validated automatically.

## REAPER, automatic (2026-12-31, extended 2027-01-01)

`<python with NumPy> -I tools/hosts/reaper_check.py <folder with the .vst3 and .clap> <work folder> [out.json]`, about 20 seconds, macOS, one REAPER per format. The exit code is 1 if a required comparison fails. It starts a REAPER of its own with separate settings, plays nothing, and
checks that the intended files were loaded. Numbers: `docs/validation/reaper-0.1.2.json` and `reaper-0.1.3.json`; 0.2.0, 0.2.1 and (at Tolerance 0) 0.3.0 give the same numbers as 0.1.3.
Since 0.3.0 it runs at Tolerance 0, because every instance draws its own units; the numbers are still the same. One more project keeps its units at 100 %: saved, reopened and rendered again it is bit-identical in both formats.

Since 2027-01-01 it also checks: exports half a second after an oversampling change, and from the reopened project, have the chosen factor throughout; an export in the same instant has one factor throughout (the old or the new one);
Mono gives two equal channels; Linked, Dual-Mono and Mono come back with their units; the gain's automation moved back and forth loses no step. Numbers for 0.3.1: `docs/validation/reaper-0.3.1.json`, nothing failed; the files of 0.3.2 are bit-identical. REDRAW
is a button, which a script in REAPER can't press; `Tests/plugin/UnitTests.cpp` redraws, saves and reopens. The one sample at 192 kHz (5 microseconds) is the modelled treble response, not a wrong delay.

| | 0.1.2 | 0.1.3 |
|---|---|---|
| Gain step against its point, CLAP | 0 to 485 samples early | in place, within 4 samples |
| Gain step against its point, VST3 | 140 to 485 samples early | the same |
| Project with 8x and all controls moved, reopened and rendered at once: CLAP against VST3 | **a jump in the middle of the file**, as loud as the sound itself | bit-identical |
| Everything else in the table above | as in 0.1.3 | as above |

- "In place": the step shows 54 to 58 samples *before* its point, and that is right. The plugin's linear-phase filters spread a step by about 54 samples each way, and the host has taken the 108 samples of
  latency away.
- **The jump:** REAPER prepares a CLAP plugin first and loads the project's settings then. The new delay was reported only during the render, and REAPER restarted the plugin for it, in the middle of
  the file. Now a render runs on one engine from start to end, and a loaded state reports its delay at once (`TransitionTests.cpp`).
- **The exception:** choose another oversampling and start a render at once, as only a script can, and a CLAP renders that one file with the setting that was running. In the test it was 4x instead of 8x, and the file
  differs from the reopened project's by -24 dB at most, nearly all of it treble. A moment later, or after reopening, the chosen setting is used.
- **VST3:** JUCE's wrapper takes only the last automation point of a block and applies it at the block's start. That is how VST3 plugins made with JUCE 9.0.5 behave, unless the host cuts its blocks at automation
  points. With blocks of 512 samples it is 11 ms at most. Use the CLAP where exact places matter.

## By hand

Write down host, version, system, format, sample rate, buffer size and the plugin's version. Use a track with music and one with a 1 kHz tone: clicks and gaps show in the tone.

1. **Recall:** change all eight parameters (Peak Reduction, Gain, Mode, Stereo, Mono, Tolerance, Meter, Oversampling), save, close, reopen. All values, the two unit numbers and the sound must be back. Repeat with a project saved by Lustre Leveler 0.1.0: it must open at Tolerance 0 %.
2. **Automation:** a step in Gain in the middle of a bar; then Peak Reduction, Mode and Stereo. No click; the change is where it was drawn (VST3: up to a block early).
3. **Rendering:** render the same project twice, and once in real time. The two offline files must null.
4. **Transport:** play, stop, jump, loop. No click that isn't there without the plugin.
5. **Live input:** transport stopped, input monitored. Change oversampling 2x, 4x, 8x. No gap, no click.
6. **Sample rate:** change the project's rate with the plugin loaded. It keeps working, and the text beside the oversampling says what is running.
7. **Bypass** during a tone: no click, no shift against a parallel dry track.
8. **Oversampling while playing:** the change waits, the plugin says so, and it is carried out after the stop.
9. **Stereo bus:** Linked, Dual-Mono and Mono on a wide mix; a mono track; a track with one side inverted (Linked hardly reduces it, as documented).
10. **Units:** two instances show different numbers; save and reopen the project, they are still there. Redraw and Tolerance during a sound: no click.
11. **Many instances:** 32 of them, with the interface of several open. No dropouts at the usual buffer size.
12. **Analysis:** open and close it with the tab at the lower edge, change between its two views, resize the window with it open, close and reopen the plugin's window. The window grows and shrinks with it, nothing is cut off. (If the host
    gives no more room, the whole front gets smaller instead.)

## Listening

Listening answers other questions than the measurements, so keep the results apart. Match levels first: 0.1 dB louder is already "better". Render the plugin and what it is compared with, bring both to the same loudness
(integrated LUFS within 0.1), and compare blind, by ABX where possible. Material: a lead voice, bass, drums with room, a full mix; 3, 7 and 12 dB of reduction on the meter. Write down what was heard before looking up which was
which. One listener's preference is no statement about accuracy, and 0.26 dB of error is none about how it sounds.
