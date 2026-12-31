// SPDX-FileCopyrightText: 2026 Holtackers
// SPDX-License-Identifier: AGPL-3.0-only

#pragma once

// A smooth function of a positive number as a table, for the driver valve's limit and the panel's
// brightness: roots, divisions and an exponential that the light loop would otherwise wait for at every
// sample. ControlPath.h has the formulas; its tests compare the two. No JUCE in Source/dsp/.

#include "Lanes.h"

#include <array>
#include <cstddef>

namespace lustreleveler::dsp
{
class PanelTable
{
public:
    static constexpr double least = 0.03125, most = 2097151.0;

    /** The table runs evenly through the octaves, from far below any light to more drive than the
        loudest input makes. */
    template <typename F>
    void prepare(F&& f) noexcept
    {
        for (int i = 0; i < size; ++i)
        {
            const double octave = std::exp2(lowest + i / steps), width = octave / steps;
            const double from = octave * (1.0 + (i % steps) / static_cast<double>(steps));
            fit(segments[static_cast<std::size_t>(i)], f, from, width);
        }
    }

    double at(double x) const noexcept
    {
        // Written so that something that isn't a number reads the first segment, not some other memory.
        // The exponent and the first bits of the fraction are the segment, the rest is the place in it.
        const auto bits = std::bit_cast<std::int64_t>(pick(x > least, pick(x < most, x, most), least));
        const auto& s = segments[static_cast<std::size_t>((bits >> shift) - first)];
        const double t = std::bit_cast<double>(((bits & rest) << stepBits) | one) - 1.0;
        return (s[0] + t * s[1]) + t * t * (s[2] + t * s[3]);
    }

private:
    /** The cubic through four points of f. */
    template <typename F>
    static void fit(std::array<double, 4>& c, F&& f, double from, double width) noexcept
    {
        const double a = f(from), b = f(from + width / 3.0), d = f(from + width * 2.0 / 3.0), e = f(from + width);
        c = {a, -5.5 * a + 9.0 * b - 4.5 * d + e, 9.0 * a - 22.5 * b + 18.0 * d - 4.5 * e,
             -4.5 * a + 13.5 * b - 13.5 * d + 4.5 * e};
    }

    static constexpr int stepBits = 5, steps = 1 << stepBits, shift = 52 - stepBits;
    static constexpr int lowest = -5, highest = 21, size = (highest - lowest) * steps;
    static constexpr std::int64_t one = 0x3ff0000000000000, rest = (std::int64_t{1} << shift) - 1;
    static constexpr std::int64_t first = static_cast<std::int64_t>(1023 + lowest) << stepBits;

    std::array<std::array<double, 4>, static_cast<std::size_t>(size)> segments{};
};
} // namespace lustreleveler::dsp
