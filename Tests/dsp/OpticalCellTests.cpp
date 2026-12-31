// SPDX-FileCopyrightText: 2026 Holtackers
// SPDX-License-Identifier: AGPL-3.0-only

// The photocell models: closed-form solutions where they exist, and the limits any photocell keeps.

#include "dsp/OpticalCell.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/catch_template_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <random>
#include <vector>

using namespace eburklangleveler::dsp;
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

    if constexpr (std::is_same_v<Cell, TrappingCell<>>)
        p.sensitisation = 0.4;

    return p;
}

/** What full ladder traps add, however dim the light: slope 1, so four times one step's density. */
template <typename Cell>
double fullTraps(const typename Cell::Params& p)
{
    if constexpr (std::is_same_v<Cell, PhotoconductiveCell<>>)
        return 4.0 * p.ladderDensity;
    else if constexpr (std::is_same_v<Cell, TrappingCell<>>)
        return 0.0 * p.decaySeconds; // they don't conduct
    else
        return 0.0 * p.attackSeconds;
}

/** The brightest steady conductance a unit light can give, without those. */
template <typename Cell>
double ceiling(const typename Cell::Params& p)
{
    if constexpr (std::is_same_v<Cell, PhotoconductiveCell<>>)
        return 1.0 + p.traps[0].share + p.traps[1].share;
    else if constexpr (std::is_same_v<Cell, TrappingCell<>>)
        return 1.0 + p.sensitisation;
    else
        return 1.0 + 0.0 * p.attackSeconds;
}
} // namespace

TEMPLATE_TEST_CASE("A photocell stays within the light it has seen", "[cell]",
                   SingleStateCell<>, TwoStageCell<>, PhotoconductiveCell<>, TrappingCell<>)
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
                   PhotoconductiveCell<>, TrappingCell<>)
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

TEST_CASE("Without traps the reference cell rises and falls by the closed form", "[cell]")
{
    // dn/dt = (L - n) / tau
    TrappingCell<>::Params p;
    p.decaySeconds = 0.05;
    p.ladderDensity = 0.0;
    constexpr double rate = 96000.0;

    for (const auto& [from, light] : {std::pair{0.0, 10.0}, std::pair{20.0, 0.0}, std::pair{20.0, 2.0}})
    {
        TrappingCell<> cell;
        cell.prepare(p, rate);
        cell.setFree(from);
        double u = from;
        int n = 0;

        for (const double t : {0.0005, 0.002, 0.01, 0.05, 0.2})
        {
            for (; n < samples(t, rate); ++n)
                u = cell.process(light);

            CHECK_THAT(u, WithinAbs(light + (from - light) * std::exp(-t / p.decaySeconds), 2.0e-3));
        }
    }
}

TEST_CASE("Traps leave the reference cell's settled value alone", "[cell]")
{
    for (const double light : {0.01, 1.0, 30.0})
    {
        TrappingCell<> cell;
        cell.prepare({}, 48000.0);
        double u = 0.0;

        for (int n = 0; n < samples(60.0, 48000.0); ++n)
            u = cell.process(light);

        CHECK_THAT(u, WithinRel(light, 1.0e-3));
    }
}

TEST_CASE("The reference cell wakes slowly from darkness and quickly after recent light", "[cell]")
{
    TrappingCell<> cell;
    cell.prepare({}, 48000.0);

    const auto after = [&](double light, double seconds)
    {
        double u = 0.0;

        for (int n = 0; n < samples(seconds, 48000.0); ++n)
            u = cell.process(light);

        return u;
    };

    // Moderate light: bright light fills the traps at once.
    const double fromDarkness = after(1.0, 0.020);
    after(1.0, 1.0);
    after(0.0, 0.1);
    const double afterLight = after(1.0, 0.020);
    CHECK(afterLight > 1.2 * fromDarkness);

    // And the longer the light, the more is left a second later.
    cell.reset();
    after(1.0, 0.05);
    const double shortLight = after(0.0, 1.0);
    cell.reset();
    after(1.0, 5.0);
    CHECK(after(0.0, 1.0) > 1.5 * shortLight);
}

