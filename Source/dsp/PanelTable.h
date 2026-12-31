// SPDX-FileCopyrightText: 2026 Holtackers
// SPDX-License-Identifier: AGPL-3.0-only

#pragma once

// A smooth function of a positive number as a table, for the driver valve's limit, the panel's
// brightness and the photocell's cube root: roots, divisions and an exponential that the light loop would otherwise wait for at every
// sample. ControlPath.h has the formulas; its tests compare the two. No JUCE in Source/dsp/.

#include "Lanes.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>

namespace eburklangleveler::dsp
{
constexpr double powerOfTwo(int n) noexcept
{
    double v = 1.0;

    for (; n > 0; --n)
        v *= 2.0;

    for (; n < 0; ++n)
        v *= 0.5;

    return v;
}

/** From 2^lowest to 2^highest. The defaults suit the drive and the field. */
template <int lowest = -5, int highest = 21>
class PanelTable
{
public:
    static constexpr double least = powerOfTwo(lowest), most = powerOfTwo(highest);

    /** The table runs evenly through the octaves, from far below any light to more drive than the
        loudest input makes. The function stays level outside it. */
    template <typename F>
    void prepare(F&& f) noexcept
    {
        for (int i = 0; i < size; ++i)
        {
            const double octave = std::exp2(lowest + i / steps), width = octave / steps;
            const double from = octave * (1.0 + (i % steps) / static_cast<double>(steps));
            fit(segments[static_cast<std::size_t>(i)], f, from, width);
        }

        segments.front() = {f(least), 0.0, 0.0, 0.0};
        segments.back() = {f(most), 0.0, 0.0, 0.0};
    }

    /** For x of either sign: the function of its size, up to 1e150. (The path holds its input, so that
        nothing comes near that.) */
    double at(double x) const noexcept
    {
        // The exponent and the first bits of the fraction are the segment. Held inside the table as a
        // whole number, so that something that isn't a number doesn't read some other memory either.
        const std::int64_t bits = std::bit_cast<std::int64_t>(x) & ~signBit;
        const auto& s = segments[static_cast<std::size_t>(std::clamp<std::int64_t>((bits >> shift) - first, 0, size - 1))];
        const double y = std::abs(x);
        return (s[0] + y * s[1]) + y * y * (s[2] + y * s[3]);
    }

private:
    /** The cubic through four points of f, written in x itself: one wait less in the light loop. The
        terms cancel in part, which costs five of the sixteen digits. */
    template <typename F>
    static void fit(std::array<double, 4>& c, F&& f, double from, double width) noexcept
    {
        const double a = f(from), b = f(from + width / 3.0), d = f(from + width * 2.0 / 3.0), e = f(from + width);
        const double c1 = (-5.5 * a + 9.0 * b - 4.5 * d + e) / width;
        const double c2 = (9.0 * a - 22.5 * b + 18.0 * d - 4.5 * e) / (width * width);
        const double c3 = (-4.5 * a + 13.5 * b - 13.5 * d + 4.5 * e) / (width * width * width);
        c = {a - from * (c1 - from * (c2 - from * c3)), c1 - from * (2.0 * c2 - 3.0 * from * c3), c2 - 3.0 * from * c3, c3};
    }

    static constexpr int stepBits = 5, steps = 1 << stepBits, shift = 52 - stepBits;
    static constexpr int size = (highest - lowest) * steps;
    static constexpr std::int64_t first = static_cast<std::int64_t>(1023 + lowest) << stepBits;
    static constexpr std::int64_t signBit = std::numeric_limits<std::int64_t>::min();

    std::array<std::array<double, 4>, static_cast<std::size_t>(size)> segments{};
};
} // namespace eburklangleveler::dsp
