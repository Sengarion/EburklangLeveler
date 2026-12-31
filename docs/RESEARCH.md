# Research: findings and open questions

Status 2026-12-31. Details: CIRCUIT, DATASET_SOURCE, OPTICAL_MODEL, MEASUREMENTS, SECOND_UNIT_CHECK, ACCURACY_AND_LIMITS.

## In short

- One set of public hardware recordings covers 11 Peak Reduction positions in both modes. It is good enough to fit and test on.
- A model built on the schematic's attenuator, a light law and a photocell with traps follows recordings it never saw within 0.37 dB RMS
  (model E; model D: 0.42).
- The shortfall beyond 15 dB on the second dataset came from its different bass response. With its own tone constants: 0.29 dB.
- The attenuator's source resistance and about 100 pF at the next valve show in both units' phase, in proportion to the gain reduction.
- The first unit's photocell isn't a pure resistor: it conducts better under voltage. The second unit's shows no sign of that.
- LustreOpto's two-stage recovery, refitted, reaches 0.58 dB; a single time constant 0.83 dB.
- The recordings disagree with the schematic about one resistor, R7.

## Literature

| Source | What it gives | Used for |
|---|---|---|
| 1966 and reissue manuals | Schematics, voltages, specifications, release text | Circuit, amplifier, plausibility |
| Simionato and Fasciani, arXiv 2408.12549 | How the recordings were made | Dataset |
| Yu and Fazekas, arXiv 2509.10706 | A one-stage, feed-forward model fitted to SignalTrain. Finds about 4:1 in Compress, and that one release time only averages two stages | Comparison: our curves reach about 3.7:1, and our single state is the weakest model too |
| Work on photoconductivity in cadmium sulphide (arXiv 1806.01894; Phys. Rev. 101, 1668) | Slow, stretched decay from a spread of trap depths. Seen as summaries only, not read in full | The idea behind models D and E |

Not readable from here: GroupDIY threads, the Library of Congress manual, the publisher's version of the Oslo paper.

## Open questions, by priority

1. **The first 30 ms.** Every model reduces too much there. Is the panel's light delayed, is the driver slower than assumed, or does the cell's
   attack depend on what came before?
2. **Falling light.** Why should the panel shine five times brighter while its voltage falls than while it rises?
3. **R7.** What resistance do real units have between the sidechain's tap and the photocell, in both switch positions?
4. **Recovery beyond 2 s,** and whether long exposure lengthens it. Needs a recording: 10 s loud, then 20 s of a quiet steady tone.
5. **Distortion under compression.** Where does the second harmonic come from: the driver valve's asymmetry, or the panel? Is a cell that conducts
   better under voltage common, a matter of age, or one unit's fault?
6. **Bass.** Is the dimming below 125 to 230 Hz the panel, or the capacitor in series with it? Do units after the two drawings differ as the
   two recorded ones do?
7. **Amplifier.** Why 14 dB of feedback instead of 20? Check the drawing's faint values, the valve constants, and the follower's gain.
8. **R37.** Was the recorded unit's sidechain set flat?
9. **Dial law.** A smooth curve for Peak Reduction, for in-between positions.
10. **Unit to unit:** two recorded units differ by more than the model's error, mostly in bass. How much is usual?

## Next steps

1. Onsets and the second harmonic (questions 1 and 5), chosen on held-out positions only.
2. Gain stage: follower valve, transformers, phase.
3. Decide which unit's bass and distortion the plugin follows, or offer both.
4. Plugin shell (JUCE, VST3, CLAP) with Peak Reduction, Gain and Compress/Limit. Extras only after that, marked as extensions.
