// SPDX-FileCopyrightText: 2026 Holtackers
// SPDX-License-Identifier: AGPL-3.0-only

#pragma once
// Taken over from Eburklang Opto, by the same maker and under the same licence. No JUCE in Source/dsp/.

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <numbers>

namespace eburklangleveler::dsp
{
/** VU meter constants (ANSI C16.5). */
struct VUConstants
{
    /** Step-response overshoot, as a fraction (1.25 %). */
    static constexpr double overshoot = 0.0125;

    /** The step response first reaches this fraction of its final value ... */
    static constexpr double riseFraction = 0.99;

    /** ... after this long. */
    static constexpr double riseSeconds = 0.300;

    /** Full-wave detector scale pi / (2 sqrt 2), so a steady sine reads its RMS. */
    static constexpr double detectorScale = std::numbers::pi / (2.0 * std::numbers::sqrt2);

    /** Default 0 VU level. */
    static constexpr double referenceDbfs = -18.0;

    /** Published for silence (y = 0) instead of -inf. */
    static constexpr double floorDbfs = -120.0;
};

/** Damping ratio of a 2nd-order system whose step response overshoots by `overshoot`
    (a fraction): zeta = -ln(os) / sqrt(pi^2 + ln^2(os)). */
inline double vuDampingRatio(double overshoot) noexcept
{
    const double l = std::log(overshoot);
    return -l / std::sqrt(std::numbers::pi * std::numbers::pi + l * l);
}

/** Unit step response of the unity-DC-gain 2nd-order system (zeta < 1) at time t. */
inline double vuStepResponse(double zeta, double omegaN, double t) noexcept
{
    const double sigma = zeta * omegaN;
    const double omegaD = omegaN * std::sqrt(1.0 - zeta * zeta);
    return 1.0 -
           std::exp(-sigma * t) * (std::cos(omegaD * t) + sigma / omegaD * std::sin(omegaD * t));
}

/** Natural frequency (rad/s) at which the step response first reaches `fraction` after
    `seconds`. The response depends on omegaN t only, so the crossing is found once at
    omegaN = 1 (bisection on the rising part, before the peak at pi / omegaD) and scaled.
    Requires fraction < 1 + overshoot. */
inline double vuNaturalFrequency(double zeta, double fraction, double seconds) noexcept
{
    double lo = 0.0;
    double hi = std::numbers::pi / std::sqrt(1.0 - zeta * zeta);

    for (int i = 0; i < 200; ++i)
    {
        const double mid = 0.5 * (lo + hi);
        (vuStepResponse(zeta, 1.0, mid) < fraction ? lo : hi) = mid;
    }

    return 0.5 * (lo + hi) / seconds;
}

/** One VU meter channel: full-wave detector, then an underdamped 2nd-order
    movement with unity DC gain, discretised exactly (zero-order hold) in double. Runs at the
    base rate. The same dynamics give the 300 ms rise and the 300 ms fall. */
class VUMeterBallistics
{
public:
    /** Main thread. Solves zeta and omegaN and builds D = Phi - I, Phi being the exact (zero-order
        hold) transition matrix of the second-order system. */
    void prepare(double sampleRate) noexcept
    {
        zeta = vuDampingRatio(VUConstants::overshoot);
        omegaN = vuNaturalFrequency(zeta, VUConstants::riseFraction, VUConstants::riseSeconds);

        const double sigma = zeta * omegaN;
        const double omegaD = omegaN * std::sqrt(1.0 - zeta * zeta);
        const double t = 1.0 / sampleRate;
        const double c = std::cos(omegaD * t);
        const double s = std::sin(omegaD * t);
        const double e = std::exp(-sigma * t);

        // D = Phi - I, without cancellation: e c - 1 = expm1(-sigma T) c - 2 sin^2(omegaD T / 2).
        // At high rates Phi is nearly the identity, and rounding Phi itself loses most of the
        // small part (the exact-step error at 44.1 kHz drops from 3.7e-13 to 6.9e-14 this way).
        const double halfSine = std::sin(0.5 * omegaD * t);
        const double ecMinusOne = std::expm1(-sigma * t) * c - 2.0 * halfSine * halfSine;

        d11 = ecMinusOne + e * sigma / omegaD * s;
        d12 = e * s / omegaD;
        d21 = -e * omegaN * omegaN / omegaD * s;
        d22 = ecMinusOne - e * sigma / omegaD * s;

        reset();
    }

    /** Needle standing still at this level. */
    void reset(double level = 0.0) noexcept
    {
        y = level;
        v = 0.0;
    }

    /** Feeds n base-rate samples. With the input u = scale |x| held over each sample,
        e = [y - u, v] and [y, v] <- [u, 0] + Phi e, computed as e + D e with D = Phi - I. */
    void process(const float* samples, int numSamples) noexcept
    {
        for (int i = 0; i < numSamples; ++i)
            step(VUConstants::detectorScale * std::abs(static_cast<double>(samples[i])));
    }

    /** The same movement for something that isn't audio, such as a gain: no detector. */
    void follow(const float* values, int numValues) noexcept
    {
        for (int i = 0; i < numValues; ++i)
            step(static_cast<double>(values[i]));
    }

    /** Call once per block. */
    void flushDenormals() noexcept
    {
        for (auto* state : {&y, &v})
            if (std::abs(*state) < 1.0e-20)
                *state = 0.0;
    }

    /** Needle position, linear, clamped at 0 (the needle rests on its pin during undershoot). */
    double getLevel() const noexcept { return std::max(0.0, y); }

    /** getLevel() in dBFS, floorDbfs for silence. */
    double getLevelDbfs() const noexcept { return toDbfs(getLevel()); }

    /** Linear level to dBFS, clamped at floorDbfs. Zero and negative levels give floorDbfs. */
    static double toDbfs(double level) noexcept
    {
        return level > 0.0 ? std::max(VUConstants::floorDbfs, 20.0 * std::log10(level))
                           : VUConstants::floorDbfs;
    }

    /** Damping ratio zeta, solved by prepare(). */
    double getDampingRatio() const noexcept { return zeta; }
    /** Natural frequency omega_n in rad/s, solved by prepare(). */
    double getNaturalFrequency() const noexcept { return omegaN; }

private:
    void step(double u) noexcept
    {
        const double ey = y - u;
        const double nextY = y + d11 * ey + d12 * v;
        v += d21 * ey + d22 * v;
        y = nextY;
    }

    double zeta = 0.0;
    double omegaN = 0.0;
    double d11 = 0.0; ///< D = Phi - I
    double d12 = 0.0;
    double d21 = 0.0;
    double d22 = 0.0;
    double y = 0.0;
    double v = 0.0;
};
} // namespace eburklangleveler::dsp
