# Accuracy and limits

What may be said about the model, and what may not.

## May be said

- "On recordings of the same unit that weren't used for fitting, the finished plugin's level is within 0.26 dB RMS (median 0.07 dB) above 15 Hz and 0.33 dB in the full band, with nothing
  adjusted." Always with "retrospective": earlier versions had been scored on them (docs/VALIDATION.md).
- "A second unit is followed within 0.26 dB once the dial is matched, and within 0.16 dB with constants of its own." Always with the next line.
- "With nothing matched, the second unit is missed by 4.5 dB; one level for the whole unit, 10.8 dB, accounts for nearly all of it."
- "Without compression the model's waveform is within -54 dB of the recorded unit's, up to 20 kHz."
- "The third harmonic follows the recorded sweeps of the first unit within about 2 dB from Peak Reduction 2 up, the second harmonic within about 4 dB
  from 8 up."
- "The attenuator and the output amplifier's valve stages are calculated from the published schematic."

**What these numbers leave out.** There is no independent test: every recording has played some part in building or scoring the model. The figures by which versions were chosen (0.27 dB for the first unit, 0.19 for the
second, at dial positions left out of the fit) are somewhat optimistic for the same reason. With the dial's gain interpolated from its neighbours the first one is 0.71 dB (everything compared).

## May not be said

- That a dial number on the plugin gives what the same number gives on any hardware unit.
- That it is indistinguishable from the hardware, or matches *every* unit. The two recorded units differ in distortion, in
  how much their slow recovery holds, and a little in treble. Their revisions and ages are unknown.
- That SignalTrain is an independent test. It was for models A to D; model E is fitted on a part of it.
- That the stereo link was measured. It follows from the schematic (docs/CIRCUIT.md).
- That the 25 units are real ones, or that real ones differ by as much. They are design values around the fitted model (docs/ARCHITECTURE.md). All figures of accuracy hold at Tolerance 0.
- That attack times, recovery beyond about 2 s, or stereo behaviour were measured. They weren't.
- That the photocell was measured, or that the model's traps are the cell's real physics.
- That the amplifier's distortion is calibrated in volts. See below.
- That automation is sample-accurate, without adding "as CLAP": VST3 takes one value per block (docs/HOST_TESTS.md).

## Known gaps, largest first

1. **First 30 ms after sudden onsets:** 0.65 dB RMS on the training recordings, on average 0.17 dB too much reduction. Where
   two recordings could be compared (positions 6 and 8), the unit repeated these errors almost exactly, so this is the model's error, not chance. Compress and Limit repeat them too (correlation 0.99).
   There is no bias when the sound was as loud less than 0.4 s before, and 0.7 dB too much reduction after 2 s or more of quieter sound (docs/HYPOTHESES.md).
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
