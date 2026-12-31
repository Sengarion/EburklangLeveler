// SPDX-FileCopyrightText: 2026 Holtackers
// SPDX-License-Identifier: AGPL-3.0-only

#pragma once

// The whole reference model, one mono channel: input -> attenuator with its light loop -> Gain ->
// output amplifier. Written to be measured, not to be fast. No JUCE in Source/dsp/.

#include "FittedConstants.h"
#include "OutputAmplifier.h"
#include "Oversampler.h"

namespace lustreleveler::dsp
{
struct ReferenceSettings
{
    double peakReduction = 5.0; ///< 0 to 10, the recorded unit's dial positions
    double gainDb = 0.0;        ///< input to output without gain reduction
    Mode mode = Mode::Compress;
    int oversampling = 4;
    bool amplifier = true;      ///< false: a linear amplifier, to look at the light loop alone

    /** What digital full scale means in dBu, for the amplifier only. PROVISIONAL: neither the
        recordings' calibration nor the plugin's is known. */
    double fullScaleDbu = 22.0;
};

/** Sidechain gain for a dial position: between the fitted ones by straight lines in dB. Below 2 it
    carries on downwards from the first two, to nothing at 0. */
inline double sidechainGain(double peakReduction) noexcept
{
    const auto& g = FittedConstants::peakReductionGain;

    if (!(peakReduction > 0.0))
        return 0.0;

    const double at = std::min(peakReduction, 10.0) - 2.0;
    const auto i = static_cast<std::size_t>(std::clamp(std::floor(at), 0.0, 7.0));
    const double inside = g[i] * std::pow(g[i + 1] / g[i], at - static_cast<double>(i));
    return peakReduction < 1.0 ? inside * peakReduction : inside;
}

class ReferenceLeveler
{
public:
    ReferenceLeveler(const ReferenceSettings& newSettings, double sampleRate)
        : settings(newSettings), oversampler(newSettings.oversampling)
    {
        control.prepare(FittedConstants::sidechain(), FittedConstants::cell(),
                        sampleRate * oversampler.getFactor());
        control.setMode(settings.mode, FittedConstants::limitOhms);
        control.setSidechainGain(sidechainGain(settings.peakReduction));

        // The output transformer steps down 5 to 1 (15k to 600, unverified), so this is the volts at
        // the amplifier's output for digital full scale.
        outputVoltsAtFullScale =
            std::sqrt(2.0) * std::sqrt(0.6) * std::pow(10.0, settings.fullScaleDbu / 20.0) * 5.0;
        gain = std::pow(10.0, settings.gainDb / 20.0);
    }

    /** Clears the light loop and the filters. */
    void reset() noexcept
    {
        control.reset();
        oversampler.reset();
    }

    /** One sample, latency() samples late. A sample that isn't a number counts as silence. */
    double process(double x) noexcept
    {
        if (!std::isfinite(x))
            x = 0.0;

        return oversampler.process(x,
                                   [this](double v)
                                   {
                                       lastGain = control.process(v);
                                       return amplify(gain * lastGain * v);
                                   });
    }

    int latency() const noexcept { return oversampler.latency(); }
    double getGainReductionDb() const noexcept { return 20.0 * std::log10(lastGain); }

private:
    /** Its table takes a while to solve and is the same for every instance. */
    static const OutputAmplifier& sharedAmplifier()
    {
        static const OutputAmplifier one;
        return one;
    }

    double amplify(double v) const noexcept
    {
        if (!settings.amplifier)
            return v;

        const double volts = v * outputVoltsAtFullScale;
        return amplifier.process(volts / amplifier.getSmallSignalGain()) / outputVoltsAtFullScale;
    }

    ReferenceSettings settings;
    ControlPath<PhotoconductiveCell<double>> control;
    Oversampler oversampler;
    const OutputAmplifier& amplifier = sharedAmplifier();
    double outputVoltsAtFullScale = 1.0, gain = 1.0, lastGain = 1.0;
};
} // namespace lustreleveler::dsp
