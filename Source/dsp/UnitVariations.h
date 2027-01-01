// SPDX-FileCopyrightText: 2026 Holtackers
// SPDX-License-Identifier: AGPL-3.0-only

#pragma once

// 25 units that differ a little from the fitted model, as real ones differ from each other. Taken over from
// Eburklang Opto (its dsp/UnitVariations.h), with this model's own characteristics. No JUCE in Source/dsp/.
//
// DESIGN VALUES, NOT A FIT AND NOT MEASURED: two hardware units were recorded, which shows that units differ in
// light sensitivity, recovery, R7 and distortion (docs/DEEP_REDUCTION.md), but not by how much they usually do.

#include <array>
#include <cstddef>

namespace eburklangleveler::dsp
{
/** What one unit has of its own, as factors on the fitted model's values. */
struct UnitCharacter
{
    double lightSensitivity = 1.0; ///< the conductance the photocell settles at for the same light
    double cellTime = 1.0;         ///< the free electrons' time constant: attack and the first part of the release
    double onset = 1.0;            ///< the bound electrons a dark cell takes up first: the first milliseconds of an attack
    double trapDensity = 1.0;      ///< how much the traps hold: the slow part of the release
    double limitOhms = 1.0;        ///< R7, heard in Limit only
    double tubeDrive = 1.0;        ///< the output amplifier's drive, at the same small-signal gain
    double cellBend = 1.0;         ///< how far the photocell is from a plain resistor (third harmonic)
};

struct UnitVariations
{
    static constexpr int count = 25;
    static constexpr int maxLevel = 12;

    /** The most a unit differs from the fitted model, as a fraction, in UnitCharacter's order. None of it changes
        the gain of a small signal, so the channels stay balanced while nothing is reduced and the tubes aren't
        overdriven: deep in saturation tubeDrive changes the level too, as in real tubes. */
    static constexpr std::array<double, 7> range{0.03, 0.07, 0.07, 0.08, 0.10, 0.15, 0.45};

    /** FINAL: saved projects name a unit by its row, so never change or reorder one. Every column holds each level
        from -12 to 12 once, so the average unit is the fitted model; the order keeps the units far apart and the
        columns uncorrelated. */
    static constexpr std::array<std::array<int, 7>, count> levels{{
        {5, -12, -4, 7, 9, -9, 4},
        {7, -10, -3, -8, -12, 1, -1},
        {-10, -2, 1, 3, -2, -10, 11},
        {-4, 8, -9, -1, -6, 7, 10},
        {10, 6, 6, 10, 7, -8, -4},
        {9, 2, -12, 4, 11, 11, 5},
        {8, -11, 11, 2, -7, -1, -10},
        {-8, 11, -11, 0, -3, -3, -9},
        {3, 3, 0, 12, -10, -6, -2},
        {-1, -1, -5, 1, 1, 9, -12},
        {12, 12, -1, -2, -1, 4, -7},
        {-7, -9, -6, -7, 2, 2, 6},
        {2, -4, -10, -9, 10, -4, -11},
        {0, -5, 12, -11, 0, 6, -5},
        {-12, -8, 3, 5, -8, 10, -3},
        {-9, 5, 4, -6, 5, 12, 3},
        {6, -7, -7, 9, -5, 5, 8},
        {-3, -6, 9, -3, 12, -2, 9},
        {-11, -3, -2, 6, 6, -7, -8},
        {-2, 0, -8, -4, -11, -12, 0},
        {4, 7, 7, 8, -4, 3, 12},
        {-6, 4, 10, 11, 4, 8, -6},
        {11, 1, 2, -12, 3, 0, 7},
        {1, 9, 8, -10, -9, -5, 2},
        {-5, 10, 5, -5, 8, -11, 1},
    }};
};

/** Unit `index` (0 to 24) at Tolerance `amount` (0 to 1). At 0 every factor is exactly 1. */
constexpr UnitCharacter unitCharacter(int index, double amount) noexcept
{
    using V = UnitVariations;
    const auto& level = V::levels[static_cast<std::size_t>(index)];
    const auto factor = [&](std::size_t i) { return 1.0 + amount * V::range[i] * level[i] / static_cast<double>(V::maxLevel); };
    return {factor(0), factor(1), factor(2), factor(3), factor(4), factor(5), factor(6)};
}

/** A plugin instance's two units: `first` on the left, on a mono track and in Mono, `second` on the right. Always two
    different ones. */
struct UnitPair
{
    int first = 0, second = 1;

    constexpr bool isValid() const noexcept
    {
        return first >= 0 && first < UnitVariations::count && second >= 0 && second < UnitVariations::count && first != second;
    }

    friend constexpr bool operator==(const UnitPair&, const UnitPair&) = default;
};
} // namespace eburklangleveler::dsp