TEST_CASE("The reference cell's timing doesn't depend on the sample rate", "[cell]")
{
    const auto trace = [](double rate)
    {
        TrappingCell<> cell;
        cell.prepare(testParams<TrappingCell<>>(), rate);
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

TEST_CASE("TrappingCell: the quick part follows light times free electrons and does nothing in a dark cell", "[cell]")
{
    TrappingCell<>::Params plain, quick;
    plain.ladderDensity = 0.0; // so that the free electrons settle at the light
    quick = plain;
    quick.quick = 0.003;
    quick.quickSeconds = 0.0002;
    TrappingCell<> a, b;
    a.prepare(plain, 48000.0);
    b.prepare(quick, 48000.0);
    double difference = 0.0, settled = 0.0;

    for (int n = 0; n < 5; ++n) // 0.1 ms of light on a dark cell
        difference = b.process(10.0) - a.process(10.0);

    CHECK(std::abs(difference) < 1.0e-3); // a hundredth of what light alone would give in that time

    for (int n = 0; n < 48000; ++n)
        difference = b.process(10.0) - (settled = a.process(10.0));

    CHECK_THAT(difference, WithinRel(0.003 * 10.0 * settled, 1.0e-3));

    for (int n = 0; n < 96; ++n) // 2 ms of darkness: ten times its time constant
        difference = b.process(0.0) - a.process(0.0);

    CHECK(std::abs(difference) < 1.0e-3);
}

TEST_CASE("TrappingCell: bound electrons hold back the first milliseconds from darkness, not the settled value", "[cell]")
{
    const auto after = [](double bound, double seconds, double rate)
    {
        TrappingCell<>::Params p;
        p.bound = bound;
        TrappingCell<> cell;
        cell.prepare(p, rate);
        double u = 0.0;

        for (int n = 0; n < samples(seconds, rate); ++n)
            u = cell.process(5.0);

        // Free and bound ones are in balance: n + B n / (n + K) of them before the traps took theirs.
        const double n = cell.free;
        CHECK_THAT(cell.mobile, WithinRel(n + bound * n / (n + p.boundHalf), 0.02));
        return u;
    };

    CHECK(after(3.0, 0.002, 48000.0) < 0.6 * after(0.0, 0.002, 48000.0));
    CHECK_THAT(after(3.0, 60.0, 48000.0), WithinRel(5.0, 1.0e-3));
    CHECK_THAT(after(3.0, 0.004, 48000.0), WithinRel(after(3.0, 0.004, 192000.0), 0.02));
}

TEST_CASE("TrappingCell: a deep trap slows the way out of long darkness and does nothing once it is full", "[cell]")
{
    using Deep = TrappingCell<double, true>;
    TrappingCell<>::Params without;
    Deep::Params with;
    with.deepDensity = 40.0;
    with.deepCapture = 3.0;
    with.deepSeconds = 1.0e9;
    TrappingCell<> plain;
    Deep dark, played;
    plain.prepare(without, 48000.0);
    dark.prepare(with, 48000.0);
    played.prepare(with, 48000.0);
    played.fillDeepTrap();
    double difference = 0.0, a = 0.0, b = 0.0;

    for (int n = 0; n < samples(0.1, 48000.0); ++n)
    {
        a = plain.process(5.0);
        b = dark.process(5.0);
        difference = std::max(difference, std::abs(played.process(5.0) - a));
    }

    CHECK(b < 0.8 * a);
    CHECK(difference < 1.0e-6);

    for (int n = 0; n < samples(60.0, 48000.0); ++n)
    {
        a = plain.process(5.0);
        b = dark.process(5.0);
    }

    CHECK_THAT(b, WithinRel(a, 1.0e-3));

    // Half a minute of silence doesn't empty it.
    for (int n = 0; n < samples(30.0, 48000.0); ++n)
    {
        plain.process(0.0);
        dark.process(0.0);
    }

    for (int n = 0; n < samples(0.1, 48000.0); ++n)
    {
        a = plain.process(5.0);
        b = dark.process(5.0);
    }

    CHECK_THAT(b, WithinRel(a, 1.0e-3));
}
