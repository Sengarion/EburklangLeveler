// SPDX-FileCopyrightText: 2026 Holtackers
// SPDX-License-Identifier: AGPL-3.0-only

// The closed gain-reduction loop: its settled curve against the loop equations solved separately.

#include "dsp/FittedConstants.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>
#include <algorithm>
#include <cmath>
#include <complex>
#include <numbers>

using namespace eburklangleveler::dsp;
using Catch::Matchers::WithinAbs;

namespace
{
constexpr double rate = 48000.0;

/** A light law for the tests: steep, then flatter, as the model's. */
constexpr double scale = 40.0, steepness = 6.0;

/** Settled gain for a constant (DC) input, where the panel's light is constant. */
double settledGainDb(Mode mode, double input)
{
    ControlPath<SingleStateCell<>> path;
    SidechainParams<double> s;
    s.scale = scale;
    s.steepness = steepness;
    s.highpassHz = 1.0e-9; // DC must pass here
    path.prepare(s, {0.001, 0.001}, rate);
    path.setMode(mode);
    path.setSidechainGain(1.0);
    double gain = 1.0;

    for (int n = 0; n < 48000; ++n)
        gain = path.process(input);

    return 20.0 * std::log10(gain);
}

/** The same point by bisection on the cell's resistance, with the network written out by hand. */
double solvedGainDb(Mode mode, double input)
{
    const double r7 = mode == Mode::Limit ? 2.7e3 : 0.0;
    const auto parallel = [](double a, double b) { return a * b / (a + b); };
    double lo = -30.0, hi = 6.0; // log10 of the relative conductance
    double audio = 0.0;

    for (int i = 0; i < 200; ++i)
    {
        const double u = std::pow(10.0, 0.5 * (lo + hi));
        const double b = parallel(100.0e3, parallel(parallel(68.0e3, 100.0e3), 100.0e3) / u);
        const double a = parallel(100.0e3, r7 + b);
        const double detector = input * a / (68.0e3 + a);
        audio = detector / input * b / (r7 + b);
        (scale * std::exp(-steepness / std::sqrt(detector)) > u ? lo : hi) = 0.5 * (lo + hi);
    }

    const double a0 = parallel(100.0e3, r7 + 100.0e3);
    return 20.0 * std::log10(audio / (a0 / (68.0e3 + a0) * 100.0e3 / (r7 + 100.0e3)));
}
} // namespace

TEST_CASE("The loop settles where the circuit equations say", "[control]")
{
    for (const Mode mode : {Mode::Compress, Mode::Limit})
        for (const double input : {0.1, 1.0, 5.0, 20.0, 100.0, 500.0})
            CHECK_THAT(settledGainDb(mode, input), WithinAbs(solvedGainDb(mode, input), 0.01));
}

TEST_CASE("Limit reduces the gain more than Compress", "[control]")
{
    for (const double input : {20.0, 60.0, 200.0})
        CHECK(settledGainDb(Mode::Limit, input) < settledGainDb(Mode::Compress, input) - 0.1);
}

TEST_CASE("No sidechain gain means no gain reduction", "[control]")
{
    ControlPath<PhotoconductiveCell<>> path;
    path.prepare({}, {}, rate);
    path.setSidechainGain(0.0);
    bool unity = true;

    for (int n = 0; n < 1000; ++n)
        unity = unity && std::abs(path.process(1.0) - 1.0) < 1.0e-12;

    CHECK(unity);
}

TEST_CASE("A cell that conducts better under voltage flattens the peaks", "[control]")
{
    // The light barely flickers here (a slow cell), so the third harmonic is the cell's own.
    const auto third = [](double nonOhmic)
    {
        ControlPath<SingleStateCell<>> path;
        SidechainParams<double> s;
        s.scale = scale;
        s.steepness = steepness;
        s.nonOhmic = nonOhmic;
        path.prepare(s, {0.5, 0.5}, rate);
        path.setSidechainGain(3.0);
        std::complex<double> h1, h3;

        for (int n = 0; n < 144000; ++n)
        {
            const double p = 2.0 * std::numbers::pi * 1000.0 * n / rate, x = 0.5 * std::cos(p);
            const double y = x * path.process(x);

            if (n >= 96000)
            {
                h1 += y * std::polar(1.0, -p);
                h3 += y * std::polar(1.0, -3.0 * p);
            }
        }

        const auto turn = h1 / std::abs(h1);
        return h3 / std::abs(h1) / (turn * turn * turn);
    };

    const auto without = third(0.0), with = third(0.7), twice = third(1.4);
    CHECK(std::abs(with) > 10.0 * std::abs(without));
    CHECK(std::abs(std::arg(-with)) < 0.05); // at 180 degrees: against the peaks, without delay
    CHECK(std::abs(twice) > 1.7 * std::abs(with)); // a little less than twice: the network gives way
}

