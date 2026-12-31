// SPDX-FileCopyrightText: 2026 Holtackers
// SPDX-License-Identifier: AGPL-3.0-only

#pragma once

// Two or eight doubles that behave like one number, so the same template runs one model, both channels
// of a stereo signal, or eight parameter sets side by side (the fitting tool). Plain Clang/GCC vectors. No JUCE in
// Source/dsp/. The log and exp polynomials follow Eburklang TX's FastMath.h; LanesTests checks them
// against the maths library. Needs normal floating-point rules: don't build with -ffast-math.

#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <type_traits>

namespace eburklangleveler::dsp
{
typedef double Lanes __attribute__((vector_size(64)));
typedef std::int64_t LaneBits __attribute__((vector_size(64)));
inline constexpr int laneCount = 8;

/** Two channels at once: one register on ARM and x86. */
typedef double Pair __attribute__((vector_size(16)));
typedef std::int64_t PairBits __attribute__((vector_size(16)));

template <typename T>
concept Vector = std::is_same_v<T, Lanes> || std::is_same_v<T, Pair>;

/** Integers, and the results of comparisons, for each kind of number. */
template <typename T>
using BitsOf = std::conditional_t<std::is_same_v<T, double>, std::int64_t,
                                  std::conditional_t<std::is_same_v<T, Pair>, PairBits, LaneBits>>;

template <typename T>
inline T splat(double v) noexcept
{
    if constexpr (Vector<T>)
        return v - T{};
    else
        return v;
}

inline double pick(bool condition, double a, double b) noexcept { return condition ? a : b; }
inline Lanes pick(LaneBits condition, Lanes a, Lanes b) noexcept { return condition ? a : b; }
inline Pair pick(PairBits condition, Pair a, Pair b) noexcept { return condition ? a : b; }

inline bool all(bool condition) noexcept { return condition; }

template <typename Bits>
inline bool all(Bits condition) noexcept
{
    bool result = true;

    for (std::size_t k = 0; k < sizeof(Bits) / sizeof(std::int64_t); ++k)
        result = result && condition[k] != 0;

    return result;
}

/** The other channel of each. One channel has only itself. */
inline double swapped(double a) noexcept { return a; }
inline Pair swapped(Pair a) noexcept { return Pair{a[1], a[0]}; }

template <typename T>
inline T larger(T a, T b) noexcept { return pick(a > b, a, b); }

template <typename T>
inline T smaller(T a, T b) noexcept { return pick(a < b, a, b); }

template <typename T>
inline T magnitude(T a) noexcept { return pick(a < splat<T>(0.0), -a, a); }

inline double squareRoot(double v) noexcept { return std::sqrt(v); }

template <Vector T>
inline T squareRoot(T v) noexcept
{
#if __has_builtin(__builtin_elementwise_sqrt)
    return __builtin_elementwise_sqrt(v);
#else // before Clang 17
    for (std::size_t k = 0; k < sizeof(T) / sizeof(double); ++k)
        v[k] = std::sqrt(v[k]);

    return v;
#endif
}

inline double naturalLog(double v) noexcept { return std::log(v); }

/** ln v for normal positive values. */
template <Vector T>
inline T naturalLog(T v) noexcept
{
    using Bits = BitsOf<T>;
    constexpr std::int64_t rootHalf = 0x3fe6a09e667f3bcd, one = 0x3ff0000000000000;
    constexpr double magic = 6755399441055744.0; // 1.5 x 2^52: integer <-> double by addition
    const Bits bits = (Bits)v + (one - rootHalf);
    const T e = (T)(((bits >> 52) - 1023) + (std::int64_t)0x4338000000000000) - magic;
    const T m = (T)((bits & 0x000fffffffffffff) + rootHalf);
    const T s = (m - 1.0) / (m + 1.0), z = s * s, z2 = z * z, z4 = z2 * z2;
    const T p = (2.0 + z * (2.0 / 3)) + z2 * (2.0 / 5 + z * (2.0 / 7)) +
                    z4 * ((2.0 / 9 + z * (2.0 / 11)) + z2 * (2.0 / 13 + z * (2.0 / 15)));
    return e * 0.69314718055994530942 + s * p;
}

/** e^v, clamped to a range a double can hold. A power of two times a polynomial over half an octave
    either way: about twice as fast as the library's, for one value too. */
template <typename T>
inline T exponential(T v) noexcept
{
    using Bits = BitsOf<T>;
    constexpr double magic = 6755399441055744.0;
    const T scaled = smaller(larger(v * 1.4426950408889634074, splat<T>(-1000.0)), splat<T>(1000.0));
    const T t = scaled + magic;
    const T x = (scaled - (t - magic)) * 0.69314718055994530942, x2 = x * x, x4 = x2 * x2;
    const T p = (1.0 + x) + x2 * (1.0 / 2 + x * (1.0 / 6)) +
                x4 * ((1.0 / 24 + x * (1.0 / 120)) + x2 * (1.0 / 720 + x * (1.0 / 5040))) +
                x4 * x4 * ((1.0 / 40320 + x * (1.0 / 362880)) + x2 * (1.0 / 3628800));
    // Shifted as unsigned numbers would be: the bits above the exponent fall off the top.
    return p * std::bit_cast<T>((std::bit_cast<Bits>(t) + 1023) << 52);
}
} // namespace eburklangleveler::dsp
