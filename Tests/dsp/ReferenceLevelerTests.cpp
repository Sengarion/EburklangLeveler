// SPDX-FileCopyrightText: 2026 Holtackers
// SPDX-License-Identifier: AGPL-3.0-only

// The whole model: oversampler, dial, light loop and amplifier together.

#include "dsp/ReferenceLeveler.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <limits>

using namespace lustreleveler::dsp;
using Catch::Matchers::WithinAbs;

namespace
{
double sine(double hz, double rate, int n) { return std::sin(2.0 * std::numbers::pi * hz * n / rate); }

/** Gain reduction in dB at the end of 0.5 s of a 1 kHz sine, averaged over its last 10 ms. */
double reduction(double peakReduction, Mode mode, double amplitude, double rate, int oversampling = 1)
{
    ReferenceSettings s;
    s.peakReduction = peakReduction;
    s.mode = mode;
    s.oversampling = oversampling;
    ReferenceLeveler model(s, rate);
    const int total = static_cast<int>(0.5 * rate), last = static_cast<int>(0.01 * rate);
    double sum = 0.0;

    for (int n = 0; n < total; ++n)
    {
        model.process(amplitude * sine(1000.0, rate, n));

        if (n >= total - last)
            sum += model.getGainReductionDb() / last;
    }

    return sum;
}
} // namespace

TEST_CASE("The oversampler passes audio unchanged, at its stated latency", "[reference]")
{
    for (const int factor : {1, 2, 4, 8})
        for (const double hz : {50.0, 1000.0, 18000.0})
        {
            Oversampler o(factor);
            double worst = 0.0;

            for (int n = 0; n < 4000; ++n)
            {
                const double y = o.process(sine(hz, 48000.0, n), [](double v) { return v; });

                if (n > 1000)
                    worst = std::max(worst, std::abs(y - sine(hz, 48000.0, n - o.latency())));
            }

            CHECK(worst < 1.0e-4);
        }
}

TEST_CASE("More Peak Reduction or more level means more gain reduction", "[reference]")
{
    for (const Mode mode : {Mode::Compress, Mode::Limit})
    {
        double previous = 1.0e-6;

        for (double pr = 0.0; pr <= 10.0; pr += 0.5)
        {
            const double g = reduction(pr, mode, 0.1, 48000.0);
            CHECK(g <= previous);
            previous = g;
        }

        CHECK(reduction(6.0, mode, 0.3, 48000.0) < reduction(6.0, mode, 0.1, 48000.0) - 1.0);
    }

    CHECK_THAT(reduction(0.0, Mode::Compress, 0.5, 48000.0), WithinAbs(0.0, 1.0e-9));
}

TEST_CASE("Gain reduction doesn't depend on the sample rate or the oversampling", "[reference]")
{
    const double expected = reduction(7.0, Mode::Compress, 0.2, 384000.0);

    for (const double rate : {44100.0, 48000.0, 88200.0, 96000.0, 176400.0, 192000.0})
        CHECK_THAT(reduction(7.0, Mode::Compress, 0.2, rate), WithinAbs(expected, 0.05));

    for (const int factor : {2, 4, 8})
        CHECK_THAT(reduction(7.0, Mode::Compress, 0.2, 48000.0, factor), WithinAbs(expected, 0.05));
}

TEST_CASE("Silence, overload and samples that aren't numbers leave the model healthy", "[reference]")
{
    ReferenceSettings s;
    s.peakReduction = 10.0;
    ReferenceLeveler model(s, 48000.0), untouched(s, 48000.0);
    bool finite = true;

    for (int n = 0; n < 4800; ++n)
        finite = finite && model.process(0.0) == 0.0;

    CHECK(finite); // silence in, exact silence out

    for (int n = 0; n < 48000; ++n)
    {
        double x = 100.0 * sine(80.0, 48000.0, n); // 40 dB over full scale

        if (n % 97 == 0)
            x = n % 2 == 0 ? std::numeric_limits<double>::quiet_NaN() : std::numeric_limits<double>::infinity();

        const double y = model.process(x);
        finite = finite && std::isfinite(y) && std::abs(y) < 100.0;
    }

    CHECK(finite);
    model.reset();
    double worst = 0.0;

    for (int n = 0; n < 4800; ++n)
    {
        const double x = 0.2 * sine(500.0, 48000.0, n);
        worst = std::max(worst, std::abs(model.process(x) - untouched.process(x)));
    }

    CHECK(worst == 0.0); // reset() leaves nothing behind
}
