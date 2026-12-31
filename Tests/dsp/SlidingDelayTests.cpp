// SPDX-FileCopyrightText: 2026 Holtackers
// SPDX-License-Identifier: AGPL-3.0-only

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>

#include "dsp/SlidingDelay.h"

#include <algorithm>
#include <cmath>
#include <numbers>

using eburklangleveler::dsp::SlidingDelay;

TEST_CASE("A whole-sample delay is exact, down to none at all", "[delay]")
{
    const int late = GENERATE(0, 1, 2, 18, SlidingDelay::longest);
    SlidingDelay delay;

    for (int i = 0; i < 500; ++i)
    {
        const float out = delay.process(std::sin(0.7f * static_cast<float>(i)), late);

        if (i >= late + 4)
            REQUIRE(out == std::sin(0.7f * static_cast<float>(i - late)));
    }
}

TEST_CASE("A sliding delay follows the sine it delays", "[delay]")
{
    SlidingDelay delay;
    constexpr double w = 2.0 * std::numbers::pi * 1000.0 / 48000.0;
    double worst = 0.0;

    for (int i = 0; i < 4800; ++i)
    {
        const double late = 18.0 * i / 4800.0;
        const double out = delay.process(static_cast<float>(std::sin(w * i)), late);

        if (i > 30)
            worst = std::max(worst, std::abs(out - std::sin(w * (i - late))));
    }

    CHECK(worst < 1.0e-4);
}
