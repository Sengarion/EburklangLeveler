# Accuracy and limits

What may be said about the model, and what may not.

## May be said

- "Gain reduction follows recordings of a hardware unit within 0.38 dB RMS (median 0.14 dB) at dial positions not used for fitting." On
  the test recordings the version before the last changes had 0.37 dB (docs/DEEP_REDUCTION.md).
- "With its own tone, slow traps and Limit resistor, the same model follows a second set of recordings within 0.26 dB at positions not used for
  fitting."
- "Without compression the model's waveform is within -54 dB of the recorded unit's, up to 20 kHz."
- "The third harmonic follows the recorded sweeps of the first unit within about 4 dB."
- "The attenuator and the output amplifier's valve stages are calculated from the published schematic."

## May not be said

- That it is indistinguishable from the hardware, or matches *every* unit. The two recorded units differ clearly in bass and in
  distortion. Their revisions and ages are unknown.
- That SignalTrain is an independent test. It was for models A to D; model E is fitted on a part of it.
- That attack times, recovery beyond about 2 s, or stereo behaviour were measured. They weren't.
- That the photocell was measured, or that the model's traps are the cell's real physics.
- That the amplifier's distortion is calibrated in volts. See below.

## Known gaps, largest first

1. **First 30 ms after sudden onsets:** 0.8 dB RMS on the training recordings, on average 0.3 dB too much reduction, most of it in the first
   2.5 ms.
2. **Heavy compression:** 0.6 dB at position 9, 0.65 dB at 10 (training). Bass is the weakest material, 0.55 dB.
3. **Second harmonic under compression** is 10 to 12 dB too weak from position 7 upwards. The recorded one comes and goes with frequency;
   one asymmetry constant can't follow that.
4. **Loud deep bass.** Below 150 Hz the recorded gain moves by 1 to 2 dB within each cycle, lowest at the voltage's peak; the model's hardly moves. So its
   third harmonic is 6 to 11 dB too weak there from position 8, far more at 6, and below 60 Hz it reduces 1 to 2 dB too little from position 7. Three
   explanations were tried and refuted by the held-out positions: light in step with the voltage, dimming that acts on the panel's voltage, and
   both together.
5. **Unit differences.** The first unit's photocell conducts better under voltage; the second one shows no trace of it. The reference model follows the
   first unit, in bass too.
6. **Falling light.** The panel has to shine five to six times brighter while its voltage falls than while it rises. Found by fitting; no
   explanation.
7. **R7** has to be about 0.8k (0.47k for the second unit) where both schematics say 2.7k (docs/CIRCUIT.md).
8. **Amplifier.** Its second harmonic matches the recordings at every level, but only by taking digital full scale as +11.4 dBu, a fitted number.
   Feedback comes out at 14 dB; the manual says about 20. The follower valve is a fixed gain. The transformers' and coupling capacitors' effect on tone is included as measured, their own
   distortion isn't.
9. **Above 13 kHz** loud treble is reduced about 1 dB too much.

## Metrics the material can't give

Attack time from an isolated onset; recovery at 3, 5 and 10 s; static curves over a wide level range; intermodulation; hardware
aliasing; stereo. All are *unavailable*, not zero.
