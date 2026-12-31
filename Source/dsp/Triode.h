// SPDX-FileCopyrightText: 2026 Holtackers
// SPDX-License-Identifier: AGPL-3.0-only

#pragma once

// Koren's triode equation and a common-cathode stage without a cathode bypass capacitor, as both
// halves of the 12AX7 in the 1966 schematic's output amplifier are. No JUCE in Source/dsp/.

#include <algorithm>
#include <cmath>

namespace eburklangleveler::dsp
{
/** Koren's model with his 12AX7 values (docs/CIRCUIT.md, sources). */
struct Koren12AX7
{
    static constexpr double mu = 100.0, ex = 1.4, kg1 = 1060.0, kp = 600.0, kvb = 300.0;

    static double plateAmps(double gridToCathode, double plateToCathode) noexcept
    {
        if (plateToCathode <= 0.0)
            return 0.0;

        const double inner =
            kp * (1.0 / mu + gridToCathode / std::sqrt(kvb + plateToCathode * plateToCathode));
        const double soft = inner > 0.0 ? inner + std::log1p(std::exp(-inner))
                                        : std::log1p(std::exp(inner));
        const double e1 = plateToCathode / kp * soft;
        return 2.0 * std::pow(e1, ex) / kg1;
    }
};

/** One stage at rest and under signal. */
struct TriodeStage
{
    double supplyVolts;       ///< at the top of the plate resistor
    double plateOhms;         ///< for the operating point
    double cathodeOhms;
    double nextGridLeakOhms;  ///< loads the plate for signals, through the coupling capacitor
    double cathodeBiasVolts = 0.0; ///< DC added at the cathode by the feedback network

    double restAmps = 0.0;

    /** Finds the operating point. */
    void settle() noexcept
    {
        restAmps = solve(
            [this](double i)
            {
                const double vk = cathodeBiasVolts + cathodeOhms * i;
                return Koren12AX7::plateAmps(-vk, supplyVolts - plateOhms * i - vk);
            });
    }

    double restPlateVolts() const noexcept { return supplyVolts - plateOhms * restAmps; }
    double restCathodeVolts() const noexcept { return cathodeBiasVolts + cathodeOhms * restAmps; }

    /** Change in plate voltage for a grid signal and a signal voltage in series with the cathode. */
    double plateSwing(double grid, double cathode) const noexcept
    {
        const double load = plateOhms * nextGridLeakOhms / (plateOhms + nextGridLeakOhms);
        const double vk0 = restCathodeVolts(), vp0 = restPlateVolts();
        const double amps = solve(
            [&](double i)
            {
                const double vk = vk0 + cathode + cathodeOhms * (i - restAmps);
                return Koren12AX7::plateAmps(grid - vk, vp0 - load * (i - restAmps) - vk);
            });
        return -load * (amps - restAmps);
    }

private:
    /** The current where i = f(i), f falling: bisection, for tables only, never per sample. */
    template <typename F>
    double solve(F&& f) const noexcept
    {
        double lo = 0.0, hi = 0.02;

        for (int n = 0; n < 60; ++n)
        {
            const double mid = 0.5 * (lo + hi);
            (f(mid) > mid ? lo : hi) = mid;
        }

        return 0.5 * (lo + hi);
    }
};
} // namespace eburklangleveler::dsp
