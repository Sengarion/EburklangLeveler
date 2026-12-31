# Accuracy and limits

What may be said about the model, and what may not.

## May be said

- "Gain reduction follows recordings of a hardware unit within 0.27 dB RMS (median 0.12 dB) at dial positions not used for fitting, compared above 15 Hz." On
  the test recordings the version before the last changes had 0.37 dB (docs/DEEP_REDUCTION.md).
- "With a few constants of its own, the same model follows a second set of recordings within 0.20 dB at positions not used for
  fitting, compared above 15 Hz."
- "Without compression the model's waveform is within -54 dB of the recorded unit's, up to 20 kHz."
- "The third harmonic follows the recorded sweeps of the first unit within about 2 dB from Peak Reduction 2 up, the second harmonic within about 4 dB
  from 8 up."
- "The attenuator and the output amplifier's valve stages are calculated from the published schematic."

**What these numbers leave out.** The positions weren't fitted, but they were used again and again to choose between versions of the model, so the numbers
are somewhat optimistic. Only the dial's gain was matched there; with a gain interpolated from the neighbouring positions the first one is 0.71 dB (everything
compared). The model as it is now has had no test on recordings that played no part in making it. The last such score, of an earlier version, was
0.37 dB.

## May not be said

- That it is indistinguishable from the hardware, or matches *every* unit. The two recorded units differ in distortion, in
  how much their slow recovery holds, and a little in treble. Their revisions and ages are unknown.
- That SignalTrain is an independent test. It was for models A to D; model E is fitted on a part of it.
- That the stereo link was measured. It follows from the schematic (docs/CIRCUIT.md); two equal units are assumed.
- That attack times, recovery beyond about 2 s, or stereo behaviour were measured. They weren't.
- That the photocell was measured, or that the model's traps are the cell's real physics.
- That the amplifier's distortion is calibrated in volts. See below.

## Known gaps, largest first

1. **First 30 ms after sudden onsets:** 0.65 dB RMS on the training recordings, on average 0.17 dB too much reduction. Where
   two recordings could be compared (positions 6 and 8), the unit repeated these errors almost exactly, so this is the model's error, not chance.
2. **Heavy compression:** 0.39 dB at position 9, 0.41 dB at 10 (training). Bass is the weakest material, 0.34 dB.
3. **Second harmonic under compression** is 4 to 7 dB off up to position 7, 3 to 4 dB above it. Up to position 4 the unit has less of it than the model, from 5 more.
   Where it is furthest off, at 5 to 7, it lies 60 to 75 dB below the tone, 10 to 20 dB below the third.
4. **Loud bass from position 8**, in 0.1 s windows: 0.5 to 0.9 dB too little reduction below 60 Hz, 0.2 dB or less on average from 60 to 160 Hz.
5. **Unit differences.** The first unit's photocell conducts better under voltage; the second one shows no trace of it. The reference model follows the
   first unit.
6. **Third harmonic:** 1 to 2 dB off.
7. **R7** has to be about 0.71k (0.45k for the second unit) where both schematics say 2.7k (docs/CIRCUIT.md).
8. **The slow swing below 10 Hz** that the recorded units add under heavy reduction (docs/MEASUREMENTS.md) is left out on purpose. So is the resonance near
   5 Hz that the unit shows without compression.
9. **Amplifier.** Its second harmonic matches the recordings at every level, but only by taking digital full scale as +11.4 dBu, a fitted number.
   Feedback comes out at 14 dB; the manual says about 20. The follower valve is a fixed gain. The transformers' and coupling capacitors' effect on tone is included as measured, their own
   distortion isn't.
10. **Above 16 kHz** loud treble is reduced about 0.3 dB too much (before the valve's treble lift was modelled: 1.4 dB, and 0.8 from 13 kHz).
    Single tones from 4 to 16 kHz are now within 0.3 dB; noisy, peaky treble (above 3 kHz) at -30 to -25 dBFS is reduced 0.6 dB too little on average from
    position 7, sudden treble hits 0.8 to 0.9 dB in their first 2 ms. Tones at the same frequencies are right, so it isn't the sidechain's frequency response.
11. **At 2x oversampling and high frequencies** the light loop's one sample of delay shows: loud steady tones at Peak Reduction 10 come within -42 to -65 dB of the exact
    solution, at 4x, the default, within -56 to -72 (-6 to +6 dBFS, 1 to 11 kHz).

12. **The first loud second after minutes of silence** is reduced 2.5 to 4 dB more than on the hardware at Peak Reduction 9 and 10, about 1 dB more after 0.3 s at 4 and 5. Left out on purpose: the plugin
    behaves like a unit that has been playing (docs/DEEP_REDUCTION.md, change 17). The scores leave out the first second.

## Metrics the material can't give

Attack time from an isolated onset; recovery at 3, 5 and 10 s; static curves over a wide level range; intermodulation; hardware
aliasing; stereo. All are *unavailable*, not zero.
