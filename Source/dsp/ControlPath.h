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
#include "PanelTable.h"

namespace lustreleveler::dsp
{
/** What lies between the sidechain's input and the light, in one set of constants. Panel and
    photocell each have a power law of their own; only their product shows in recordings.

    Settled conductance = scale exp(-steepness / sqrt(v)): the usual law for an electroluminescent
    panel's brightness, steep at first and ever flatter. v is the drive after a soft limit at
    driverLimit, the driver valve's largest swing; the panel sees nothing beyond it.

    The panel also dims at low frequencies (1966 manual, page 4: its light depends on voltage and
    frequency). It lights while the field across it changes, so the light is multiplied by |w / v|,
    where w is v after a first-order high-pass at panelHz: proportional to frequency below
    it, no effect above. This dims the light itself, which no filter in the drive can do. */
template <typename T>
struct SidechainParams
{
    T scale = splat<T>(100.0);
    T steepness = splat<T>(8.0);
    T driverLimit = splat<T>(1.0e6);

    /** Models A to D: |w / v| is taken before the driver's limit instead of after it, the limit's knee
        is softer (squares instead of fourth powers), and the low-pass bends down too early near the
        top of the band, so it depends on the sample rate. Only for repeating their results. */
    bool asInModelsAToD = false;

    /** The driver's room upwards, relative to downwards: a single-ended valve isn't symmetrical. The
        two limits are driverLimit times and divided by the root of this. */
    T asymmetry = splat<T>(1.0);

    /** The light while the panel's voltage falls back towards zero, relative to while it rises. The
        recordings want far more than 1; what in the panel does this is an open question. Only bass
        is affected: far above panelHz the light depends on the voltage alone. */
    T fallingLight = splat<T>(1.0);

    /** The photocell isn't a pure resistor: it conducts better the more voltage lies across it. Its
        conductance u grows by nonOhmic sqrt(u) |v|, v being the voltage across it in units of the
        input's full scale. Read straight from the recordings' waveforms (docs/OPTICAL_MODEL.md). */
    T nonOhmic{};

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
        inverseUpper = 1.0 / (sidechain.driverLimit * squareRoot(sidechain.asymmetry));
        inverseLower = squareRoot(sidechain.asymmetry) / sidechain.driverLimit;
        cell.prepare(cellParams, sampleRate);
        high = onePole<T>(period / sidechain.highpassHz, sampleRate);
        shelf = onePole<T>(period / sidechain.shelfHz, sampleRate);
        low = onePole<T>(period / sidechain.lowpassHz, sampleRate);
        panel = onePole<T>(period / sidechain.panelHz, sampleRate);

        // The low-pass is keep * old + now * in + before * previous in: the analogue one's pole, and
        // its gain at DC and at half the sample rate.
        const T edge = 0.5 * sampleRate / sidechain.lowpassHz;
        const T atEdge = 1.0 / squareRoot(1.0 + edge * edge);
        now = sidechain.asInModelsAToD ? low : 0.5 * (low + (2.0 - low) * atEdge);
        before = low - now;

        shelfIn = sidechain.shelfGain + (1.0 - sidechain.shelfGain) * shelf;
        fromShelf = now * (1.0 - sidechain.shelfGain) * (1.0 - shelf);
        fromInput = now * shelfIn * (1.0 - high);
        fillTables();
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
        conductance = highState = shelfState = lowState = panelState = carried = bending = T{};
    }

    /** One input sample; returns the audio gain relative to no gain reduction. */
    template <typename Input> // a T, or one double for all lanes
    T process(Input x) noexcept
    {
        const T conducting = conductance + bending * magnitude(x);
        const auto nodes = Attenuator::solve<T>(conducting * (1.0 / referenceOhms), between);
        const T v = sidechainGain * nodes.detector * x;
        const T drive = carried + fromInput * v;
        const auto [seen, lightPerVolt] = panelAt(drive);
        const T changing = (1.0 - panel) * (seen - panelState);
        conductance = cell.process(lightPerVolt * magnitude(changing) *
                                   pick(changing * seen > splat<T>(0.0), splat<T>(1.0), sidechain.fallingLight));
        advance(v, drive);
        panelState += panel * (seen - panelState);
        const T gain = nodes.audio * inverseDark;
        bending = sidechain.nonOhmic * squareRoot(conductance) * gain; // the gain moves far slower than x
        return gain;
    }

