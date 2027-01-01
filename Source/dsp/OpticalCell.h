// SPDX-FileCopyrightText: 2026 Holtackers
// SPDX-License-Identifier: AGPL-3.0-only

#pragma once

// The photocell: light in, conductance out. Five candidate models. A to D settle at the light's own value, so a
// comparison between them is about their dynamics only (docs/OPTICAL_MODEL.md).
//
// Conductance u is relative to 1 / referenceOhms, close to the attenuator's own source resistance, so
// u is roughly "gain reduction as a voltage ratio, minus one". Light is given as the conductance it
// would settle at. T is double, or Lanes for eight models at once. No JUCE in Source/dsp/.

#include "Lanes.h"

#include <cmath>
#include <numbers>

namespace eburklangleveler::dsp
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
/** Model B: Eburklang Opto's two-stage opto release (TwoStageOpto in its ControlPath.h, at 36898f5),
    without the separate fast peak branch its Fix/2A mode adds. It works on gain reduction in dB.
    The defaults are Eburklang Opto's design values. */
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
        twelve = all(p.order == 12.0);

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
        if (twelve) // the fitted order, by multiplying: the same to the last digits, and much faster
        {
            const T b = 1.0 + n * inverseDensity, b2 = b * b, b3 = b2 * b, b6 = b3 * b3;
            return n * b6 * b6;
        }

        return n * exponential(p.order * naturalLog(1.0 + n * inverseDensity));
    }

    Params p;
    T step{}, inverseDensity{};
    bool twelve = false;
    T fill[2]{}, empty[2]{};
    T free{}, trapped[2]{};

    static constexpr int ladderSteps = 4;
    T capacity[ladderSteps]{}, escape[ladderSteps]{}, captureStep{};
    T ladder[ladderSteps]{};
};

//==============================================================================
/** Model E, the reference: the traps hold electrons that would otherwise conduct, and give them back.

        dM/dt   = (light - n) / tau - sum_j (capture n (N_j - s_j) - s_j / tau_j)
        M       = n + B n / (n + K)                                   (mobile: free and bound)
        ds_j/dt = capture n (N_j - s_j) - s_j / tau_j
        dm/dt   = (sensitisation n - m) / sensitisationSeconds,       m never above its target
        dq/dt   = (quick light n - q) / quickSeconds
        u       = n + m + q

    Free electrons recombine one by one, and rise and fall obey the same law. N_j and tau_j are the
    ladder of model D, plus one trap in between. A trapped electron doesn't conduct, so the traps leave
    the settled conductance alone and shape only the way there: after darkness the empty traps swallow
    electrons first and the response is slow; once they are full it is fast; after the light they give
    their electrons back, ever more slowly.

    B is one more store, so quick that it is always in balance with the free electrons (it began as a
    trap with a time of its own, which the fit made shorter and shorter). It takes nearly all of the
    first ones: a dark cell hardly answers until it is full.

    A deep trap (withDeepTrap) is filled by the first second or so of music and stays full: a cell that
    was dark for long needs that second to reach heavy reduction. The fitting tool has it, because the
    recordings start that way. A unit in use has played before, and a full trap does nothing, so the
    finished model does without.

    m is what the cell gains in sensitivity while light lasts (a fit, not derived). q follows the light
    within a millisecond, in proportion to the free electrons already there: they conduct better while
    light falls on them. It makes much of the distortion at heavy gain reduction, and as a cell that was
    dark has none to work on, it leaves the first moment of a sudden sound alone (a fit,
    docs/OPTICAL_MODEL.md). */
template <typename T = double, bool withDeepTrap = false>
struct TrappingCell
{
    static constexpr int slowTraps = 3, traps = slowTraps + (withDeepTrap ? 2 : 1);

    struct Params
    {
        T decaySeconds = splat<T>(0.020); ///< tau
        T sensitisation = splat<T>(0.0);
        T sensitisationSeconds = splat<T>(1.0);
        T ladderDensity = splat<T>(1.0);  ///< N_0
        T ladderSlope = splat<T>(1.0);    ///< N_j+1 / N_j
        T ladderSeconds = splat<T>(0.03); ///< tau_0; each step is four times slower
        T capture = splat<T>(10.0);       ///< per second and unit of free carriers
        T middleDensity = splat<T>(0.0);  ///< the same three for one more trap: slow to fill, quick to empty
        T middleCapture = splat<T>(3.6);
        T middleSeconds = splat<T>(0.04);
        T deepDensity = splat<T>(0.0);    ///< and for the deep trap, if there is one
        T deepCapture = splat<T>(0.03);
        T deepSeconds = splat<T>(1.0e4);
        T bound = splat<T>(0.0);          ///< B
        T boundHalf = splat<T>(0.3);      ///< K
        T quick = splat<T>(0.0);          ///< q per unit of light and of free carriers
        T quickSeconds = splat<T>(0.0002);
    };

