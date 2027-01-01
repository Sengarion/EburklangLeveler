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

#include <algorithm>
#include <array>
#include <cstddef>
#include <numbers>

namespace eburklangleveler::dsp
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

    /** How suddenly the limit sets in: v / (1 + |v / limit|^knee)^(1 / knee). */
    T driverKnee = splat<T>(4.0);

    /** How fast the field moves charge through the phosphor, per second. 0: no charge moves. */
    T chargeRate{};

    /** Models A to D: no charge; the light is multiplied by |w / v|, where v is the drive and w is v
        after a first-order high-pass at panelHz. The knee is fixed at 2, and the low-pass bends down too
        early near the top of the band, so it depends on the sample rate. Only for repeating their
        results. */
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

    /** The first sidechain valve holds its own gain back through its cathode resistor R31, and C8 across it
        ends that for treble. So the drive rises by this factor above cathodeHz, which is the schematic's
        1 / (2 pi 1k 0.03 uF). Left free, the recordings gave 5175 Hz. 1: no lift. */
    T cathodeLift = splat<T>(1.0);
    static constexpr double cathodeHz = 5305.16;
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
        fittedScale = sidechain.scale;
        fittedBend = sidechain.nonOhmic;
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

        // A first-order shelf, exact at DC, at cathodeHz and far above it.
        const double k = std::tan(std::numbers::pi * std::min(sidechain.cathodeHz / sampleRate, 0.45));
        liftNow = (sidechain.cathodeLift + k) / (1.0 + k);
        liftBefore = (k - sidechain.cathodeLift) / (1.0 + k);
        liftKept = splat<T>((1.0 - k) / (1.0 + k));

        shelfIn = sidechain.shelfGain + (1.0 - sidechain.shelfGain) * shelf;
        fromShelf = now * (1.0 - sidechain.shelfGain) * (1.0 - shelf);
        fromInput = now * shelfIn * (1.0 - high);
        fromTap = fromInput * liftNow;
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
        network.prepare(ohms);
        inverseDark = 1.0 / network.solve(T{}).audio;
    }

    /** Drive units per unit of input at the transformer's secondary: Peak Reduction. */
    void setSidechainGain(T gain) noexcept { sidechainGain = gain; }

    /** Stereo link, a Pair only: 1 joins the two channels as the original's terminal 6 does (schematic,
        1966). It ties both units together behind their first sidechain valve, so both drivers and
        both panels get the mean of the two signals: not the louder one, and nothing where they cancel. 0
        leaves them apart; in between, a switch can move without a click.
        The model's filters and gain are linear up to the driver's limit, so taking the mean in front of
        them is the same thing. The two valves' own output resistances are taken as equal. */
    void setLink(double amount) noexcept { link = 0.5 * amount; }

    /** For a unit of its own (UnitVariations.h), at any sample: factors on the light's effect, on the photocell's bend and
        on its time, onset and traps. A lane each. */
    void setUnit(T lightSensitivity, T cellBend, T cellTime, T onset, T trapDensity) noexcept
    {
        sidechain.scale = fittedScale * lightSensitivity;
        sidechain.nonOhmic = fittedBend * cellBend;
        cell.setUnit(cellTime, onset, trapDensity);
    }

    /** For cells with a deep trap: as after minutes of music instead of minutes of darkness. */
    void fillDeepTrap() noexcept
        requires requires(Cell& c) { c.fillDeepTrap(); }
    {
        cell.fillDeepTrap();
    }

    void reset() noexcept
    {
        cell.reset();
        conductance = highState = shelfState = lowState = panelState = charge = carried = bending = lifted = T{};
    }

    /** One input sample; returns the audio gain relative to no gain reduction. */
    template <typename Input> // a T, or one double for all lanes
    T process(Input x) noexcept
    {
        const T conducting = conductance + bending * magnitude(x);
        const auto nodes = network.solve(conducting);
        T v = (sidechainGain * x) * nodes.detector;

        if constexpr (std::is_same_v<T, Pair>)
            v += link * (swapped(v) - v);

        const T drive = carried + fromTap * v;
        const T gain = nodes.audio * inverseDark;
        // From the conductance of the sample before, so that the loop doesn't wait for the cube root:
        // it moves far slower than x, and the distance to the exact solution stays the same.
        bending = sidechain.nonOhmic * look(cubeRoot, conductance) * gain;
        conductance = cell.process(sidechain.asInModelsAToD ? lightInModelsAToD(drive) : light(drive));
        advance(v, drive);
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

    /** Only the photocell's state, for a path that has been running on the same sound: its filters and its
        panel, which swing with the sound itself, keep their own. */
    void copyPhotocell(const ControlPath& other) noexcept
    {
        cell.copyState(other.cell);
        conductance = other.conductance;
        bending = other.bending;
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
            return meanCurrent(magnitude(field), pick(field > splat<T>(0.0), sidechain.asymmetry, 1.0 / sidechain.asymmetry));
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
        const T ratio = magnitude(drive * inverseLimit) + 1.0e-12; // the logarithm wants more than 0
        const T over = exponential(sidechain.driverKnee * naturalLog(ratio));
        return drive * exponential(-naturalLog(1.0 + over) / sidechain.driverKnee);
    }

    T luminescenceFormula(T field) const noexcept
    {
        return exponential(-sidechain.steepness * squareRoot(1.0 / (field + 1.0e-12)));
    }

    /** The current averaged over one sample, for a field of this size at its start. The charge that moves
        lowers the field, df/dt = -K g(f), and near f the law is an exponential of slope s, which gives
        ln(1 + s K g t) / (s K t). Without it the light would be a few percent too bright at 48 kHz. */
    T meanCurrent(T field, T side) const noexcept
    {
        const T inverse = 1.0 / (field + 1.0e-12), root = squareRoot(inverse);
        const T current = exponential(-sidechain.steepness * root) * side;
        const T fall = 0.5 * sidechain.steepness * root * inverse * chargeStep * current;
        return current * pick(fall > splat<T>(1.0e-6), naturalLog(1.0 + fall) / (fall + 1.0e-30), 1.0 - 0.5 * fall);
    }

    /** Both lanes of a Pair share the constants in here; what setUnit() changes isn't among them. */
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
            for (const bool up : {true, false})
            {
                const T side = up ? sidechain.asymmetry : 1.0 / sidechain.asymmetry;
                const double foot = first(meanCurrent(splat<T>(PanelTable<>::least), side));
                glow[up ? 0 : 1].prepare([&](double d) { return first(meanCurrent(splat<T>(d), side)) - foot; });
            }
        }
    }

    /** The filters: cathode lift, high-pass, shelf, low-pass (the drive). The loop has to
        wait for the drive before it can go on, so all that the next drive will owe to earlier
        samples is added up here in advance, beside the light's own sums. */
    void advance(T tap, T drive) noexcept
    {
        const T v = lifted + liftNow * tap;
        lifted = liftBefore * tap + liftKept * v;
        highState += high * (v - highState);
        shelfState += shelf * (v - highState - shelfState);
        const T shelved = shelfState + sidechain.shelfGain * (v - highState - shelfState);
        lowState = drive;
        carried = (1.0 - low) * lowState + before * shelved + fromShelf * shelfState +
                  fromInput * (lifted - highState);
    }

    struct Nothing
    {
    };

    SidechainParams<T> sidechain;
    T fittedScale{}, fittedBend{}; ///< what setUnit() starts from
    using Table = std::conditional_t<tabulated, PanelTable<>, Nothing>;
    PanelTable<-30, 10> cubeRoot; ///< of a conductance
    Table limit;
    std::array<Table, 2> glow; ///< field up, field down
    Attenuator::Prepared<T> network{referenceOhms};
    T inverseDark = splat<T>(1.0 / Attenuator().darkAudioGain());
    double link = 0.0;
    T sidechainGain{}, conductance{}, inverseLimit{};
    T high{}, shelf{}, low{}, panel{};
    T now{}, before{}, shelfIn{}, fromShelf{}, fromInput{}, fromTap{};
    T liftNow = splat<T>(1.0), liftBefore{}, liftKept{}, lifted{};
    T highState{}, shelfState{}, lowState{}, panelState{}, carried{}, bending{};
    T chargeStep{}, chargeKept{}, charge{};
};
} // namespace eburklangleveler::dsp
