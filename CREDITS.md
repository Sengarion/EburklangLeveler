# Credits

## Measurements

The gain-reduction constants were fitted to recordings from:

> **Optical Dynamic Range Compressors (LA-2A, CL 1B)** by Riccardo Simionato and Stefano Fasciani,
> [Kaggle](https://www.kaggle.com/datasets/riccardosimionato/optical-dynamic-range-compressors-la-2a-cl-1b),
> DOI 10.34740/kaggle/dsv/8968089, licensed under [CC BY-SA 4.0](https://creativecommons.org/licenses/by-sa/4.0/).

Only the two recordings of the LA-2A hardware were used. No audio from the dataset is included here. What was taken from it is a set
of fitted numbers, in `Source/dsp/FittedConstants.h` and `tools/fit/params/`. As far as those numbers are an adaptation of the
dataset, they are licensed under the GNU General Public License, version 3, which Creative Commons lists as a
[compatible licence](https://creativecommons.org/compatiblelicenses) for CC BY-SA 4.0, and combined with the rest under section 13 of
that licence. The authors of the dataset do not endorse this project.

The recordings are described in: R. Simionato and S. Fasciani, *Modeling Time-Variant Responses of Optical Compressors with Selective
State Space Models*, [arXiv 2408.12549](https://arxiv.org/abs/2408.12549).

The model was also fitted on a small part of, and checked on:

> **SignalTrain LA2A Dataset 1.1** by Benjamin Colburn and Scott H. Hawley, [Zenodo](https://zenodo.org/records/3824876),
> DOI 10.5281/zenodo.3824876, licensed under [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/).

No audio from it is included. The "u2." constants and the shared ones in `tools/fit/params/e.txt` were fitted with it. Its authors do not
endorse this project.

## Interface

The front is rendered with Blender from `tools/ui/render_ui.py`. It uses no photographs, textures or fonts from elsewhere.

## Libraries

| Library | Used for | Licence |
|---|---|---|
| [JUCE 9](https://juce.com) | Plugin framework and interface | AGPLv3 |
| [VST3 SDK](https://github.com/steinbergmedia/vst3sdk) (in JUCE) | VST3 format | MIT |
| [CLAP](https://github.com/free-audio/clap) and [clap-helpers](https://github.com/free-audio/clap-helpers) | CLAP format | MIT |
| [clap-juce-extensions](https://github.com/free-audio/clap-juce-extensions) | CLAP format for JUCE | MIT |
| [Catch2](https://github.com/catchorg/Catch2) | Tests only | BSL-1.0 |

LA-2A is a trademark of its owner. This project is independent and not endorsed by them.