    /** The conductance this drive voltage would settle at, above the panel's own corner. */
    T settledConductance(T drive) const noexcept { return brightness(drive, headroom(drive)); }

    T getConductance() const noexcept { return conductance; }

    Cell cell;

private:
    /** The fitting tool changes the constants all the time, and models A to D have another limit. */
    static constexpr bool tabulated = !std::is_same_v<T, Lanes>;

    struct AtPanel
    {
        T seen;         ///< the voltage that reaches the panel, in units of the drive
        T lightPerVolt; ///< its light over that voltage
    };

    AtPanel panelAt(T drive) const noexcept
    {
        if constexpr (tabulated)
            if (!sidechain.asInModelsAToD)
            {
                const auto look = [this](double d) { return d > 0.0 ? up.at(d) : down.at(-d); };

                if constexpr (Vector<T>)
                {
                    const auto a = look(drive[0]);
                    const auto b = look(drive[1]);
                    return {drive * T{a.shrink, b.shrink}, T{a.light, b.light}};
                }
                else
                {
                    const auto a = look(drive);
                    return {drive * a.shrink, a.light};
                }
            }

        return panelFormula(drive);
    }

    AtPanel panelFormula(T drive) const noexcept
    {
        const T room = headroom(drive);
        const T seen = sidechain.asInModelsAToD ? drive : drive / room;
        return {seen, brightness(drive, room) / (magnitude(seen) + 1.0e-9)};
    }

    /** Both lanes of a Pair share their constants. */
    void fillTables() noexcept
    {
        if constexpr (tabulated)
        {
            const auto fill = [this](PanelTable& table, double sign)
            {
                table.prepare([&](double d) { return first(panelFormula(splat<T>(sign * d)).seen) / (sign * d); },
                              [&](double d) { return first(panelFormula(splat<T>(sign * d)).lightPerVolt); });
            };
            fill(up, 1.0);
            fill(down, -1.0);
        }
    }

    static double first(T v) noexcept
    {
        if constexpr (Vector<T>)
            return v[0];
        else
            return v;
    }

    /** The soft limit, as what the drive is divided by. */
    T headroom(T drive) const noexcept
    {
        const T ratio = drive * pick(drive > splat<T>(0.0), inverseUpper, inverseLower), square = ratio * ratio;
        return squareRoot(sidechain.asInModelsAToD ? 1.0 + square : squareRoot(1.0 + square * square));
    }

    T brightness(T drive, T room) const noexcept
    {
        return sidechain.scale *
               exponential(-sidechain.steepness * squareRoot(room / (magnitude(drive) + 1.0e-12)));
    }

    /** The filters: high-pass, shelf, low-pass (the drive), then the panel's own. The loop has to
        wait for the drive before it can go on, so all that the next drive will owe to earlier
        samples is added up here in advance, beside the light's own sums. */
    void advance(T v, T drive) noexcept
    {
        highState += high * (v - highState);
        shelfState += shelf * (v - highState - shelfState);
        const T shelved = shelfState + sidechain.shelfGain * (v - highState - shelfState);
        lowState = drive;
        carried = (1.0 - low) * lowState + before * shelved + fromShelf * shelfState -
                  fromInput * highState;
    }

    struct Nothing
    {
    };

    SidechainParams<T> sidechain;
    std::conditional_t<tabulated, PanelTable, Nothing> up, down;
    T between{}, inverseDark = splat<T>(1.0 / Attenuator().darkAudioGain());
    T sidechainGain{}, conductance{}, inverseUpper{}, inverseLower{};
    T high{}, shelf{}, low{}, panel{};
    T now{}, before{}, shelfIn{}, fromShelf{}, fromInput{};
    T highState{}, shelfState{}, lowState{}, panelState{}, carried{}, bending{};
};
} // namespace lustreleveler::dsp
