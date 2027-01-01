// SPDX-FileCopyrightText: 2026 Holtackers
// SPDX-License-Identifier: AGPL-3.0-only

#pragma once

// The whole reference model: input -> attenuator with its light loop -> Gain -> output amplifier
// -> the unit's own frequency response.
// T is double for one channel, or Pair for two that share the settings but not the light: two units
// side by side, for hardly more work than one; setUnits() gives each its own small differences. No JUCE in Source/dsp/.

#include "FittedConstants.h"
#include "OutputAmplifier.h"
#include "OutputResponse.h"
#include "Oversampler.h"
#include "UnitVariations.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <limits>

namespace eburklangleveler::dsp
{
struct ReferenceSettings
{
    double peakReduction = 5.0; ///< 0 to 10, the recorded unit's dial positions
    double gainDb = 0.0;        ///< input to output without gain reduction
    Mode mode = Mode::Compress;
    int oversampling = 4;
    bool linked = false;        ///< two channels only: see ControlPath::setLink()
    bool response = true;       ///< false: flat without gain reduction
    bool amplifier = true;      ///< false: a linear amplifier, to look at the light loop alone

    /** What digital full scale means in dBu, for the amplifier only. A fit: with this value the
        amplifier's second harmonic is the recorded unit's, at every level and with the right sign.
        The recordings' real calibration isn't stated, and an amplifier that distorts less at a
        higher level would look the same. */
    double fullScaleDbu = 11.4;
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

// alignas: Microsoft's library declares std::array and std::optional under #pragma pack(8), which otherwise
// leaves a model inside them 8-byte aligned, while the code reads 16 aligned bytes.
template <typename T>
class alignas(T) ReferenceLevelerOf
{
public:
    ReferenceLevelerOf(const ReferenceSettings& newSettings, double sampleRate)
        : settings(newSettings), oversampler(newSettings.oversampling)
    {
        control.prepare(FittedConstants::sidechain<T>(), FittedConstants::cell<T>(),
                        sampleRate * oversampler.getFactor());
        control.setMode(settings.mode, splat<T>(FittedConstants::limitOhms));
        control.setSidechainGain(splat<T>(sidechainGain(settings.peakReduction)));

        control.setLink(settings.linked ? 1.0 : 0.0);

        // The output transformer steps down 5 to 1 (15k to 600, unverified), so this is the volts at
        // the amplifier's output for digital full scale.
        outputVoltsAtFullScale =
            std::sqrt(2.0) * std::sqrt(0.6) * std::pow(10.0, settings.fullScaleDbu / 20.0) * 5.0;
        amplifierIn = splat<T>(outputVoltsAtFullScale / amplifier.getSmallSignalGain());
        amplifierOut = splat<T>(1.0 / outputVoltsAtFullScale);
        limitOhms = settings.mode == Mode::Limit ? FittedConstants::limitOhms : 0.0;
        gain = std::pow(10.0, settings.gainDb / 20.0);
        response.prepare(FittedConstants::output(), sampleRate * oversampler.getFactor());
    }

    /** For moving controls, at any sample: the sidechain's gain (sidechainGain() of a dial position), the
        audio gain, the stereo link (0 to 1), and the resistance that makes Limit (0: Compress, FittedConstants::limitOhms: Limit). */
    void setSidechainGain(double newGain) noexcept { control.setSidechainGain(splat<T>(newGain)); }
    void setGain(double newGain) noexcept { gain = newGain; }
    void setLink(double amount) noexcept { control.setLink(amount); }
    void setLimitResistance(double ohms) noexcept
    {
        limitOhms = ohms;
        control.setLimitResistance(ohms * limitFactor);
    }

