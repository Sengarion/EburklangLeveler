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

    Light = scale exp(-steepness / sqrt(f)): the usual law for an electroluminescent panel, steep at
    first and ever flatter. It is given as the conductance it would settle at. f is the field inside
    the phosphor: the voltage across the panel less the charge that has already moved. The voltage is
    the drive after a soft limit at driverLimit, the driver valve's largest swing.

    The light is the current of that charge, so the charge grows by chargeRate exp(-steepness / sqrt(f))
    per second (times asymmetry, below). It holds the field back within one half wave and adds to it in the next, when the
    voltage has turned. From this follow, without constants of their own:
    - bass makes less light than treble, as the 1966 manual says (page 4): once the charge has caught
      up with the voltage the panel goes dark until the voltage changes;
    - the first half wave after a pause makes about half the light of the ones after it;
    - the panel also lights while its voltage falls back. */
template <typename T>
struct SidechainParams
{
    T scale = splat<T>(100.0);
    T steepness = splat<T>(8.0);
    T driverLimit = splat<T>(1.0e6);

    /** How fast the field moves charge through the phosphor, per second. 0: no charge moves. */
    T chargeRate{};

    /** Models A to D: no charge; the light is multiplied by |w / v|, where v is the drive and w is v
        after a first-order high-pass at panelHz. The limit's knee is softer (squares instead of fourth
        powers), and the low-pass bends down too early near the top of the band, so it depends on the
        sample rate. Only for repeating their results. */
    bool asInModelsAToD = false;

    /** The field's current is this many times larger one way and as many times smaller the other way:
        the phosphor's two sides aren't alike. Light and charge both follow. */
    T asymmetry = splat<T>(1.0);

    /** The photocell isn't a pure resistor: it conducts better the more voltage lies across it. Its
        conductance u grows by nonOhmic cbrt(u) |v|, v being the voltage across it in units of the
        input's full scale. Read straight from the recordings' waveforms (docs/OPTICAL_MODEL.md). */
    T nonOhmic{};

    /** Frequency response, first-order sections; the defaults are flat. */
    T highpassHz = splat<T>(1.0e-3);
    T shelfHz = splat<T>(1000.0);
    T shelfGain = splat<T>(1.0); ///< above shelfHz, relative to below
    T lowpassHz = splat<T>(1.0e6);
    T panelHz = splat<T>(1.0e-3); ///< models A to D only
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
        chargeStep = sidechain.chargeRate / sampleRate;
        chargeKept = splat<T>(1.0 - onePole(chargeSeconds, sampleRate));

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
        setLimitResistance(mode == Mode::Limit ? limitOhms : T{});
    }

    /** The resistance between the two dials: 0 in Compress, R7 in Limit. Anything between lets a
        switch move without a click. */
    void setLimitResistance(T ohms) noexcept
    {
        between = ohms;
        inverseDark = 1.0 / Attenuator::solve<T>(T{}, between).audio;
    }

    /** Drive units per unit of input at the transformer's secondary: Peak Reduction. */
    void setSidechainGain(T gain) noexcept { sidechainGain = gain; }

    void reset() noexcept
    {
        cell.reset();
        conductance = highState = shelfState = lowState = panelState = charge = carried = bending = T{};
    }

    /** One input sample; returns the audio gain relative to no gain reduction. */
    template <typename Input> // a T, or one double for all lanes
    T process(Input x) noexcept
    {
        const T conducting = conductance + bending * magnitude(x);
        const auto nodes = Attenuator::solve<T>(conducting * (1.0 / referenceOhms), between);
        const T v = sidechainGain * nodes.detector * x;
        const T drive = carried + fromInput * v;
        conductance = cell.process(sidechain.asInModelsAToD ? lightInModelsAToD(drive) : light(drive));
        advance(v, drive);
        const T gain = nodes.audio * inverseDark;
        bending = sidechain.nonOhmic * look(cubeRoot, conductance) * gain; // the gain moves far slower than x
        return gain;
    }

    T getConductance() const noexcept { return conductance; }

    /** Goes on with another path's light, photocell and panel, whatever that one's sample rate. The
        filters start from rest. */
    void copyEnvelope(const ControlPath& other) noexcept
    {
        reset();
        cell.copyState(other.cell);
        conductance = other.conductance;
        bending = other.bending;
        charge = other.charge;
    }

    Cell cell;

