// SPDX-FileCopyrightText: 2026 Holtackers
// SPDX-License-Identifier: AGPL-3.0-only

#pragma once

// The gain-reduction network between the input transformer and the Gain control, from the 1966
// schematic (docs/CIRCUIT.md). No JUCE in Source/dsp/.
//
//      x -- R6 68k --+-- R7 2.7k --+-- to the Gain control and the amplifier (node B)
//                    |             |
//           sidechain input     photocell (conductance g) || Gain control 100k, to ground
//          (R2 100k, to ground)
//              (node A)
//
// The sidechain hears node A, so it hears the gain reduction it causes: feedback. With R7 in the
// circuit node A can't fall below about R7's share of x, so at deep gain reduction part of the
// input reaches the sidechain unattenuated and the curve flattens: Limit. With R7 bypassed nodes A
// and B are the same point, pure feedback: Compress.

#include "Lanes.h"

namespace eburklangleveler::dsp
{
enum class Mode
{
    Compress,
    Limit
};

struct AttenuatorConstants
{
    static constexpr double seriesOhms = 68.0e3;        ///< R6
    static constexpr double limitOhms = 2.7e3;          ///< R7, in circuit in Limit only
    static constexpr double gainControlOhms = 100.0e3;  ///< R1, across the photocell
    static constexpr double peakReductionOhms = 100.0e3; ///< R2, the sidechain's input
};

/** The network for one mode. Both node voltages are relative to the transformer's x. */
class Attenuator
{
public:
    template <typename T>
    struct Nodes
    {
        T audio;    ///< node B / x
        T detector; ///< node A / x
    };

    explicit Attenuator(Mode mode = Mode::Compress) noexcept
        : between(mode == Mode::Limit ? AttenuatorConstants::limitOhms : 0.0)
    {
        darkAudio = nodes<double>(0.0).audio;
    }

    /** Kirchhoff's current law at both nodes, for a cell conductance in siemens. */
    template <typename T>
    Nodes<T> nodes(T cellSiemens) const noexcept
    {
        return solve<T>(cellSiemens, splat<T>(between));
    }

    /** The same for any resistance between the two nodes (the fitting tool varies R7). */
    template <typename T>
    static Nodes<T> solve(T cellSiemens, T between) noexcept
    {
        using C = AttenuatorConstants;
        // With G = cell + 1 / R1 and p = 1 + between G, the leg below node A is p / G; with R2
        // across it, and R6 in front, everything has the same denominator.
        const T toGround = cellSiemens + 1.0 / C::gainControlOhms;
        const T p = 1.0 + between * toGround;
        const T a = p * C::peakReductionOhms;
        const T scale = C::peakReductionOhms /
                        (a + C::seriesOhms * (p + C::peakReductionOhms * toGround));
        return {scale, p * scale};
    }

    /** solve() for one R7 (ohms) and many conductances, in units of 1 / unitOhms. Both nodes are ratios of two
        straight lines in the conductance: four numbers, worked out in advance. */
    template <typename T>
    struct Prepared
    {
        explicit Prepared(double unitOhms = 1.0) noexcept : unit(1.0 / unitOhms) { prepare(T{}); }

        void prepare(T ohms) noexcept
        {
            using C = AttenuatorConstants;
            constexpr double dark = 1.0 / C::gainControlOhms, r2 = C::peakReductionOhms, r6 = C::seriesOhms;
            top = 1.0 + ohms * dark;
            topSlope = ohms * unit;
            bottom = (r2 + r6) * (1.0 / r2) * top + splat<T>(r6 * dark);
            bottomSlope = ((r2 + r6) * (1.0 / r2) * ohms + r6) * unit;
        }

        Nodes<T> solve(T conductance) const noexcept
        {
            const T audio = 1.0 / (bottom + bottomSlope * conductance);
            return {audio, (top + topSlope * conductance) * audio};
        }

        double unit;
        T top{}, topSlope{}, bottom{}, bottomSlope{};
    };

    /** The audio gain relative to a dark cell: 1 = no gain reduction. */
    double relativeGain(double cellSiemens) const noexcept
    {
        return nodes<double>(cellSiemens).audio / darkAudio;
    }

    constexpr double darkAudioGain() const noexcept { return darkAudio; }

private:
    double between = 0.0;
    double darkAudio = 1.0;
};
} // namespace eburklangleveler::dsp
