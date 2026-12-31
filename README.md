# Lustre Leveler

Working title. A free, open-source model of a classic American tube optical levelling amplifier, written in C++20.

**Early days:** the reference model with its tests, fitting tools and documents, and a first version of the plugin (VST3 and CLAP) that you build
yourself. Its name and IDs may still change, so don't use it in sessions you want to keep.

- **Gain reduction fitted to recordings of a real unit.** At dial positions that weren't used for fitting, the level is within 0.27 dB RMS
  (median 0.12 dB); with a few constants of its own a [second unit](docs/DEEP_REDUCTION.md) is matched within 0.20 dB. These
  positions did help to choose between versions, so the numbers are somewhat optimistic.
  [Accuracy and limits](docs/ACCURACY_AND_LIMITS.md) says what that does and doesn't show.
- **Distortion** compared with recorded sweeps, in size and phase: the third harmonic is within about 2 dB, the second one
  within about 4 dB at heavy settings.
- **Frequency response** measured from the recordings: without compression the waveform is within -54 dB of the unit's.
- **Attenuator and output amplifier** calculated from the published schematic.
- **Light on the processor:** stereo at 4x oversampling takes less than 1 % of one core of a recent Mac.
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

### The plugin

```bash
cmake -S . -B build-plugin -G Ninja -DLUSTRELEVELER_BUILD_PLUGIN=ON
```
```bash
cmake --build build-plugin
```

This also downloads JUCE and the CLAP wrapper. The plugins end up in `build-plugin/LustreLeveler_artefacts/Release`; nothing is installed.
Controls: Peak Reduction, Gain, Compress or Limit, stereo (linked or separate), meter (gain reduction or output) and oversampling (2x, 4x, 8x). A stereo track
runs through two units, linked as the original's schematic shows it. It has been built and tested on macOS only.

## Documents

[Circuit](docs/CIRCUIT.md), [photocell model](docs/OPTICAL_MODEL.md), [code structure](docs/ARCHITECTURE.md),
[recordings and how to get them](docs/DATASET_SOURCE.md), [open questions](docs/RESEARCH.md). No recordings are included here.

## Licence

[AGPLv3](LICENSE.md). [Credits](CREDITS.md) for the recordings and libraries.
