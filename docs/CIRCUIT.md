# Circuit map

What the reference unit's circuit does, where each fact comes from, and how the model uses it.

**Labels used in all documents:** *measured* (from hardware recordings), *schematic*, *specification* (manufacturer), *fit* (numbers
fitted to recordings), *theory*, *secondary* (other people's text), *assumed* (provisional), *extension* (not in the hardware).

## Sources

| Short name | Document | Read how |
|---|---|---|
| **1966 manual** | Teletronix LA-2A instruction manual, drawing S-1014-1J, dated 12-21-65, revised 3-18-66 | Page images. The scan is poor in places |
| **Reissue manual** | Universal Audio LA-2A manual, revision 1.3, 2000 | Text and page images; Figures 5 to 7 on its pages 9 to 11 |

Not readable from here: the GroupDIY threads and the Library of Congress copy (both refuse automated reading). No drawing of the
original LA-2, of the earlier LA-2A revisions, of the 2-LA-2 or of any clone was examined, so nothing here speaks for those.

## Signal path

```
input -- T1 -- x --+-- R6 68k --+-- R7 2.7k --+-- Gain R1 100k -- V1A -- V1B -- V2 follower -- T2 -- output
                   |            |  (Limit     |
                 R5 68k         |   only)   photocell
                                |             |
                                |            ground
                                +-- R2 100k Peak Reduction -- V3 -- V4 -- light panel -- shines on the photocell
```

| Part | 1966 value | Label | In the model |
|---|---|---|---|
| T1 input transformer, HA-100X | ratio not printed | schematic | Not modelled. Flat within 0.1 dB, 30 Hz to 7 kHz (measured) |
| R5 across the secondary | 68k | schematic | Not needed: the recorded input is already the voltage at the unit's terminals. See "Input loading" |
| R6 series | 68k | schematic | `Attenuator.h` |
| R7, Limit only | 2.7k in both manuals | schematic | **The recordings want 0.5 to 1.1k.** See "Open: R7" |
| Photocell, half of T4A | no resistance data found | - | `OpticalCell.h` (fit) |
| Gain R1 / Peak Reduction R2 | 100k / 100k | schematic | `Attenuator.h`; the dials' tapers are fitted or left out |
| R37 1M with C12 0.001 uF | before V3 in 1966, after V3 in the reissue | schematic | Taken as set flat, as the reissue manual says it leaves the factory. The recorded unit's setting is unknown |
| V3 12AX7 (parallel), V4 6AQ5 | R31 1k, C8 0.03 uF, R33 220k; R34 22k 2 W, R36 1k | schematic | One soft limit and first-order filters (fit), not a valve model. C8 with R31 is in it by itself: `SidechainParams::cathodeLift` |
| Coupling to the panel | C11 0.01 uF (1966); 0.1 uF plus 0.0047 uF in series (reissue) | schematic | Inside the fitted filters |
| V1A, V1B 12AX7 | R9 220k, R10 1.5k; R13 220k, R14 2.7k; 205 V | schematic | `OutputAmplifier.h`, solved from these values |
| V2 12BH7A | R17 10k, R18 1k, R20 1k | schematic | Fixed gain 0.93 (assumed) |
| Feedback | R21 100k, R22 33k, R11 68k | schematic | In `OutputAmplifier.h`. The reissue drawing prints R16 68k and C2 0.1 at that spot, probably a drafting error |
| T2 output transformer, A-24 | ratio not printed | assumed 5:1 | Level only |

## How the gain reduction works

1. **Feedback.** The sidechain listens after R6, so it hears the reduction it causes (schematic; the reissue manual says so in words).
2. **No rectifier, no filter.** The panel is driven by the audio itself (1966 manual, page 4). It flashes twice per cycle, and the
   photocell does the smoothing. *Measured:* the third harmonic under heavy compression rises from -43 dB at 1 kHz to -31 dB at 100 Hz.
3. **Peak Reduction is sidechain gain,** not a threshold (schematic). It isn't linked to Gain.
4. **Limit adds R7** between the sidechain's tap and the photocell. The tap can then never fall below R7's share of the input, so a
   part of the input reaches the sidechain unreduced and the curve flattens. *Measured:* switch position 1 in the recordings reduces
   more; fitting with the labels swapped is far worse (1.23 against 0.85 dB in the same short fit). No ratio is written into the model.
5. **The panel's brightness depends on frequency** as well as voltage (1966 manual, page 4). *Fit:* adding this to the light, not to
   the drive, cut the error from 0.75 to 0.57 dB. Model E gets it from the charge the panel stores (docs/OPTICAL_MODEL.md).

## Stereo link

Terminal 6 of the output strip, "stereo parallel" (schematic, 1966), is the point behind V3 and C9, where C6 with R30 and the stereo adjustment R3 also begin.
Two units are linked by joining their terminals 6 and 7 (1966 manual, page 6 of the scan); the reduction is then
the same in both, whichever channel causes it. Both V3 stages then feed one point through equal resistances, so **both drivers and both panels get the mean of the two
signals** (theory, from the drawing). Consequences:

- A sound in the middle is reduced as in one unit; a sound on one side only reaches the panels at half its voltage.
- **Signals of opposite sign cancel in the sidechain:** very wide or inverted material is hardly reduced. The manual asks for both units to be connected in phase. The README and the plugin's tooltips say so.
  A detector that adds up the channels' energy instead would avoid it, but no original has one. If it ever comes, it is a third choice, marked as an extension, and never the default.
- The two photocells are still two: with equal light they follow each other but for the voltage effect of docs/OPTICAL_MODEL.md.

`ControlPath::setLink` does this. No linked pair was ever recorded for this project, so it follows from the drawing and isn't checked by measurement.
The valves' resistances at the common point are taken as equal. Behind it the plugin's two units differ a little (docs/ARCHITECTURE.md, "The 25 units"); the real adjustment R3 exists because real ones do.

## Input loading (a check on the attenuator)

The recorded **input** gets up to 2.2 dB quieter as gain reduction grows. The attenuator explains it: a lit photocell lowers the load
R6 presents to the transformer. With one free number for the source's impedance the schematic's network predicts this change
within 0.08 dB RMS on settled passages, but only with R5 left out; with R5 in, 0.22 dB. Either the recorded unit has no R5, or the
simple source model hides it. The input's own third harmonic rises with compression too, as it should if the load flickers.

## Open: R7

With the schematic's 2.7k the model under-compresses in Compress and over-compresses in Limit by about 0.25 dB each. Left free, R7
settles near **0.9 to 1.1k in models A to D** and in model E at 0.71k for the first recorded unit and 0.45k for the second. The settled levels alone say the same, without any timing model: at Peak Reduction
10, Limit reduces by about 2 dB more than Compress, and 2.7k would need far more. Possible reasons: a different resistor in
that unit, a switch that doesn't fully bypass R7 in Compress, or something else in the loop that this number absorbs. **docs/HYPOTHESES.md tests them:** a different resistance fits best, a leaking switch worse.
The 1966 drawing shows R7 in series, without the switch. Needs a photograph or a resistance reading of a real unit.

## Differences between the two drawings

| Item | 1966 | Reissue 2000 |
|---|---|---|
| R37 / C12 emphasis network | before V3 | after V3 |
| C11 | 0.01 uF | 0.1 uF |
| Capacitor in series with the panel | none drawn | 0.0047 uF |
| Release text | "0.06 s for 50 %", complete in 0.5 to 5 s; elsewhere 1 to 15 s | 40 to 80 ms to half, complete in 0.5 to 5 s |

Neither dataset's authors say which revision they recorded. An earlier version of the model found clearly different
bass in the two recorded units, which would have suited two units with different coupling capacitors. With the better panel model
(docs/OPTICAL_MODEL.md) that difference is gone: high-pass at 20 and 26 Hz, shelf at 242 and 237 Hz.

## Amplifier check

The valve stages are solved from the resistors above with Koren's published 12AX7 constants (*theory*; not checked against the
original article here).

| Quantity | Manual | Model |
|---|---|---|
| First plate / cathode | 115 V / 1.2 V | 122 V / 0.95 V |
| Second plate / cathode | 120 V / 1.1 V | 125 V / 0.99 V |
| Feedback | "approximately 20 dB" | 14 dB, or 18 dB counting the first cathode's own (docs/HYPOTHESES.md): **a known gap** |
| Distortion at +10 dBm | below 0.35 % | 0.27 % second, 0.03 % third harmonic |
| Distortion at +16 dBm | below 0.75 % | 0.64 % second, 0.14 % third harmonic |

**Measured at Peak Reduction 0 and 1:** the unit adds a second harmonic exactly in proportion to level, -51 dB relative to the tone at 0 dBFS RMS
input, at 180 degrees. After taking off what the input already holds, less than -92 dB stays unexplained. The model's amplifier does the same,
sign included, if digital full scale is +11.4 dBu (*fit*). An amplifier with less distortion at a higher level would look the same.
