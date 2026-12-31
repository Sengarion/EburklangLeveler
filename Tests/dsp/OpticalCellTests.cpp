// SPDX-FileCopyrightText: 2026 Holtackers
// SPDX-License-Identifier: AGPL-3.0-only

// The photocell models: closed-form solutions where they exist, and the limits any photocell keeps.

#include "dsp/OpticalCell.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_template_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <cmath>
#include <random>

using namespace lustreleveler::dsp;
using Catch::Matchers::WithinAbs;
using Catch::Matchers::WithinRel;

namespace
{
int samples(double seconds, double rate)
{
    return static_cast<int>(std::lround(seconds * rate));
}

template <typename Cell>
typename Cell::Params testParams()
{
    typename Cell::Params p;

    if constexpr (std::is_same_v<Cell, PhotoconductiveCell<>>)
    {
        p.traps[0] = {0.2, 1.0, 3.0};
        p.traps[1] = {0.05, 10.0, 20.0};
        p.ladderDensity = 0.1;
        p.capture = 5.0;
    }

    return p;
}

/** What full ladder traps add, however dim the light: slope 1, so four times one step's density. */
template <typename Cell>
double fullTraps(const typename Cell::Params& p)
{
    if constexpr (std::is_same_v<Cell, PhotoconductiveCell<>>)
        return 4.0 * p.ladderDensity;
    else
        return 0.0 * p.attackSeconds;
}

/** The brightest steady conductance a unit light can give, without those. */
template <typename Cell>
double ceiling(const typename Cell::Params& p)
{
    if constexpr (std::is_same_v<Cell, PhotoconductiveCell<>>)
        return 1.0 + p.traps[0].share + p.traps[1].share;
    else
        return 1.0 + 0.0 * p.attackSeconds;
}
} // namespace

TEMPLATE_TEST_CASE("A photocell stays within the light it has seen", "[cell]",
                   SingleStateCell<>, TwoStageCell<>, PhotoconductiveCell<>)
{
    for (const double rate : {44100.0, 192000.0, 384000.0})
    {
        const auto params = testParams<TestType>();
        TestType cell;
        cell.prepare(params, rate);
        std::mt19937 random(1);
        std::uniform_real_distribution<double> exponent(-6.0, 6.0);
        double brightest = 0.0;
        bool inside = true;

        for (int n = 0; n < 200000; ++n)
        {
            const double light = n % 7 == 0 ? 0.0 : std::pow(10.0, exponent(random));
            brightest = std::max(brightest, light);
            const double u = cell.process(light);
            inside = inside && u >= 0.0 && u <= (brightest * ceiling<TestType>(params) +
                                                     fullTraps<TestType>(params)) * (1.0 + 1e-9);
        }

        CHECK(inside);
    }
}

TEMPLATE_TEST_CASE("Darkness empties the cell", "[cell]", SingleStateCell<>, TwoStageCell<>,
                   PhotoconductiveCell<>)
{
    TestType cell;
    cell.prepare(testParams<TestType>(), 48000.0);

    for (int n = 0; n < samples(5.0, 48000.0); ++n)
        cell.process(100.0);

    double u = 0.0, previous = 1.0e9;
    bool falling = true;

    for (int n = 0; n < samples(300.0, 48000.0); ++n)
    {
        u = cell.process(0.0);
        falling = falling && u <= previous;
        previous = u;
    }

    CHECK(falling);
    CHECK_THAT(u, WithinAbs(0.0, 1.0e-4));
}

TEST_CASE("Bimolecular decay follows its closed form", "[cell]")
{
    // order 1 and no traps: dn/dt = -n (1 + n / n0) / tau, so n(t) = n0 c / (1 - c) with
    // c = N / (N + n0) e^(-t / tau).
    PhotoconductiveCell<>::Params p;
    p.decaySeconds = 0.3;
    p.density = 0.5;
    p.order = 1.0;
    constexpr double rate = 96000.0, start = 20.0;
    PhotoconductiveCell<> cell;
    cell.prepare(p, rate);
    cell.free = start;
    int n = 0;

    for (const double t : {0.001, 0.01, 0.06, 0.3, 1.0})
    {
        double u = 0.0;

        for (; n < samples(t, rate); ++n)
            u = cell.process(0.0);

        const double c = start / (start + p.density) * std::exp(-t / p.decaySeconds);
        CHECK_THAT(u, WithinRel(p.density * c / (1.0 - c), 2.0e-3));
    }
}

TEST_CASE("The photoconductor recovers faster from bright light, slower after long light", "[cell]")
{
    PhotoconductiveCell<>::Params p;
    p.traps[0] = {0.2, 1.0, 3.0};

    const auto remaining = [&](double light, double exposure, double wait)
    {
        PhotoconductiveCell<> cell;
        cell.prepare(p, 48000.0);
        double lit = 0.0, u = 0.0;

        for (int n = 0; n < samples(exposure, 48000.0); ++n)
            lit = cell.process(light);

        for (int n = 0; n < samples(wait, 48000.0); ++n)
            u = cell.process(0.0);

        return u / lit;
    };

    CHECK(remaining(30.0, 1.0, 0.02) < remaining(0.3, 1.0, 0.02));
    CHECK(remaining(3.0, 5.0, 1.0) > 2.0 * remaining(3.0, 0.1, 1.0));
}

TEST_CASE("Photocell timing doesn't depend on the sample rate", "[cell]")
{
    const auto trace = [](double rate)
    {
        PhotoconductiveCell<> cell;
        cell.prepare(testParams<PhotoconductiveCell<>>(), rate);
        std::vector<double> out;

        for (int n = 1; n <= samples(2.0, rate); ++n)
        {
            const double u = cell.process(n <= samples(0.5, rate) ? 5.0 : 0.0);

            if (n % samples(0.05, rate) == 0)
                out.push_back(20.0 * std::log10(1.0 + u));
        }

        return out;
    };

    const auto slow = trace(48000.0), fast = trace(192000.0);
    REQUIRE(slow.size() == fast.size());

    for (std::size_t i = 0; i < slow.size(); ++i)
        CHECK_THAT(slow[i], WithinAbs(fast[i], 0.02));
}

TEST_CASE("Ladder traps fill up: bright light leaves hardly more behind than moderate light", "[cell]")
{
    PhotoconductiveCell<>::Params p;
    p.ladderDensity = 0.05;
    p.capture = 50.0;

    const auto left = [&](double light)
    {
        PhotoconductiveCell<> cell;
        cell.prepare(p, 48000.0);
        double u = 0.0;

        for (int n = 0; n < samples(4.0, 48000.0); ++n)
            u = cell.process(n < samples(2.0, 48000.0) ? light : 0.0);

        return u;
    };

    CHECK(left(3.0) > 0.01);
    CHECK_THAT(left(30.0), WithinRel(left(3.0), 0.1));
}
