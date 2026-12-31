# Accuracy and limits

What may be said about the model, and what may not.

## May be said

- "Gain reduction follows recordings of one hardware unit within 0.42 dB RMS (median 0.15 dB) on recordings not used for fitting."
- "On a second, independent set of recordings, with only the dial matched, it is within 0.44 dB RMS (0.53 where the unit compresses)."
- "The attenuator and the output amplifier's valve stages are calculated from the published schematic."

## May not be said

- That it is indistinguishable from the hardware, or matches *every* unit. One unit was used for fitting; its revision and age are unknown.
  The second dataset names no serial number either, so nobody can say that it is a different unit.
- That attack times, recovery beyond about 2 s, or stereo behaviour were measured. They weren't.
- That the photocell was measured, or that the model's traps are the cell's real physics.
- Anything about distortion accuracy. See below.

## Known gaps, largest first

1. **First 30 ms after sudden onsets.** 1.05 dB RMS on test, single frames up to 10 dB, and on average too much reduction. The simplest
   model is slightly better here (0.99 dB).
2. **Heavy compression.** 0.67 dB at position 9, 0.89 dB at 10. Beyond 15 dB of reduction the second dataset shows 1.3 dB too little on
   average, and more with loud input. All photocell models share this, so look at the light law and driver limit.
3. **Distortion under compression.** The third harmonic has the right trend but is 2 to 8 dB too weak at position 10 and weaker still
   at 5. The hardware's second harmonic (-48 dB at 100 Hz, position 10) is missing: the model's sidechain is symmetrical.
4. **Bass under compression** is the weakest material, 0.58 dB.
5. **R7** has to be about 0.95k where both schematics say 2.7k (docs/CIRCUIT.md).
6. **Amplifier feedback** comes out at 14 dB; the manual says about 20. Distortion still lies inside the published limits. The follower
   valve is a fixed gain, transformers and coupling capacitors aren't modelled, and the operating level is assumed (0 dBFS = +22 dBu).
7. **Small phase shifts** of the unit aren't modelled. Even without compression they leave a waveform difference of -28 dB.

## Metrics the material can't give

Attack time from an isolated onset; recovery at 3, 5 and 10 s; static curves over a wide level range; intermodulation; hardware
aliasing; differences between units; stereo. All are *unavailable*, not zero.
