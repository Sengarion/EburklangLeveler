# Research: findings and open questions

Status 2026-12-31. Details: CIRCUIT, DATASET_SOURCE, OPTICAL_MODEL, MEASUREMENTS, SECOND_UNIT_CHECK, ACCURACY_AND_LIMITS.

## In short

- One set of public hardware recordings covers 11 Peak Reduction positions in both modes. It is good enough to fit and test on.
- A model built on the schematic's attenuator, a light law and a photocell with traps that fill up follows recordings it never saw
  within 0.42 dB RMS.
- On a second, independent dataset it is again the best of the four, 0.44 dB, but too weak beyond 15 dB of reduction.
- LustreOpto's two-stage recovery, refitted, reaches 0.58 dB; a single time constant 0.83 dB.
- The recordings disagree with the schematic about one resistor, R7.

## Literature

| Source | What it gives | Used for |
|---|---|---|
| 1966 and reissue manuals | Schematics, voltages, specifications, release text | Circuit, amplifier, plausibility |
| Simionato and Fasciani, arXiv 2408.12549 | How the recordings were made | Dataset |
| Yu and Fazekas, arXiv 2509.10706 | A one-stage, feed-forward model fitted to SignalTrain. Finds about 4:1 in Compress, and that one release time only averages two stages | Comparison: our curves reach about 3.7:1, and our single state is the weakest model too |
| Work on photoconductivity in cadmium sulphide (arXiv 1806.01894; Phys. Rev. 101, 1668) | Slow, stretched decay from a spread of trap depths. Seen as summaries only, not read in full | The idea behind model D |

Not readable from here: GroupDIY threads, the Library of Congress manual, the publisher's version of the Oslo paper.

## Open questions, by priority

1. **Deep reduction.** Why does the model fall short beyond 15 dB, most of all with loud input? The second dataset reaches that region;
   the first hardly does. Light law, driver limit, or the cell's lowest resistance?
2. **The first 30 ms.** Every model reduces too much there, and the single state does best. Is the panel's light delayed, is the driver
   slower than assumed, or does the cell's attack depend on what came before?
3. **R7.** What resistance do real units have between the sidechain's tap and the photocell, in both switch positions?
4. **Recovery beyond 2 s,** and whether long exposure lengthens it. Needs a recording: 10 s loud, then 20 s of a quiet steady tone.
5. **Distortion under compression.** Where does the second harmonic come from: the driver valve's asymmetry, or the panel? Why is the
   third stronger than the model's?
6. **Bass.** Is the dimming below about 350 Hz the panel, or the capacitor in series with it?
7. **Amplifier.** Why 14 dB of feedback instead of 20? Check the drawing's faint values, the valve constants, and the follower's gain.
8. **R37.** Was the recorded unit's sidechain set flat?
9. **Dial law.** A smooth curve for Peak Reduction, for in-between positions.
10. **Unit to unit:** how far apart are two real units? Without that, 0.4 dB can't be judged.

## Next steps

1. Deep reduction (question 1): fit light law and driver limit on part of SignalTrain, choose on held-out positions, and check that the
   first dataset doesn't get worse. SignalTrain then no longer counts as independent for those constants.
2. Onsets and sidechain asymmetry (questions 2 and 5), chosen on held-out positions only.
3. Gain stage: follower valve, transformers, phase, level calibration.
4. Plugin shell (JUCE, VST3, CLAP) with Peak Reduction, Gain and Compress/Limit. Extras only after that, marked as extensions.
