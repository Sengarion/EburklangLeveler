# Lustre Leveler

Working title. A free, open-source model of a classic American tube optical levelling amplifier, written in C++20.

**There is no plugin yet.** This is the reference model with its tests, fitting tools and documents. A VST3 and CLAP plugin is planned.

- **Gain reduction fitted to recordings of a real unit.** At dial positions that weren't used for fitting, the level is within 0.30 dB RMS
  (median 0.13 dB); with a few constants of its own a [second unit](docs/DEEP_REDUCTION.md) is matched within 0.21 dB. These
  positions did help to choose between versions, so the numbers are somewhat optimistic.
  [Accuracy and limits](docs/ACCURACY_AND_LIMITS.md) says what that does and doesn't show.
- **Distortion** compared with recorded sweeps, in size and phase: from medium settings up the third harmonic is within about
  4 dB, at heavy settings the second one too.
- **Frequency response** measured from the recordings: without compression the waveform is within -54 dB of the unit's.
- **Attenuator and output amplifier** calculated from the published schematic.
- **Light on the processor:** stereo at 4x oversampling takes about 0.9 % of one core of a recent Mac.
- **Five photocell models** compared on the same recordings: [Measurements](docs/MEASUREMENTS.md).

## Build and test

You need CMake 3.22 or later, Ninja and Clang. The first configure downloads Catch2.

```bash
cmake -S . -B build -G Ninja
```
```bash
cmake --build build
```
```bash
ctest --test-dir build
```

Render a WAV file through the model:

```bash
build/leveler-render in.wav out.wav --peak-reduction 6 --mode compress
```

## Documents

[Circuit](docs/CIRCUIT.md), [photocell model](docs/OPTICAL_MODEL.md), [code structure](docs/ARCHITECTURE.md),
[recordings and how to get them](docs/DATASET_SOURCE.md), [open questions](docs/RESEARCH.md). No recordings are included here.

## Licence

[AGPLv3](LICENSE.md). [Credits](CREDITS.md) for the recordings and libraries.
