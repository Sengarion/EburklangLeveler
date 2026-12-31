// SPDX-FileCopyrightText: 2026 Holtackers
// SPDX-License-Identifier: AGPL-3.0-only

#include "dsp/OutputResponse.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <cmath>
#include <complex>
#include <numbers>

using namespace eburklangleveler::dsp;
using Catch::Matchers::WithinAbs;

namespace
{
std::complex<double> response(double hz, double rate, double rho = 1.0)
{
    OutputResponse<> filter;
    filter.prepare({}, rate);
    const double w = 2.0 * std::numbers::pi * hz / rate;
    const auto settle = static_cast<int>(rate), count = static_cast<int>(rate); // whole cycles
    std::complex<double> sum;

    for (int n = 0; n < settle + count; ++n)
    {
        const double y = filter.process(std::cos(w * n), rho);

        if (n >= settle)
            sum += y * std::polar(2.0 / count, -w * n);
    }

    return sum;
}

double level(double hz, double rate) { return 20.0 * std::log10(std::abs(response(hz, rate))); }
double degrees(double hz, double rate) { return std::arg(response(hz, rate)) * 180.0 / std::numbers::pi; }
} // namespace

TEST_CASE("the output's response is the one measured without gain reduction", "[output]")
{
    for (const double rate : {96000.0, 192000.0})
    {
        CAPTURE(rate);
        // Mean of both modes, first unit; docs/MEASUREMENTS.md.
        CHECK_THAT(level(1000, rate), WithinAbs(0.0, 0.01));
        CHECK_THAT(level(5000, rate), WithinAbs(0.06, 0.02));
        CHECK_THAT(level(10000, rate), WithinAbs(0.27, 0.01));
        CHECK_THAT(level(14000, rate), WithinAbs(0.54, 0.05));
        CHECK_THAT(level(18000, rate), WithinAbs(0.98, 0.05));
        CHECK_THAT(level(20000, rate), WithinAbs(1.24, 0.01));
        CHECK_THAT(level(30, rate), WithinAbs(-0.12, 0.06));
        CHECK_THAT(degrees(60, rate), WithinAbs(3.8, 0.3));
        CHECK_THAT(degrees(100, rate), WithinAbs(2.45, 0.3));
    }
}

TEST_CASE("the output's response is silent for silence and forgets on reset", "[output]")
{
    OutputResponse<> filter;
    filter.prepare({}, 48000.0);
    CHECK(filter.process(0.0, 1.0) == 0.0);
    filter.process(1.0, 1.0);
    CHECK(filter.process(0.0, 1.0) != 0.0);
    filter.reset();
    CHECK(filter.process(0.0, 1.0) == 0.0);
}

TEST_CASE("gain reduction takes the attenuator's own low-pass away", "[output]")
{
    const double tau = OutputResponseParams{}.sourceSeconds;

    for (const double rate : {96000.0, 192000.0, 384000.0})
        for (const double rho : {0.5, 0.1})
            for (const double hz : {1000.0, 5000.0, 10000.0, 14000.0})
            {
                CAPTURE(rate, rho, hz);
                const std::complex<double> s{0.0, 2.0 * std::numbers::pi * hz * tau};
                const auto error = response(hz, rate, rho) / response(hz, rate) / ((1.0 + s) / (1.0 + rho * s));
                CHECK(std::abs(20.0 * std::log10(std::abs(error))) < 0.25);
                CHECK(std::abs(std::arg(error)) * 180.0 / std::numbers::pi < 1.0);
            }
}