TEST_CASE("The driver's limit follows its formula", "[control]")
{
    // A constant input, no charge and no filter: the settled conductance gives away the voltage at the panel.
    for (const double knee : {2.0, 2.7, 4.0})
        for (const double v : {0.3, 1.0, 5.0})
        {
            ControlPath<SingleStateCell<>> path;
            SidechainParams<double> s;
            s.scale = 1.0e-3; // too little light to change the gain
            s.steepness = steepness;
            s.highpassHz = 1.0e-9;
            s.driverLimit = 1.0;
            s.driverKnee = knee;
            path.prepare(s, {0.001, 0.001}, rate);
            path.setSidechainGain(1.0);
            const double tap = Attenuator(Mode::Compress).nodes(0.0).detector;

            for (int n = 0; n < 48000; ++n)
                path.process(v / tap);

            const double field = std::pow(steepness / std::log(s.scale / path.getConductance()), 2.0);
            CAPTURE(knee, v);
            CHECK_THAT(field, WithinAbs(v / std::pow(1.0 + std::pow(v, knee), 1.0 / knee), 1.0e-4));
        }
}

TEST_CASE("The finished loop gives nearly the same gain at every sample rate", "[control]")
{
    // A steady tone at the dial's most and a level where the photocell is flooded with light.
    const auto gainDb = [](int factor, double hz)
    {
        const double fast = rate * factor;
        ControlPath<FittedConstants::Cell<>> path;
        path.prepare(FittedConstants::sidechain<>(), FittedConstants::cell<>(), fast);
        path.setSidechainGain(FittedConstants::peakReductionGain.back());
        double in = 0.0, out = 0.0;

        for (int n = 0; n < 19200 * factor; ++n)
        {
            const double x = 0.25 * std::sin(2.0 * std::numbers::pi * hz * n / fast), y = x * path.process(x);

            if (n >= 9600 * factor)
            {
                in += x * x;
                out += y * y;
            }
        }

        return 10.0 * std::log10(out / in);
    };

    for (const double hz : {100.0, 1000.0, 5000.0})
    {
        const double fine = gainDb(32, hz);
        CAPTURE(hz, fine);
        CHECK_THAT(gainDb(1, hz), WithinAbs(fine, 0.1));
        CHECK_THAT(gainDb(4, hz), WithinAbs(fine, 0.01));
    }
}

TEST_CASE("The first valve's cathode capacitor lifts the treble in the sidechain only", "[control]")
{
    // The lift must do to a steady tone what a larger sidechain gain does without it.
    constexpr double fast = 192000.0, lift = 1.5;
    const auto settled = [](double hz, double more, double gain)
    {
        ControlPath<SingleStateCell<>> path;
        SidechainParams<double> s;
        s.scale = scale;
        s.steepness = steepness;
        s.cathodeLift = more;
        path.prepare(s, {0.5, 0.5}, fast);
        path.setSidechainGain(gain);
        double sum = 0.0;

        for (int n = 0; n < 576000; ++n)
            if (const double g = path.process(0.5 * std::sin(2.0 * std::numbers::pi * hz * n / fast)); n >= 384000)
                sum += g;

        return 20.0 * std::log10(sum / 192000.0);
    };

    for (const double hz : {100.0, 5305.16, 12000.0})
    {
        const double r = hz / 5305.16; // the analogue circuit: (1 + j r lift) / (1 + j r)
        const double expected = std::sqrt((1.0 + r * r * lift * lift) / (1.0 + r * r));
        CAPTURE(hz, expected);
        CHECK_THAT(settled(hz, lift, 10.0), WithinAbs(settled(hz, 1.0, 10.0 * expected), 0.01));
    }

    CHECK(settled(12000.0, lift, 10.0) < settled(12000.0, 1.0, 10.0) - 0.5);
}

