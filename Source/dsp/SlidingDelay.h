// SPDX-FileCopyrightText: 2026 Holtackers
// SPDX-License-Identifier: AGPL-3.0-only

#pragma once

// A short delay for one channel whose length may move by fractions of a sample, so that two signals can be
// brought into step without a jump. Four-point Lagrange; exact at whole samples. No JUCE in Source/dsp/.

#include <algorithm>
#include <array>
#include <cstddef>

namespace eburklangleveler::dsp
{
class SlidingDelay
{
public:
    static constexpr int longest = 60;

    void reset() noexcept { line.fill(0.0f); }

    /** delay: 0...longest samples. */
    float process(float in, double delay) noexcept
    {
        at = (at + 1) % line.size();
        line[at] = in;

        const double wanted = std::clamp(delay, 0.0, static_cast<double>(longest));
        const std::size_t first = std::max<std::size_t>(static_cast<std::size_t>(wanted), 1) - 1;
        const double t = wanted - static_cast<double>(first);
        const auto ago = [&](std::size_t samples)
        { return static_cast<double>(line[(at + line.size() - first - samples) % line.size()]); };

        const double a = t - 1.0, b = t - 2.0, c = t - 3.0;
        return static_cast<float>(-a * b * c / 6.0 * ago(0) + t * b * c / 2.0 * ago(1) - t * a * c / 2.0 * ago(2) +
                                  t * a * b / 6.0 * ago(3));
    }

private:
    std::array<float, 64> line{};
    std::size_t at = 0;
};
} // namespace eburklangleveler::dsp
