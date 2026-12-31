// SPDX-FileCopyrightText: 2026 Holtackers
// SPDX-License-Identifier: AGPL-3.0-only

#pragma once

// The photocell: light in, conductance out. Three candidate models with the same steady state, so a
// comparison between them is about their dynamics only (docs/OPTICAL_MODEL.md).
//
// Conductance u is relative to 1 / referenceOhms, close to the attenuator's own source resistance, so
// u is roughly "gain reduction as a voltage ratio, minus one". Light is given as the conductance it
// would settle at. T is double, or Lanes for eight models at once. No JUCE in Source/dsp/.

#include "Lanes.h"

#include <cmath>
#include <numbers>

namespace lustreleveler::dsp
{
/** The parallel value of 68k, 100k and 100k: what the photocell sees in Compress. */
inline constexpr double referenceOhms = 1.0 / (1.0 / 68.0e3 + 1.0 / 100.0e3 + 1.0 / 100.0e3);

/** Share of the remaining distance covered in one sample, for a time constant in seconds. */
template <typename T>
inline T onePole(T seconds, double sampleRate) noexcept
{
    return 1.0 - exponential(-1.0 / (larger(seconds, splat<T>(1.0e-9)) * sampleRate));
}

//==============================================================================
/** Model A: one state, one attack and one release time. */
template <typename T = double>
struct SingleStateCell
{
    struct Params
    {
        T attackSeconds = splat<T>(0.010);
        T releaseSeconds = splat<T>(0.100);
    };

    void prepare(const Params& p, double sampleRate) noexcept
    {
        attack = onePole(p.attackSeconds, sampleRate);
        release = onePole(p.releaseSeconds, sampleRate);
        reset();
    }

    void reset() noexcept { state = T{}; }

    T process(T light) noexcept
    {
        state += pick(light > state, attack, release) * (light - state);
        return state;
    }

    T attack{}, release{}, state{};
};

//==============================================================================
/** Model B: LustreOpto's two-stage opto release (TwoStageOpto in its ControlPath.h, at 36898f5),
    without the separate fast peak branch its Fix/2A mode adds. It works on gain reduction in dB.
    The defaults are LustreOpto's design values. */
template <typename T = double>
struct TwoStageCell
{
    struct Params
    {
        T attackSeconds = splat<T>(0.010);
        T halfReleaseSeconds = splat<T>(0.060);
        T memoryShare = splat<T>(0.35);
        T memoryChargeSeconds = splat<T>(1.0);
        T memoryReleaseMinSeconds = splat<T>(0.5);
        T memoryReleaseMaxSeconds = splat<T>(3.0);
        T exposureChargeSeconds = splat<T>(5.0);
        T exposureDecaySeconds = splat<T>(10.0);
    };

    static constexpr double exposureFullDb = 20.0;

    void prepare(const Params& newParams, double newSampleRate) noexcept
    {
        p = newParams;
        sampleRate = newSampleRate;
        attack = onePole(p.attackSeconds, sampleRate);
        release = onePole(p.halfReleaseSeconds / std::numbers::ln2, sampleRate);
        memoryCharge = onePole(p.memoryChargeSeconds, sampleRate);
        exposureCharge = onePole(p.exposureChargeSeconds, sampleRate);
        exposureDecay = onePole(p.exposureDecaySeconds, sampleRate);
        reset();
    }

    void reset() noexcept { fast = memory = exposure = T{}; }

    T process(T light) noexcept
    {
        constexpr double dbPerNeper = 20.0 / std::numbers::ln10;
        const T target = dbPerNeper * naturalLog(1.0 + light);
        const T lit = smaller(splat<T>(1.0), target / exposureFullDb);
        exposure += pick(lit > exposure, exposureCharge, exposureDecay) * (lit - exposure);
        const T memoryTarget = p.memoryShare * target;
        const T tau = p.memoryReleaseMinSeconds +
                      (p.memoryReleaseMaxSeconds - p.memoryReleaseMinSeconds) * exposure;
        memory += pick(memoryTarget > memory, memoryCharge, 1.0 / (tau * sampleRate)) *
                  (memoryTarget - memory);
        fast += pick(target > fast, attack, release) * (target - fast);
        return exponential(larger(fast, memory) / dbPerNeper) - 1.0;
    }