TEST_CASE("The table for the panel's light gives what the formulas give", "[control]")
{
    // Eight lanes use the formulas, one number uses the table. At the rate the model runs at: at 48 kHz
    // the loop's one sample of delay is long enough to magnify any difference at extreme levels. More
    // sidechain gain than the dial has does the same at this rate, so this is the dial's largest.
    constexpr double fast = 4.0 * rate, gain = FittedConstants::peakReductionGain.back();
    ControlPath<FittedConstants::Cell<Lanes>, Lanes> formula;
    ControlPath<FittedConstants::Cell<>> table;
    formula.prepare(FittedConstants::sidechain<Lanes>(), FittedConstants::cell<Lanes>(), fast);
    table.prepare(FittedConstants::sidechain<>(), FittedConstants::cell<>(), fast);
    formula.setSidechainGain(splat<Lanes>(gain));
    table.setSidechainGain(gain);
    double worst = 0.0;

    for (int n = 0; n < 384000; ++n)
    {
        const double x = std::exp2(-(n / 24000)) * std::sin(0.005 * n) * 2.0; // from +6 dBFS down to -84
        const double a = formula.process(x)[0], b = table.process(x);
        worst = std::max(worst, std::abs(20.0 * std::log10(a / b)));
    }

    CHECK(worst < 1.0e-4);
}

TEST_CASE("The panel's charge: later half waves give twice the light of the first, held voltage gives none", "[control]")
{
    // Half waves of 5 ms, square. The first moves the charge from the middle to one side, every later
    // one from side to side. The cell only adds up the light, too little to change the gain.
    ControlPath<SingleStateCell<>> path;
    SidechainParams<double> s = FittedConstants::sidechain<>();
    s.highpassHz = 1.0e-3;
    s.nonOhmic = 0.0;
    s.asymmetry = 1.0;
    s.scale = 1.0e-3;
    path.prepare(s, {0.5, 1.0e6}, rate);
    path.setSidechainGain(20.0);
    double before = 0.0, given[4]{}, late = 0.0;

    for (int half = 0; half < 4; ++half)
        for (int n = 0; n < 240; ++n)
        {
            path.process(half % 2 == 0 ? 0.25 : -0.25);

            if (half == 3 && n == 119)
                late = path.getConductance();

            if (n == 239)
            {
                given[half] = path.getConductance() - before;
                before = path.getConductance();
            }
        }

    CHECK(given[1] / given[0] > 1.6);
    CHECK(given[1] / given[0] < 2.6);
    CHECK_THAT(given[3] / given[2], WithinAbs(1.0, 0.05));
    CHECK(before - late < 0.15 * given[3]);
}

TEST_CASE("The panel's asymmetry: the light flickers at the tone's own frequency too", "[control]")
{
    // With equal half waves it flickers at twice the tone and its multiples only.
    const auto atTheTone = [](double asymmetry)
    {
        ControlPath<SingleStateCell<>> path;
        SidechainParams<double> s = FittedConstants::sidechain<>();
        s.asymmetry = asymmetry;
        s.nonOhmic = 0.0;
        path.prepare(s, {0.001, 0.01}, rate);
        path.setSidechainGain(20.0);
        std::complex<double> tone;
        double size = 0.0;

        for (int n = 0; n < 48000; ++n)
        {
            const double angle = 2.0 * std::numbers::pi * 200.0 * n / rate;
            path.process(0.25 * std::sin(angle));

            if (n >= 24000)
            {
                tone += std::polar(path.getConductance(), -angle);
                size += path.getConductance();
            }
        }

        return 2.0 * std::abs(tone) / size;
    };

    CHECK(atTheTone(1.0) < 1.0e-3);
    CHECK(atTheTone(1.7) > 1.0e-2);
}

TEST_CASE("The table gives a function to nine digits, whatever the sign, and stays inside itself", "[control]")
{
    PanelTable<-30, 10> table;
    table.prepare([](double u) { return std::cbrt(u); });
    double worst = 0.0;

    for (double u = 1.0e-8; u < 1000.0; u *= 1.0137)
    {
        worst = std::max(worst, std::abs(table.at(u) / std::cbrt(u) - 1.0));
        CHECK(table.at(-u) == table.at(u));
    }

    CHECK(worst < 1.0e-8);
    CHECK(table.at(0.0) == std::cbrt(PanelTable<-30, 10>::least));
    CHECK(table.at(1.0e100) == std::cbrt(PanelTable<-30, 10>::most));
}
