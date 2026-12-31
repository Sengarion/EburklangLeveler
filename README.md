# Lustre Leveler

A free, open-source optical levelling amplifier for macOS, Windows and Linux (VST3 and CLAP), modelled on a classic American tube unit.

**[Download](https://github.com/Sengarion/LustreLeveler/releases)** for macOS, Windows and Linux.

**This is an early version.** It passes its tests, but nobody has used it in real projects yet, and its sound may still change between
versions. Reports are welcome under Issues.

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

## Requirements

- **macOS:** 12 or later, Apple Silicon or Intel
- **Windows:** 64-bit Windows 10 or later
- **Linux:** x86-64 with glibc 2.35 or later, as in Ubuntu 22.04
- A host that loads VST3 or CLAP plugins

It is developed on an Apple Silicon Mac. The Windows and Linux versions are built and tested automatically only.

The Mac plugins are signed ad hoc, not notarized by Apple, so macOS may block a downloaded copy until you allow it in System Settings >
Privacy & Security. INSTALL.txt in the download explains the steps.

## Controls

Peak Reduction, Gain, Compress or Limit, stereo (linked or separate), meter (gain reduction or output) and oversampling (2x, 4x, 8x). A stereo
track runs through two units, linked as the original's schematic shows it. Turn up Peak Reduction until the meter moves, then set the level with Gain.

## Build and test

You need CMake 3.22 or later, Ninja and Clang (macOS: Xcode; Windows: Visual Studio with clang-cl). The first configure downloads Catch2.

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
On Windows, configure in an x64 developer prompt and add `-DCMAKE_C_COMPILER=clang-cl -DCMAKE_CXX_COMPILER=clang-cl`. On Linux, add
`-DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++`, after installing the packages listed in
[.github/workflows/build.yml](.github/workflows/build.yml). The Windows and Linux tests need these options too.

## Documents

[Circuit](docs/CIRCUIT.md), [photocell model](docs/OPTICAL_MODEL.md), [code structure](docs/ARCHITECTURE.md),
[recordings and how to get them](docs/DATASET_SOURCE.md), [open questions](docs/RESEARCH.md). No recordings are included here.

## Licence

[AGPLv3](LICENSE.md). [Credits](CREDITS.md) for the recordings and libraries, and the [licences of the libraries](THIRD_PARTY_NOTICES.md).

This is an independent project, not affiliated with or endorsed by any maker of audio equipment or plugins. VST is a registered trademark of
Steinberg Media Technologies GmbH.
