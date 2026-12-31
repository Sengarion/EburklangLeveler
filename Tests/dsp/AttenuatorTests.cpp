// SPDX-FileCopyrightText: 2026 Holtackers
// SPDX-License-Identifier: AGPL-3.0-only

// The attenuator against hand calculations on the 1966 schematic's values and against a separate
// solution of the circuit by node equations.

#include "dsp/Attenuator.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <cmath>

using namespace eburklangleveler::dsp;
using Catch::Matchers::WithinAbs;
using Catch::Matchers::WithinRel;

namespace
{
struct Solved
{
    double a, b;
};

/** Two node equations by Cramer's rule: R6 from 1 V to A, R2 from A, R7 between, cell and R1 at B. */
Solved solve(double r7, double cellSiemens)
{
    const double g6 = 1.0 / 68.0e3, g2 = 1.0 / 100.0e3, g7 = 1.0 / r7;
    const double gb = cellSiemens + 1.0 / 100.0e3;
    const double m11 = g6 + g2 + g7, m12 = -g7, m22 = g7 + gb;
    const double determinant = m11 * m22 - m12 * m12;
    return {g6 * m22 / determinant, g6 * g7 / determinant};
}
} // namespace

TEST_CASE("Limit follows the node equations", "[attenuator]")
{
    const Attenuator limit(Mode::Limit);

    for (const double ohms : {1.0e9, 1.0e6, 1.0e5, 1.0e4, 1.0e3, 100.0, 1.0})
    {
        const auto expected = solve(2.7e3, 1.0 / ohms);
        const auto got = limit.nodes(1.0 / ohms);
        CHECK_THAT(got.detector, WithinRel(expected.a, 1.0e-12));
        CHECK_THAT(got.audio, WithinRel(expected.b, 1.0e-12));
    }
}

TEST_CASE("Compress taps the sidechain at the photocell itself", "[attenuator]")
{
    const Attenuator compress(Mode::Compress);

    for (const double siemens : {0.0, 1.0e-6, 1.0e-4, 1.0e-2})
        CHECK_THAT(compress.nodes(siemens).detector,
                   WithinRel(compress.nodes(siemens).audio, 1.0e-14));

    // Dark: 68k into 100k parallel 100k = 50k / 118k.
    CHECK_THAT(compress.nodes(0.0).audio, WithinRel(50.0 / 118.0, 1.0e-12));
}

TEST_CASE("In Limit the sidechain can't be turned down below R7's share", "[attenuator]")
{
    // A short-circuited cell leaves 2.7k parallel 100k from node A to ground.
    const double a = 2.7e3 * 100.0e3 / 102.7e3;
    const Attenuator limit(Mode::Limit);
    CHECK_THAT(limit.nodes(1.0e6).detector, WithinRel(a / (68.0e3 + a), 1.0e-6));
    CHECK_THAT(limit.nodes(1.0e6).audio, WithinAbs(0.0, 1.0e-6));
}

TEST_CASE("Gain falls steadily with the cell's conductance", "[attenuator]")
{
    for (const Mode mode : {Mode::Compress, Mode::Limit})
    {
        const Attenuator attenuator(mode);
        CHECK_THAT(attenuator.relativeGain(0.0), WithinAbs(1.0, 1.0e-15));
        double previous = 1.0;

        for (double siemens = 1.0e-7; siemens < 1.0; siemens *= 2.0)
        {
            const double gain = attenuator.relativeGain(siemens);
            CHECK(gain < previous);
            CHECK(gain > 0.0);
            previous = gain;
        }
    }
}

TEST_CASE("The prepared form gives the same nodes", "[attenuator]")
{
    constexpr double unitOhms = 28.8e3;

    for (const double between : {0.0, 730.0, 2700.0})
    {
        Attenuator::Prepared<double> prepared(unitOhms);
        prepared.prepare(between);

        for (double u = 1.0e-4; u < 1.0e4; u *= 3.0)
        {
            const auto expected = Attenuator::solve<double>(u / unitOhms, between);
            const auto nodes = prepared.solve(u);
            CHECK_THAT(nodes.audio, WithinRel(expected.audio, 1.0e-12));
            CHECK_THAT(nodes.detector, WithinRel(expected.detector, 1.0e-12));
        }
    }
}
