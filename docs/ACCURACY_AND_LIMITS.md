# Accuracy and limits

What may be said about the model, and what may not.

## May be said

- "Gain reduction follows recordings of a hardware unit within 0.42 dB RMS (median 0.16 dB) at dial positions not used for fitting." On
  the test recordings the version before the last changes had 0.37 dB (docs/DEEP_REDUCTION.md).
- "With its own tone constants, the same photocell model follows a second set of recordings within 0.31 dB at positions not used for fitting."
- "The third harmonic follows the recorded sweeps of the first unit within about 3 dB."
- "The attenuator and the output amplifier's valve stages are calculated from the published schematic."

## May not be said

- That it is indistinguishable from the hardware, or matches *every* unit. The two recorded units differ clearly in bass and in
  distortion. Their revisions and ages are unknown.
- That SignalTrain is an independent test. It was for models A to D; model E is fitted on a part of it.
- That attack times, recovery beyond about 2 s, or stereo behaviour were measured. They weren't.
- That the photocell was measured, or that the model's traps are the cell's real physics.
- That the amplifier's distortion is calibrated in volts. See below.

## Known gaps, largest first

1. **First 30 ms after sudden onsets:** 1.1 dB RMS on the training recordings, on average 0.5 dB too much reduction.
2. **Heavy compression:** 0.6 dB at position 9, 0.7 dB at 10 (training). Bass is the weakest material, 0.56 dB.
3. **Second harmonic under compression** is 10 to 17 dB too weak from position 6 upwards. The recorded one comes and goes with frequency;
   one asymmetry constant can't follow that.
4. **Third harmonic of deep bass:** below 150 Hz at position 10 up to 7 dB too weak. Model D was closer there.
5. **Unit differences.** The first unit's photocell conducts better under voltage; the second one shows no trace of it. The reference model follows the
   first unit, in bass too.
6. **Falling light.** The panel has to shine five times brighter while its voltage falls than while it rises. Found by fitting; no
   explanation.
7. **R7** has to be about 0.67k where both schematics say 2.7k (docs/CIRCUIT.md).
8. **Amplifier.** Its second harmonic matches the recordings at every level, but only by taking digital full scale as +11.4 dBu, a fitted number.
   Feedback comes out at 14 dB; the manual says about 20. The follower valve is a fixed gain; transformers and coupling capacitors aren't modelled.
9. **Small phase shifts** of the unit aren't modelled. Even without compression they leave a waveform difference of -28 dB.

## Metrics the material can't give

Attack time from an isolated onset; recovery at 3, 5 and 10 s; static curves over a wide level range; intermodulation; hardware
aliasing; stereo. All are *unavailable*, not zero.
