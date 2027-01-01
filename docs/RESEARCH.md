# Research: findings and open questions

Status 2027-01-01. Details: HYPOTHESES, VALIDATION, CIRCUIT, DATASET_SOURCE, OPTICAL_MODEL, MEASUREMENTS, SECOND_UNIT_CHECK, ACCURACY_AND_LIMITS.

## In short

- One set of public hardware recordings covers 11 Peak Reduction positions in both modes. It is good enough to fit and test on.
- A model built on the schematic's attenuator, a light law and a photocell with traps follows recordings of the same unit that were not used in the fit within 0.33 dB RMS,
  0.26 above 15 Hz (model E as released; not a blind test, see VALIDATION).
- A panel that stores charge fits the recordings best (not measured on a panel). With that, one constant explains the weak light in bass, the weak first pulse of a hit and the light while the voltage falls,
  and the two recorded units agree on the sidechain. Held-out error now 0.27 and 0.19 dB (compared above 15 Hz).
- After long darkness both units need up to a second of loud music to reach heavy reduction (docs/DEEP_REDUCTION.md, change 17). A plugin that is in use shouldn't do that, so it doesn't.
- The attenuator's source resistance and about 100 pF at the next valve show in both units' phase, in proportion to the gain reduction.
- The first unit's photocell isn't a pure resistor: it conducts better under voltage. The second unit's shows no sign of that.
- Eburklang Opto's two-stage recovery, refitted, reaches 0.58 dB; a single time constant 0.83 dB.
- The recordings disagree with the schematic about one resistor, R7.

## Literature

| Source | What it gives | Used for |
|---|---|---|
| 1966 and reissue manuals | Schematics, voltages, specifications, release text | Circuit, amplifier, plausibility |
| Simionato and Fasciani, arXiv 2408.12549 | How the recordings were made | Dataset |
| Yu and Fazekas, arXiv 2509.10706 | A one-stage, feed-forward model fitted to SignalTrain. Finds about 4:1 in Compress, and that one release time only averages two stages | Comparison: our curves reach about 4.5:1, and our single state is the weakest model too |
| Work on photoconductivity in cadmium sulphide (arXiv 1806.01894; Phys. Rev. 101, 1668) | Slow, stretched decay from a spread of trap depths. Seen as summaries only, not read in full | The idea behind models D and E |

Not readable from here: GroupDIY threads, the Library of Congress manual, the publisher's version of the Oslo paper.

## Open questions, by priority

1. **The first 30 ms.** Better since the panel stores charge, but still the largest error, and it repeats from recording to recording. It is worst after two seconds of quieter sound; a further trap doesn't explain it
   (docs/HYPOTHESES.md). What else depends on what came before?
2. **The panel's charge.** A measurement of a real panel, light against voltage over one cycle, would show whether the constant is right.
3. **R7.** What resistance do real units have between the sidechain's tap and the photocell, in both switch positions?
4. **Recovery beyond 2 s,** and whether long exposure lengthens it. Needs a recording: 10 s loud, then 20 s of a quiet steady tone.
5. **Distortion under compression.** The second harmonic at heavy settings comes from the panel's two sides, it seems. What is missing at positions 3 to 7? Is a cell that conducts
   better under voltage common, a matter of age, or one unit's fault?
6. **Bass.** The high-pass at 20 and 26 Hz: which capacitor is it?
7. **Amplifier.** Why 14 dB of feedback instead of 20? Check the drawing's faint values, the valve constants, and the follower's gain.
8. **R37.** Was the recorded unit's sidechain set flat?
9. **Dial law.** A smooth curve for Peak Reduction, for in-between positions.
10. **Unit to unit:** the two recorded units differ in light sensitivity, slow recovery, R7, distortion and treble. How much is usual?

## Next steps

1. New recordings of a unit nobody has fitted, with its levels in dBu: docs/CAPTURE_PROTOCOL.md. Every set there is has been used.
2. Onsets and the second harmonic (questions 1 and 5), chosen on held-out positions only.
3. Gain stage: follower valve, transformers, phase.
4. Decide which unit's distortion and recovery the plugin follows, or offer both.
5. Real hosts and ears: docs/HOST_TESTS.md.
6. Further extras for the plugin, marked as extensions of the original, as Mono and the 25 units are.
