// SPDX-FileCopyrightText: 2026 Holtackers
// SPDX-License-Identifier: AGPL-3.0-only

#pragma once

// The gain-reduction loop: attenuator -> sidechain amplifier -> electroluminescent panel ->
// photocell -> attenuator. No JUCE in Source/dsp/.
//
// The panel runs straight from the audio (1966 manual, page 4: no rectifier and no filter), so it
// flashes on both halves of every cycle and the photocell does all the smoothing. Peak Reduction is
// the sidechain's gain, not a threshold. The loop is closed with one sample of delay at the
// processing rate; the photocell is far slower than that.

#include "Attenuator.h"
#include "OpticalCell.h"

namespace lustreleveler::dsp
{
/** What lies between the sidechain's input and the light, in one set of constants. Panel and
    photocell each have a power law of their own; only their product shows in recordings.

    Settled conductance = scale exp(-steepness / sqrt(v)): the usual law for an electroluminescent
    panel's brightness, steep at first and ever flatter. v is the drive after a soft limit at
    driverLimit, the driver valve's largest swing.

    The panel also dims at low frequencies (1966 manual, page 4: its light depends on voltage and
    frequency). It lights while the field across it changes, so the light is multiplied by |w / v|,
    where w is the drive after a first-order high-pass at panelHz: proportional to frequency below
    it, no effect above. This dims the light itself, which no filter in the drive can do. */
template <typename T>
struct SidechainParams
{
    T scale = splat<T>(100.0);
    T steepness = splat<T>(8.0);
    T driverLimit = splat<T>(1.0e6);

    /** Frequency response, first-order sections; the defaults are flat. */
    T highpassHz = splat<T>(1.0e-3);
    T shelfHz = splat<T>(1000.0);
    T shelfGain = splat<T>(1.0); ///< above shelfHz, relative to below
    T lowpassHz = splat<T>(1.0e6);
    T panelHz = splat<T>(1.0e-3); ///< the default is no frequency dependence
};

template <typename Cell, typename T = double>
class ControlPath
{
public:
    void prepare(const SidechainParams<T>& newSidechain, const typename Cell::Params& cellParams,
                 double sampleRate) noexcept
    {
        constexpr double period = 0.5 / std::numbers::pi;
        sidechain = newSidechain;
        inverseLimit = 1.0 / sidechain.driverLimit;
        cell.prepare(cellParams, sampleRate);
        high = onePole<T>(period / sidechain.highpassHz, sampleRate);
        shelf = onePole<T>(period / sidechain.shelfHz, sampleRate);
        low = onePole<T>(period / sidechain.lowpassHz, sampleRate);
        panel = onePole<T>(period / sidechain.panelHz, sampleRate);
        reset();
    }

    /** limitOhms is R7: the schematic's value unless the recorded unit's own is being fitted. */
    void setMode(Mode mode, T limitOhms = splat<T>(AttenuatorConstants::limitOhms)) noexcept
    {
        between = mode == Mode::Limit ? limitOhms : T{};
        inverseDark = 1.0 / Attenuator::solve<T>(T{}, between).audio;
    }

    /** Drive units per unit of input at the transformer's secondary: Peak Reduction. */
    void setSidechainGain(T gain) noexcept { sidechainGain = gain; }

    void reset() noexcept
    {
        cell.reset();
        conductance = highState = shelfState = lowState = panelState = T{};
    }

    /** One input sample; returns the audio gain relative to no gain reduction. */
    T process(double x) noexcept
    {
        const auto nodes = Attenuator::solve<T>(conductance * (1.0 / referenceOhms), between);
        const T drive = filter(sidechainGain * nodes.detector * x);
        panelState += panel * (drive - panelState);
        const T dimming = magnitude(drive - panelState) / (magnitude(drive) + 1.0e-9);
        conductance = cell.process(settledConductance(drive) * dimming);
        return nodes.audio * inverseDark;
    }

    /** The conductance this drive voltage would settle at, above the panel's own corner. */
    T settledConductance(T drive) const noexcept
    {
        const T ratio = drive * inverseLimit;
        const T v = magnitude(drive) / squareRoot(1.0 + ratio * ratio);
        return sidechain.scale *
               exponential(-sidechain.steepness / squareRoot(v + 1.0e-12));
    }

    T getConductance() const noexcept { return conductance; }

    Cell cell;

private:
    T filter(T v) noexcept
    {
        highState += high * (v - highState);
        v -= highState;
        shelfState += shelf * (v - shelfState);
        v = shelfState + sidechain.shelfGain * (v - shelfState);
        lowState += low * (v - lowState);
        return lowState;
    }

    SidechainParams<T> sidechain;
    T between{}, inverseDark = splat<T>(1.0 / Attenuator().darkAudioGain());
    T sidechainGain{}, conductance{}, inverseLimit{};
    T high{}, shelf{}, low{}, panel{};
    T highState{}, shelfState{}, lowState{}, panelState{};
};
} // namespace lustreleveler::dsp
