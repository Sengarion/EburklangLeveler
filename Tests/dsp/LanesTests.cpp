// SPDX-FileCopyrightText: 2026 Holtackers
// SPDX-License-Identifier: AGPL-3.0-only

// Eight models side by side must be the same eight models one at a time.

#include "dsp/ControlPath.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <algorithm>
#include <cmath>
#include <random>

using namespace eburklangleveler::dsp;
using Catch::Matchers::WithinAbs;

TEST_CASE("The lanes' log and exp match the maths library", "[lanes]")
{
    double worstLog = 0.0, worstExp = 0.0;

    for (int i = -30000; i <= 30000; ++i)
    {
        const double x = 0.01 * i + 0.001;
        const double positive = std::pow(10.0, 0.001 * i);
        worstExp = std::max(worstExp, std::abs(exponential(splat<Lanes>(x))[3] / std::exp(x) - 1.0));
        worstLog = std::max(worstLog, std::abs(naturalLog(splat<Lanes>(positive))[5] -
                                               std::log(positive)));
    }

    CHECK(worstExp < 1.0e-12);
    CHECK(worstLog < 1.0e-12);
}

TEST_CASE("Eight lanes give what eight single models give", "[lanes]")
{
    constexpr double rate = 48000.0;
    ControlPath<PhotoconductiveCell<Lanes>, Lanes> together;
    ControlPath<PhotoconductiveCell<>> single[laneCount];
    SidechainParams<Lanes> s;
    PhotoconductiveCell<Lanes>::Params c;
    Lanes gains{};
    s.shelfGain = splat<Lanes>(0.6);
    s.lowpassHz = splat<Lanes>(9000.0);
    s.driverLimit = splat<Lanes>(20.0);
    c.traps[0] = {splat<Lanes>(0.2), splat<Lanes>(0.5), splat<Lanes>(2.0)};

    for (int k = 0; k < laneCount; ++k)
    {
        s.steepness[k] = 6.0 + k;
        c.order[k] = 0.2 * k;
        gains[k] = 10.0 * (k + 1);
        PhotoconductiveCell<>::Params one;
        one.order = c.order[k];
        one.traps[0] = {0.2, 0.5, 2.0};
        SidechainParams<double> side;
        side.shelfGain = 0.6;
        side.lowpassHz = 9000.0;
        side.driverLimit = 20.0;
        side.steepness = s.steepness[k];
        single[k].prepare(side, one, rate);
        single[k].setMode(Mode::Limit);
        single[k].setSidechainGain(gains[k]);
    }

    together.prepare(s, c, rate);
    together.setMode(Mode::Limit);
    together.setSidechainGain(gains);
    std::mt19937 random(3);
    std::normal_distribution<double> noise(0.0, 0.2);
    double worst = 0.0;

    for (int n = 0; n < 100000; ++n)
    {
        const double x = n % 20000 < 12000 ? noise(random) : 0.0;
        const Lanes g = together.process(x);

        for (int k = 0; k < laneCount; ++k)
            worst = std::max(worst, std::abs(g[k] - single[k].process(x)));
    }

    CHECK_THAT(worst, WithinAbs(0.0, 1.0e-9));
}
