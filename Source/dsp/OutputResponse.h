// SPDX-FileCopyrightText: 2026 Holtackers
// SPDX-License-Identifier: AGPL-3.0-only

#pragma once

// The recorded unit's own frequency response, MEASURED (docs/MEASUREMENTS.md). Two parts:
//
// Without gain reduction: a coupling high-pass far below the audio band, and a treble rise like that
// of a transformer resonating above it. The recordings can't show which part of the unit does it.
//
// With gain reduction: more treble and less delay. The attenuator's source resistance and the next
// valve's input capacitance form a low-pass, tau = R C, and the photocell shunts that resistance. So
// the low-pass goes away in proportion: the output becomes (1 + s tau) / (1 + s tau rho) times the
// one without, where rho is the gain, 1 without reduction. The filter below uses the first-order form
// of that, 1 + (1 - rho) s tau, which needs no feedback. The recordings give a tau of 2.6 to 3 us
// at Peak Reduction 5 and 7 from 3 to 17 kHz, falling to 2 to 2.4 at 10. With the schematic's
// 28.8k that is 100 pF, usual for a 12AX7.
// No JUCE in Source/dsp/.

#include "Lanes.h"

#include <cmath>
#include <complex>
#include <numbers>

namespace eburklangleveler::dsp
{
struct OutputResponseParams
{
    double couplingHz = 4.0; ///< first order
    double riseAt10kDb = 0.27, riseAt20kDb = 1.24;
    double sourceSeconds = 2.85e-6; ///< tau
};

template <typename T = double>
class OutputResponse
{
public:
    void prepare(const OutputResponseParams& p, double sampleRate) noexcept
    {
        // The high-pass, exact in phase and level far below the sample rate.
        const double w = std::tan(std::numbers::pi * p.couplingHz / sampleRate);
        pass = 1.0 / (1.0 + w);
        keep = (1.0 - w) / (1.0 + w);

        // Three taps without feedback. With s = sin^2(w / 2) their squared gain is 1 + a s + b s^2;
        // a and b make it exact at 10 and 20 kHz at any sample rate. Of the filters with that gain
        // this is the one with the least delay.
        const double s1 = squaredSine(10.0e3 / sampleRate), s2 = squaredSine(20.0e3 / sampleRate);
        const double q1 = (std::pow(10.0, p.riseAt10kDb / 10.0) - 1.0) / s1;
        const double q2 = (std::pow(10.0, p.riseAt20kDb / 10.0) - 1.0) / s2;
        const double b = (q2 - q1) / (s2 - s1), a = q1 - b * s1;
        const double top = std::sqrt(1.0 + a + b), half = 0.5 * (1.0 + top);
        const double apart = std::sqrt(half * half - 0.25 * b);
        tap0 = 0.5 * (half + apart);
        tap1 = 0.5 * (1.0 - top);
        tap2 = 0.5 * (half - apart);
        designLead(p.sourceSeconds, sampleRate);
    }

    void reset() noexcept { before = passed = x1 = x2 = T{}; }

    /** rho: the gain this sample already had, 1 without reduction. */
    T process(T x, T rho) noexcept
    {
        passed = keep * passed + pass * (x - before);
        before = x;
        const T open = 1.0 - rho;
        const T y = (tap0 + open * lead0) * passed + (tap1 + open * lead1) * x1 + (tap2 + open * lead2) * x2;
        x2 = x1;
        x1 = passed;
        return y;
    }

private:
    /** Three more taps for the part that grows with the reduction, (1 - rho) s tau times the response
        above: the least squares of the relative error, level and phase, from 1 to 20 kHz. Built from
        a first and a second difference, so that nothing changes at 0 Hz. */
    void designLead(double tau, double sampleRate) noexcept
    {
        double aa = 0.0, ab = 0.0, bb = 0.0, at = 0.0, bt = 0.0;

        for (int k = 1; k <= 20; ++k)
        {
            const double hz = 1000.0 * k, w = 2.0 * std::numbers::pi * hz;
            const auto back = std::polar(1.0, -w / sampleRate);
            const auto first = (1.0 - back) / hz, second = (1.0 - back) * (1.0 - back) / hz;
            const auto wanted = (tap0 + back * (tap1 + back * tap2)) * std::complex<double>(0.0, w * tau) / hz;
            aa += std::norm(first);
            bb += std::norm(second);
            ab += std::real(std::conj(first) * second);
            at += std::real(std::conj(first) * wanted);
            bt += std::real(std::conj(second) * wanted);
        }

        const double det = aa * bb - ab * ab;
        const double a = (at * bb - bt * ab) / det, b = (bt * aa - at * ab) / det;
        lead0 = a + b;
        lead1 = -a - 2.0 * b;
        lead2 = b;
    }

    static double squaredSine(double cyclesPerSample) noexcept
    {
        const double s = std::sin(std::numbers::pi * cyclesPerSample);
        return s * s;
    }

    double pass = 1.0, keep = 1.0, tap0 = 1.0, tap1 = 0.0, tap2 = 0.0, lead0 = 0.0, lead1 = 0.0, lead2 = 0.0;
    T before{}, passed{}, x1{}, x2{};
};
} // namespace eburklangleveler::dsp