    Params p;
    double sampleRate = 48000.0;
    T attack{}, release{}, memoryCharge{}, exposureCharge{}, exposureDecay{};
    T fast{}, memory{}, exposure{};
};

//==============================================================================
/** Model C: a photoconductor whose recombination speeds up with the carrier density, and two trap
    populations that fill from the free carriers and empty slowly.

        dn/dt   = k (R(light) - R(n)),   R(n) = n (1 + n / n0)^order / tau      (free carriers)
        ds_i/dt = (share_i n - s_i) / (fill_i or empty_i)                       (traps)
        u       = n + s_1 + s_2

    k is attackRatio while n rises and 1 while it falls. R makes the decay from bright light fast at
    first and slow at the end, which is a photoconductor's own "two-stage" release; the traps hold
    what long exposure leaves behind. Every step moves a state part of the way to its target, so the
    states stay between zero and the brightest light seen, at any sample rate.

    Model D adds a ladder of deep traps that can fill up. Each step releases four times slower than
    the one before and holds ladderSlope times as much:

        ds_j/dt = capture n (N_j - s_j) - s_j / tau_j,   N_j = ladderDensity ladderSlope^j,
        tau_j = ladderSeconds 4^j

    Together they release fast at first and ever more slowly, like the wide spread of trap depths in
    real cells, and because they saturate, the slow tail is as long after moderate light as after
    bright light. ladderDensity 0 is model C. */
template <typename T = double>
struct PhotoconductiveCell
{
    struct Trap
    {
        T share = splat<T>(0.0);
        T fillSeconds = splat<T>(1.0);
        T emptySeconds = splat<T>(1.0);
    };

    struct Params
    {
        T decaySeconds = splat<T>(0.200); ///< tau: the slow end of the free carriers' decay
        T density = splat<T>(1.0);        ///< n0
        T order = splat<T>(1.0);
        T attackRatio = splat<T>(3.0);
        Trap traps[2];
        T ladderDensity = splat<T>(0.0);
        T ladderSlope = splat<T>(1.0);
        T ladderSeconds = splat<T>(0.1);
        T capture = splat<T>(1.0); ///< per second and unit of free carriers
    };

    void prepare(const Params& newParams, double sampleRate) noexcept
    {
        p = newParams;
        step = 1.0 / (p.decaySeconds * sampleRate);
        inverseDensity = 1.0 / p.density;

        for (int i = 0; i < 2; ++i)
        {
            fill[i] = onePole(p.traps[i].fillSeconds, sampleRate);
            empty[i] = onePole(p.traps[i].emptySeconds, sampleRate);
        }

        T density = p.ladderDensity, seconds = p.ladderSeconds;

        for (int j = 0; j < ladderSteps; ++j)
        {
            capacity[j] = density;
            escape[j] = 1.0 / (seconds * sampleRate);
            density *= p.ladderSlope;
            seconds *= 4.0;
        }

        captureStep = p.capture / sampleRate;
        reset();
    }

    void reset() noexcept
    {
        free = trapped[0] = trapped[1] = T{};

        for (auto& s : ladder)
            s = T{};
    }

    T process(T light) noexcept
    {
        // The secant slope of R between n and the light: dn/dt = slope (light - n), exactly.
        // Stepping it as an exponential can't overshoot, whatever the step.
        const T difference = light - free;
        const T safe = pick(difference == 0.0, splat<T>(1.0), difference);
        const T rate = larger((recombination(light) - recombination(free)) / safe, T{});
        const T x = rate * step * pick(difference > 0.0, p.attackRatio, splat<T>(1.0));
        free += difference * (1.0 - exponential(-x));
        T total = free;

        for (int i = 0; i < 2; ++i)
        {
            const T target = p.traps[i].share * free;
            trapped[i] += pick(target > trapped[i], fill[i], empty[i]) * (target - trapped[i]);
            total += trapped[i];
        }

        const T caught = captureStep * free;

        for (int j = 0; j < ladderSteps; ++j) // implicit Euler: 0 <= s <= N at any step
        {
            ladder[j] = (ladder[j] + caught * capacity[j]) / (1.0 + caught + escape[j]);
            total += ladder[j];
        }

        return total;
    }

    /** R(n) tau. */
    T recombination(T n) const noexcept
    {
        return n * exponential(p.order * naturalLog(1.0 + n * inverseDensity));
    }

    Params p;
    T step{}, inverseDensity{};
    T fill[2]{}, empty[2]{};
    T free{}, trapped[2]{};

    static constexpr int ladderSteps = 4;
    T capacity[ladderSteps]{}, escape[ladderSteps]{}, captureStep{};
    T ladder[ladderSteps]{};
};
} // namespace lustreleveler::dsp
