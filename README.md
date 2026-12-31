# Lustre Leveler

Working title. A free, open-source model of a classic American tube optical levelling amplifier, written in C++20.

**There is no plugin yet.** This is the reference model with its tests, fitting tools and documents. A VST3 and CLAP plugin is planned.

- **Gain reduction fitted to recordings of a real unit.** On recordings that weren't used for fitting, the level is within 0.42 dB RMS
  (median 0.15 dB). On a [second, independent dataset](docs/SECOND_UNIT_CHECK.md), with only the dial matched, it is within 0.44 dB.
  [Accuracy and limits](docs/ACCURACY_AND_LIMITS.md) says what that does and doesn't show.
- **Attenuator and output amplifier** calculated from the published schematic.
- **Four photocell models** compared on the same recordings: [Measurements](docs/MEASUREMENTS.md).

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
