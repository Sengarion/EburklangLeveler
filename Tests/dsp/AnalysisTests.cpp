// SPDX-FileCopyrightText: 2026 Holtackers
// SPDX-License-Identifier: AGPL-3.0-only

// What the analysis panel is told: the clean signal and what the circuit adds.

#include "dsp/Analysis.h"
#include "dsp/ReferenceLeveler.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <array>
#include <cmath>
#include <complex>
#include <numbers>
#include <vector>

using namespace eburklangleveler::dsp;
using Catch::Matchers::WithinAbs;

namespace
{
constexpr double rate = 48000.0;

struct Heard
{
    std::vector<double> out, clean, added;
};

/** Two seconds of a tone; the last one is kept. */
Heard play(double peakReduction, double amplitude, int oversampling, double hz)
{
    ReferenceSettings s;
    s.peakReduction = peakReduction;
    s.oversampling = oversampling;
    StereoReferenceLeveler model(s, rate), alone(s, rate);
    CleanTwin twin(oversampling, rate);
    Heard h;
    bool same = true;

    for (int n = 0; n < 96000; ++n)
    {
        const double x = amplitude * std::sin(2.0 * std::numbers::pi * hz * n / rate);
        const Pair y = model.process(Pair{x, x}, [&](Pair before, Pair gain, Pair after) { twin.take(before, gain, after); });
        const Pair shown = twin.finish(), plain = alone.process(Pair{x, x});
        same = same && y[0] == plain[0] && y[1] == plain[1];

        if (n >= 48000)
        {
            h.out.push_back(y[0]);
            h.clean.push_back(shown[0]);
            h.added.push_back(shown[1]);
        }
    }

    CHECK(same); // watching changes nothing
    return h;
}

/** A whole number of cycles in one second. */
double level(const std::vector<double>& x, double hz)
{
    std::complex<double> sum;

    for (std::size_t i = 0; i < x.size(); ++i)
        sum += x[i] * std::polar(1.0, -2.0 * std::numbers::pi * hz * static_cast<double>(i) / rate);

    return 20.0 * std::log10(2.0 * std::abs(sum) / static_cast<double>(x.size()) + 1.0e-12);
}
} // namespace

TEST_CASE("The harmonics shown as added are those in the output, and the clean signal has none", "[analysis]")
{
    const int oversampling = GENERATE(2, 4, 8);
    const double dial = GENERATE(0.0, 6.0), hz = GENERATE(200.0, 1000.0);
    CAPTURE(oversampling, dial, hz);
    const auto h = play(dial, 0.5, oversampling, hz);

    for (const int order : {2, 3})
    {
        const double heard = level(h.out, order * hz), shown = level(h.added, order * hz);
        CAPTURE(order, heard, shown);

        if (heard > -100.0)
            CHECK_THAT(shown, WithinAbs(heard, 0.3));

        CHECK(level(h.clean, order * hz) < level(h.clean, hz) - 90.0);
    }

    CHECK(level(h.out, 2.0 * hz) > -90.0); // there is something to show

    // Reduced as much. A gain that ripples at twice the tone's frequency makes a third harmonic and an equally large
    // change at the tone itself: that is all that may be left there.
    CHECK_THAT(level(h.clean, hz), WithinAbs(level(h.out, hz), 0.2));

    if (dial > 0.0 && hz < 500.0)
        CHECK_THAT(level(h.added, hz), WithinAbs(level(h.added, 3.0 * hz), 1.0));
}

TEST_CASE("Low notes: right down to 40 Hz, a little too few harmonics at 30, half of them or less at 20", "[analysis]")
{
    for (const auto& [hz, least, most] : {std::array{60.0, -0.7, 0.7}, {40.0, -0.7, 0.7}, {30.0, -2.0, 0.0}, {20.0, -12.0, -3.0}})
    {
        const auto h = play(6.0, 0.5, 2, hz);
        const double off = level(h.added, 3.0 * hz) - level(h.out, 3.0 * hz);
        CAPTURE(hz, off);
        CHECK((off > least && off < most));
    }
}

TEST_CASE("A quiet sound gets next to nothing added", "[analysis]")
{
    const auto h = play(0.0, 0.001, 4, 1000.0);

    for (const double hz : {1000.0, 2000.0, 3000.0})
        CHECK(level(h.added, hz) < level(h.out, 1000.0) - 60.0);
}

TEST_CASE("The history keeps the largest reduction and the input's peak of each piece", "[analysis]")
{
    GainReductionHistory history;
    history.prepare(rate);

    for (int n = 0; n < 480; ++n)
        history.push(n == 100 ? 0.5 : 1.0, n == 300 ? 0.25 : 1.0, n == 200 ? 0.7 : 0.1);

    history.publish();
    GainReductionHistory::Entry two[2];
    REQUIRE(history.readLatest(two, 2) == 2);
    CHECK_THAT(two[0].grDb[0], WithinAbs(6.02, 0.01));
    CHECK_THAT(two[0].grDb[1], WithinAbs(0.0, 1e-6));
    CHECK_THAT(two[0].inputPeak, WithinAbs(0.7, 1e-6));
    CHECK_THAT(two[1].grDb[1], WithinAbs(12.04, 0.01));
    CHECK_THAT(two[1].inputPeak, WithinAbs(0.1, 1e-6));
}
