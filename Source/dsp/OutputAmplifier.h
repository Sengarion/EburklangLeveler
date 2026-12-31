// SPDX-FileCopyrightText: 2026 Holtackers
// SPDX-License-Identifier: AGPL-3.0-only

#pragma once

// The output amplifier of the 1966 schematic: 12AX7, 12AX7, 12BH7A double cathode follower, and
// overall feedback to the first cathode. No JUCE in Source/dsp/.
//
// The two voltage stages are solved with the valve equation and the schematic's resistors, with the
// feedback loop closed around them, into one table: input volts at the first grid -> output volts
// at the follower. The coupling capacitors are left out of the loop (docs/ACCURACY_AND_LIMITS.md).
//
// PROVISIONAL: the follower is a fixed gain. Its valve's constants haven't been verified, and at the
// rated output it swings well inside its standing current.

#include "Triode.h"

#include <cstddef>
#include <vector>

namespace eburklangleveler::dsp
{
struct OutputAmplifierConstants
{
    static constexpr double railVolts = 205.0;  ///< printed at R9 and R13
    static constexpr double plateOhms = 220.0e3; ///< R9, R13
    static constexpr double gridLeakOhms = 470.0e3; ///< R12, R15
    static constexpr double firstCathodeOhms = 1.5e3; ///< R10
    static constexpr double secondCathodeOhms = 2.7e3; ///< R14
    static constexpr double followerRestVolts = 100.0; ///< printed at the follower's output

    /** Feedback: output -- R21 100k --+-- R11 68k -- first cathode, R22 33k from the middle to
        ground. (C4 across R22 is above the audio band's middle and is left out.) */
    static constexpr double feedbackSeriesOhms = 100.0e3; ///< R21
    static constexpr double feedbackShuntOhms = 33.0e3;   ///< R22
    static constexpr double feedbackCathodeOhms = 68.0e3; ///< R11

    static constexpr double followerGain = 0.93; ///< provisional: mu / (mu + 1) with some load
};

class OutputAmplifier
{
public:
    using C = OutputAmplifierConstants;

    OutputAmplifier()
    {
        // The feedback network as the first cathode sees it.
        const double middle = C::feedbackSeriesOhms * C::feedbackShuntOhms /
                              (C::feedbackSeriesOhms + C::feedbackShuntOhms);
        const double series = middle + C::feedbackCathodeOhms;
        const double openShare = C::feedbackShuntOhms / (C::feedbackSeriesOhms + C::feedbackShuntOhms);
        feedback = openShare * C::firstCathodeOhms / (C::firstCathodeOhms + series);
        const double cathode = C::firstCathodeOhms * series / (C::firstCathodeOhms + series);

        first = {C::railVolts, C::plateOhms, cathode, C::gridLeakOhms,
                 feedback * C::followerRestVolts};
        second = {C::railVolts, C::plateOhms, C::secondCathodeOhms, C::gridLeakOhms};
        first.settle();
        second.settle();

        table.resize(size);

        for (int i = 0; i < size; ++i)
            table[static_cast<std::size_t>(i)] = closedLoop(-range + step * i);

        // The solver stops a hair away from 0 for no input; silence must stay exact silence.
        for (const double rest = table[size / 2]; auto& v : table)
            v -= rest;

        smallSignalGain = (closedLoop(1.0e-4) - closedLoop(-1.0e-4)) / 2.0e-4;
    }

    /** Output volts for input volts at the first grid: four-point Hermite interpolation, smooth
        enough that the table adds no harmonics of its own. */
    double process(double volts) const noexcept
    {
        // Written so that an input that isn't a number stays inside the table.
        const double place = (volts + range) / step, last = static_cast<double>(size - 3);
        const double at = place > 1.0 ? (place < last ? place : last) : 1.0;
        const auto i = static_cast<std::size_t>(at);
        const double t = at - static_cast<double>(i);
        const double a = table[i - 1], b = table[i], c = table[i + 1], d = table[i + 2];
        const double m0 = 0.5 * (c - a), m1 = 0.5 * (d - b);
        return b + t * (m0 + t * (3.0 * (c - b) - 2.0 * m0 - m1 + t * (2.0 * (b - c) + m0 + m1)));
    }

    /** Forward gain without feedback, volts at the follower per volt between grid and cathode. */
    double openLoop(double difference, double cathodeSignal = 0.0) const noexcept
    {
        return C::followerGain * second.plateSwing(first.plateSwing(difference, cathodeSignal), 0.0);
    }

    double getSmallSignalGain() const noexcept { return smallSignalGain; }
    double getFeedbackShare() const noexcept { return feedback; }
    const TriodeStage& getFirst() const noexcept { return first; }
    const TriodeStage& getSecond() const noexcept { return second; }

private:
    /** Output for one input with the loop closed: bisection on the output. */
    double closedLoop(double input) const noexcept
    {
        double lo = -400.0, hi = 400.0;

        for (int n = 0; n < 50; ++n)
        {
            const double mid = 0.5 * (lo + hi);
            (openLoop(input, feedback * mid) > mid ? lo : hi) = mid;
        }

        return 0.5 * (lo + hi);
    }

    static constexpr int size = 2049;
    static constexpr double range = 1.0; ///< volts at the first grid
    static constexpr double step = 2.0 * range / (size - 1);

    TriodeStage first{}, second{};
    double feedback = 0.0, smallSignalGain = 1.0;
    std::vector<double> table;
};
} // namespace eburklangleveler::dsp