private:
    /** Charge that no field moves any more leaks away. Set, not fitted: anything above a second does. */
    static constexpr double chargeSeconds = 3.0;

    /** The fitting tool changes the constants all the time. */
    static constexpr bool tabulated = !std::is_same_v<T, Lanes>;

    /** The panel's light for this drive; moves the charge. */
    T light(T drive) noexcept
    {
        const T field = limited(drive) - charge, size = magnitude(field);
        const T current = luminescence(field);
        const T moved = smaller(chargeStep * current, 0.5 * size); // never past the voltage
        charge = chargeKept * charge + pick(field > splat<T>(0.0), moved, -moved);
        return sidechain.scale * current;
    }

    T lightInModelsAToD(T drive) noexcept
    {
        const T ratio = drive * inverseLimit, room = squareRoot(1.0 + ratio * ratio);
        const T changing = (1.0 - panel) * (drive - panelState);
        panelState += panel * (drive - panelState);
        return sidechain.scale * luminescenceFormula(magnitude(drive) / room) * magnitude(changing) / (magnitude(drive) + 1.0e-9);
    }

    /** The drive after the valve's soft limit: the voltage that reaches the panel. */
    T limited(T drive) const noexcept
    {
        if constexpr (!tabulated)
            return limitedFormula(drive);
        else
            return drive * look(limit, drive);
    }

    /** The table at every lane of x. */
    template <typename Table>
    static T look(const Table& table, T x) noexcept
    {
        if constexpr (std::is_same_v<T, Lanes>)
        {
            T y{};

            for (std::size_t i = 0; i < sizeof(T) / sizeof(double); ++i)
                y[i] = table.at(x[i]);

            return y;
        }
        else if constexpr (Vector<T>)
            return T{table.at(x[0]), table.at(x[1])};
        else
            return table.at(x);
    }

    T luminescence(T field) const noexcept
    {
        if constexpr (!tabulated)
            return luminescenceFormula(magnitude(field)) *
                   pick(field > splat<T>(0.0), sidechain.asymmetry, 1.0 / sidechain.asymmetry);
        else
        {
            // Without a branch: the sign changes too often to be guessed.
            const auto bright = [this](double f) { return glow[std::signbit(f) ? 1 : 0].at(f); };

            if constexpr (Vector<T>)
                return T{bright(field[0]), bright(field[1])};
            else
                return bright(field);
        }
    }

    T limitedFormula(T drive) const noexcept
    {
        const T ratio = drive * inverseLimit, square = ratio * ratio;
        return drive / squareRoot(squareRoot(1.0 + square * square));
    }

    T luminescenceFormula(T field) const noexcept
    {
        return exponential(-sidechain.steepness * squareRoot(1.0 / (field + 1.0e-12)));
    }

    /** Both lanes of a Pair share their constants. */
    void fillTables() noexcept
    {
        cubeRoot.prepare([](double u) { return std::cbrt(u) - std::cbrt(powerOfTwo(-30)); }); // 0 at 0

        if constexpr (tabulated)
        {
            const auto first = [](T v)
            {
                if constexpr (Vector<T>)
                    return v[0];
                else
                    return v;
            };
            limit.prepare([&](double d) { return first(limitedFormula(splat<T>(d))) / d; });
            // Less the 1e-20 or so at the table's foot, so that silence is really dark.
            const double foot = first(luminescenceFormula(splat<T>(PanelTable<>::least)));
            const double more = first(sidechain.asymmetry);
            glow[0].prepare([&](double d) { return (first(luminescenceFormula(splat<T>(d))) - foot) * more; });
            glow[1].prepare([&](double d) { return (first(luminescenceFormula(splat<T>(d))) - foot) / more; });
        }
    }

    /** The filters: high-pass, shelf, low-pass (the drive). The loop has to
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
    using Table = std::conditional_t<tabulated, PanelTable<>, Nothing>;
    PanelTable<-30, 10> cubeRoot; ///< of a conductance
    Table limit;
    std::array<Table, 2> glow; ///< field up, field down
    T between{}, inverseDark = splat<T>(1.0 / Attenuator().darkAudioGain());
    T sidechainGain{}, conductance{}, inverseLimit{};
    T high{}, shelf{}, low{}, panel{};
    T now{}, before{}, shelfIn{}, fromShelf{}, fromInput{};
    T highState{}, shelfState{}, lowState{}, panelState{}, carried{}, bending{};
    T chargeStep{}, chargeKept{}, charge{};
};
} // namespace lustreleveler::dsp
