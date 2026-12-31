// SPDX-FileCopyrightText: 2026 Holtackers
// SPDX-License-Identifier: AGPL-3.0-only

#pragma once

// Eight doubles that behave like one number, so the same template runs one model or eight side by
// side (the fitting tool runs eight parameter sets at once). Plain Clang/GCC vectors. No JUCE in
// Source/dsp/. The log and exp polynomials follow Lustre TX's FastMath.h; LanesTests checks them
// against the maths library. Needs normal floating-point rules: don't build with -ffast-math.

#include <cmath>
#include <cstdint>

namespace lustreleveler::dsp
{
typedef double Lanes __attribute__((vector_size(64)));
typedef std::int64_t LaneBits __attribute__((vector_size(64)));
inline constexpr int laneCount = 8;

template <typename T>
inline T splat(double v) noexcept
{
    if constexpr (requires(T t) { t[0]; })
        return T{v, v, v, v, v, v, v, v};
    else
        return v;
}

inline double pick(bool condition, double a, double b) noexcept { return condition ? a : b; }
inline Lanes pick(LaneBits condition, Lanes a, Lanes b) noexcept { return condition ? a : b; }

template <typename T>
inline T larger(T a, T b) noexcept { return pick(a > b, a, b); }

template <typename T>
inline T smaller(T a, T b) noexcept { return pick(a < b, a, b); }

template <typename T>
inline T magnitude(T a) noexcept { return pick(a < splat<T>(0.0), -a, a); }

inline double squareRoot(double v) noexcept { return std::sqrt(v); }
inline Lanes squareRoot(Lanes v) noexcept { return __builtin_elementwise_sqrt(v); }

inline double naturalLog(double v) noexcept { return std::log(v); }
inline double exponential(double v) noexcept { return std::exp(v); }

/** ln v for normal positive values. */
inline Lanes naturalLog(Lanes v) noexcept
{
    constexpr std::int64_t rootHalf = 0x3fe6a09e667f3bcd, one = 0x3ff0000000000000;
    constexpr double magic = 6755399441055744.0; // 1.5 x 2^52: integer <-> double by addition
    const LaneBits bits = (LaneBits)v + (one - rootHalf);
    const Lanes e = (Lanes)(((bits >> 52) - 1023) + (std::int64_t)0x4338000000000000) - magic;
    const Lanes m = (Lanes)((bits & 0x000fffffffffffff) + rootHalf);
    const Lanes s = (m - 1.0) / (m + 1.0), z = s * s, z2 = z * z, z4 = z2 * z2;
    const Lanes p = (2.0 + z * (2.0 / 3)) + z2 * (2.0 / 5 + z * (2.0 / 7)) +
                    z4 * ((2.0 / 9 + z * (2.0 / 11)) + z2 * (2.0 / 13 + z * (2.0 / 15)));
    return e * 0.69314718055994530942 + s * p;
}

/** e^v, clamped to a range a double can hold. */
inline Lanes exponential(Lanes v) noexcept
{
    constexpr double magic = 6755399441055744.0;
    const Lanes scaled = smaller(larger(v * 1.4426950408889634074, splat<Lanes>(-1000.0)),
                                 splat<Lanes>(1000.0));
    const Lanes t = scaled + magic;
    const Lanes x = (scaled - (t - magic)) * 0.69314718055994530942, x2 = x * x, x4 = x2 * x2;
    const Lanes p = (1.0 + x) + x2 * (1.0 / 2 + x * (1.0 / 6)) +
                    x4 * ((1.0 / 24 + x * (1.0 / 120)) + x2 * (1.0 / 720 + x * (1.0 / 5040))) +
                    x4 * x4 * ((1.0 / 40320 + x * (1.0 / 362880)) + x2 * (1.0 / 3628800));
    return p * (Lanes)(((LaneBits)t + 1023) << 52);
}
} // namespace lustreleveler::dsp