    /** Which units the two channels are (one channel: `first`). Without this both are the fitted model. */
    void setUnits(const UnitCharacter& first, const UnitCharacter& second) noexcept
    {
        const auto lanes = [&](double UnitCharacter::*value)
        {
            if constexpr (Vector<T>)
                return T{first.*value, second.*value};
            else
                return first.*value;
        };
        control.setUnit(lanes(&UnitCharacter::lightSensitivity), lanes(&UnitCharacter::cellBend),
                        lanes(&UnitCharacter::cellTime), lanes(&UnitCharacter::onset), lanes(&UnitCharacter::trapDensity));
        limitFactor = lanes(&UnitCharacter::limitOhms);
        setLimitResistance(limitOhms);
        const T drive = lanes(&UnitCharacter::tubeDrive);
        amplifierIn = outputVoltsAtFullScale / amplifier.getSmallSignalGain() * drive;
        amplifierOut = 1.0 / outputVoltsAtFullScale / drive;
    }

    /** Goes on with another one's gain reduction, whatever its oversampling. The filters start from rest. */
    void copyEnvelope(const ReferenceLevelerOf& other) noexcept
    {
        reset();
        control.copyEnvelope(other.control);
        lastGain = other.lastGain;
    }

    /** The same for a model that is already running on the same sound: only the photocell is taken over. */
    void copyPhotocell(const ReferenceLevelerOf& other) noexcept
    {
        control.copyPhotocell(other.control);
        lastGain = other.lastGain;
    }

    /** Clears the light loop and the filters. */
    void reset() noexcept
    {
        control.reset();
        oversampler.reset();
        response.reset();
        lastGain = splat<T>(1.0);
    }

    /** One sample, latency() samples late. A sample that isn't a number counts as silence, and nothing
        is louder than 60 dB above full scale: far more would overflow inside. */
    T process(T x) noexcept
    {
        return process(x, [](T, T, T) {});
    }

    /** The same, watched: at the higher rate, watch(the signal with the audio gain but before the gain reduction, the
        attenuator's gain, the output). It changes nothing (Analysis.h). */
    template <typename Watch>
    T process(T x, Watch&& watch) noexcept
    {
        x = pick(magnitude(x) <= splat<T>(std::numeric_limits<double>::max()), x, T{});
        x = larger(smaller(x, splat<T>(loudest)), splat<T>(-loudest));

        return oversampler.process(x,
                                   [this, &watch](T v)
                                   {
                                       const T before = v;
                                       lastGain = control.process(v);
                                       v = amplify(gain * lastGain * v);
                                       v = settings.response ? response.process(v, lastGain) : v;
                                       watch(gain * before, lastGain, v);
                                       return v;
                                   });
    }

    int latency() const noexcept { return oversampler.latency(); }

    /** The attenuator's gain at the last sample, 1 without reduction. */
    T getGain() const noexcept { return lastGain; }

    double getGainReductionDb(int channel = 0) const noexcept
    {
        if constexpr (Vector<T>)
            return 20.0 * std::log10(lastGain[channel]);
        else
            return 20.0 * std::log10(lastGain + 0.0 * channel);
    }

private:
    static constexpr double loudest = 1000.0;

    /** Its table takes a while to solve and is the same for every instance. */
    static const OutputAmplifier& sharedAmplifier()
    {
        static const OutputAmplifier one;
        return one;
    }

    T amplify(T v) const noexcept
    {
        if (!settings.amplifier)
            return v;

        if constexpr (Vector<T>)
        {
            for (std::size_t k = 0; k < sizeof(T) / sizeof(double); ++k)
                v[k] = amplifier.process(v[k] * amplifierIn[k]) * amplifierOut[k];

            return v;
        }
        else
            return amplifier.process(v * amplifierIn) * amplifierOut;
    }

    ReferenceSettings settings;
    ControlPath<FittedConstants::Cell<T>, T> control;
    Oversampler<T> oversampler;
    const OutputAmplifier& amplifier = sharedAmplifier();
    OutputResponse<T> response;
    double outputVoltsAtFullScale = 1.0, gain = 1.0, limitOhms = 0.0;
    T amplifierIn{}, amplifierOut{}, limitFactor = splat<T>(1.0);
    T lastGain = splat<T>(1.0);
};

using ReferenceLeveler = ReferenceLevelerOf<double>;
using StereoReferenceLeveler = ReferenceLevelerOf<Pair>;
} // namespace eburklangleveler::dsp