    void prepare(const Params& newParams, double sampleRate) noexcept
    {
        p = newParams;
        taken = onePole(p.decaySeconds, sampleRate);
        gain = onePole(p.sensitisationSeconds, sampleRate);
        T density = p.ladderDensity, seconds = p.ladderSeconds;

        for (int j = 0; j < slowTraps; ++j)
        {
            capacity[j] = density;
            escape[j] = onePole(seconds, sampleRate);
            density *= p.ladderSlope;
            seconds *= 4.0;
            take[j] = p.capture / sampleRate;
        }

        capacity[slowTraps] = p.middleDensity;
        escape[slowTraps] = onePole(p.middleSeconds, sampleRate);
        take[slowTraps] = p.middleCapture / sampleRate;

        if constexpr (withDeepTrap)
        {
            capacity[slowTraps + 1] = p.deepDensity;
            escape[slowTraps + 1] = onePole(p.deepSeconds, sampleRate);
            take[slowTraps + 1] = p.deepCapture / sampleRate;
        }

        quickStep = onePole(p.quickSeconds, sampleRate);
        fitted.taken = taken;
        fitted.bound = p.bound;

        for (int j = 0; j <= slowTraps; ++j)
            fitted.capacity[j] = capacity[j];

        reset();
    }

    /** For a unit of its own (UnitVariations.h), at any sample: factors on tau, on B and on the traps' number. They
        don't move the settled conductance. tau is so many samples long that dividing the step by a factor is the same as
        multiplying the time by it. The deep trap stays as it is. */
    void setUnit(T cellTime, T onset, T trapDensity) noexcept
    {
        taken = fitted.taken / cellTime;
        p.bound = fitted.bound * onset;

        for (int j = 0; j <= slowTraps; ++j)
            capacity[j] = fitted.capacity[j] * trapDensity;
    }

    void reset() noexcept
    {
        extra = quick = T{};
        setFree(T{});

        for (auto& s : ladder)
            s = T{};
    }

    /** What the cell remembers, without the constants. */
    void copyState(const TrappingCell& other) noexcept
    {
        mobile = other.mobile;
        free = other.free;
        slope = other.slope;
        extra = other.extra;
        quick = other.quick;

        for (int j = 0; j < traps; ++j)
            ladder[j] = other.ladder[j];
    }

    T process(T light) noexcept
    {
        // The loop waits for this answer, so it comes first, along the tangent of the balance between
        // free and bound electrons.
        const T arrived = taken * (light - free);
        const T now = larger(free + slope * arrived, T{});
        quick += quickStep * (p.quick * light * now - quick);
        const T answer = (now + extra) + quick;

        // Then exactly: of M mobile electrons n are free, M = n + B n / (n + K). Of the two ways to
        // write that root, the one that doesn't lose digits.
        mobile += arrived;
        const T beyond = mobile - (p.bound + p.boundHalf);
        const T root = magnitude(beyond) + squareRoot(beyond * beyond + 4.0 * p.boundHalf * mobile);
        free = pick(beyond > splat<T>(0.0), 0.5 * root, 2.0 * p.boundHalf * mobile / (root + 1.0e-300));

        // What the traps catch is what the mobile electrons lose.
        T caught{};

        for (int j = 0; j < traps; ++j)
        {
            const T net = smaller(take[j] * free, splat<T>(1.0)) * (capacity[j] - ladder[j]) - escape[j] * ladder[j];
            ladder[j] += net;
            caught += net;
        }

        const T target = p.sensitisation * free;
        extra = smaller(extra + gain * (target - extra), target);
        mobile = larger(mobile - caught, T{});
        setSlope();
        free = larger(free - slope * caught, T{});
        return answer;
    }

    /** As after minutes of music: the deep trap is full, everything else is empty. */
    void fillDeepTrap() noexcept
        requires withDeepTrap
    {
        ladder[traps - 1] = capacity[traps - 1];
    }

    /** The state as it would be with n free electrons and the balance to go with them. */
    void setFree(T n) noexcept
    {
        free = n;
        mobile = n + p.bound * n / (n + p.boundHalf);
        setSlope();
    }

    /** dn / dM */
    void setSlope() noexcept
    {
        const T inverse = 1.0 / (free + p.boundHalf);
        slope = 1.0 / (1.0 + p.bound * p.boundHalf * inverse * inverse);
    }

    Params p;
    T taken{}, gain{}, quickStep{};
    T capacity[traps]{}, escape[traps]{}, take[traps]{};
    T mobile{}, free{}, slope{}, extra{}, quick{}, ladder[traps]{};

private:
    struct
    {
        T taken{}, bound{}, capacity[slowTraps + 1]{};
    } fitted; ///< what setUnit() starts from
};
} // namespace eburklangleveler::dsp
