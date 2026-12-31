// SPDX-FileCopyrightText: 2026 Holtackers
// SPDX-License-Identifier: AGPL-3.0-only

// The whole model: oversampler, dial, light loop and amplifier together.

#include "dsp/ReferenceLeveler.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <numbers>

using namespace eburklangleveler::dsp;
using Catch::Matchers::WithinAbs;

namespace
{
double sine(double hz, double rate, int n) { return std::sin(2.0 * std::numbers::pi * hz * n / rate); }

/** Gain reduction in dB at the end of 0.5 s of a sine, averaged over its last 10 ms. */
double reduction(double peakReduction, Mode mode, double amplitude, double rate, int oversampling = 1, double hz = 1000.0)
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
        model.process(amplitude * sine(hz, rate, n));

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
            Oversampler<> o(factor);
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

TEST_CASE("Treble is reduced alike at every oversampling factor", "[reference]")
{
    // The sidechain's low-pass acts here. Measured: up to 0.165 dB at 2x and 0.033 dB at 4x. With the
    // low-pass's usual digital form it was 0.250 and 0.053 dB, which these limits don't let through.
    for (const double hz : {5000.0, 10000.0, 15000.0})
    {
        const double expected = reduction(7.0, Mode::Compress, 0.2, 384000.0, 1, hz);

        CHECK_THAT(reduction(7.0, Mode::Compress, 0.2, 48000.0, 2, hz), WithinAbs(expected, 0.2));
        CHECK_THAT(reduction(7.0, Mode::Compress, 0.2, 48000.0, 4, hz), WithinAbs(expected, 0.04));
    }
}

TEST_CASE("Two channels in one pass equal two separate models", "[reference]")
{
    for (const Mode mode : {Mode::Compress, Mode::Limit})
    {
        ReferenceSettings s;
        s.peakReduction = 7.0;
        s.mode = mode;
        s.oversampling = 2;
        StereoReferenceLeveler both(s, 48000.0);
        ReferenceLeveler left(s, 48000.0), right(s, 48000.0);
        double worst = 0.0, worstReduction = 0.0;

        for (int n = 0; n < 24000; ++n)
        {
            double a = 0.3 * sine(110.0, 48000.0, n);
            const double b = n < 12000 ? 0.0 : 0.1 * sine(3000.0, 48000.0, n);

            if (n == 5000)
                a = std::numeric_limits<double>::quiet_NaN(); // in one channel only

            const Pair y = both.process(Pair{a, b});
            worst = std::max({worst, std::abs(y[0] - left.process(a)), std::abs(y[1] - right.process(b))});
            worstReduction = std::max({worstReduction, std::abs(both.getGainReductionDb(0) - left.getGainReductionDb()),
                                       std::abs(both.getGainReductionDb(1) - right.getGainReductionDb())});
        }

        CHECK(worst < 1.0e-9);
        CHECK(worstReduction < 1.0e-7);
    }
}

TEST_CASE("Linked channels hear the mean of both, as units joined behind the first sidechain valve do", "[reference]")
{
    ReferenceSettings s;
    s.peakReduction = 7.0;
    s.oversampling = 2;
    s.linked = true;
    ReferenceSettings apart = s;
    apart.linked = false;
    // Steady tones; the reduction after a second. b is the right channel's level relative to the left.
    const auto reduction = [](const ReferenceSettings& settings, double level, double b)
    {
        StereoReferenceLeveler model(settings, 48000.0);

        for (int n = 0; n < 48000; ++n)
        {
            const double v = level * sine(1000.0, 48000.0, n);
            model.process(Pair{v, b * v});
        }

        return std::array{model.getGainReductionDb(0), model.getGainReductionDb(1)};
    };

    const auto alone = reduction(apart, 0.2, 1.0);
    REQUIRE(alone[0] < -5.0);

    // The same on both sides: the link changes nothing.
    const auto same = reduction(s, 0.2, 1.0);
    CHECK_THAT(same[0], WithinAbs(alone[0], 1.0e-9));
    CHECK_THAT(same[1], WithinAbs(alone[1], 1.0e-9));

    // One side silent: both are reduced, alike but for the photocell's own effect of the voltage across it, and
    // less than one unit alone, because its signal is halved.
    const auto one = reduction(s, 0.2, 0.0);
    CHECK_THAT(one[1], WithinAbs(one[0], 0.6));
    CHECK(one[0] > alone[0] + 1.0);
    CHECK(one[1] < -1.0);

    // Opposite signs cancel, on the hardware as well.
    CHECK_THAT(reduction(s, 0.2, -1.0)[0], WithinAbs(0.0, 1.0e-6));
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

TEST_CASE("Absurdly loud samples neither crash the model nor stay in it", "[reference]")
{
    for (const double huge : {1.0e6, 1.0e30, 1.0e160, 1.0e308})
    {
        CAPTURE(huge);
        ReferenceSettings s;
        s.peakReduction = 10.0;
        ReferenceLeveler model(s, 48000.0);

        for (int n = 0; n < 200; ++n)
            model.process(n % 3 == 0 ? huge : -huge);

        double last = 0.0;

        for (int n = 0; n < 5 * 48000; ++n)
            last = model.process(0.01 * sine(1000.0, 48000.0, n));

        CHECK(std::isfinite(last));
        CHECK(std::abs(last) < 0.1);
        CHECK(std::isfinite(model.getGainReductionDb()));
    }
}
