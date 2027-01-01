// SPDX-FileCopyrightText: 2026 Holtackers
// SPDX-License-Identifier: AGPL-3.0-only

// The accuracy figures of docs/VALIDATION.md belong to the constants in tools/fit/params/e.txt. Measuring them again needs
// the recordings; that the model still is built from these constants can be checked without.

#include "dsp/FittedConstants.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <fstream>
#include <map>
#include <string>

using namespace eburklangleveler::dsp;

TEST_CASE("The shipped constants are the ones that were fitted and scored", "[constants]")
{
    std::map<std::string, double> fitted;
    std::ifstream file(EBURKLANGLEVELER_FITTED_PARAMETERS);
    std::string key;

    for (double value = 0.0; file >> key >> value;)
        if (key.rfind("u2.", 0) != 0) // the second unit's, not used by the model
            fitted[key] = value;

    REQUIRE(file.eof());

    const auto s = FittedConstants::sidechain<>();
    const auto c = FittedConstants::cell<>();
    const auto o = FittedConstants::output();
    std::map<std::string, double> shipped{
        {"limitohms", FittedConstants::limitOhms},
        {"scale", s.scale},
        {"driver", s.driverLimit},
        {"knee", s.driverKnee},
        {"asymmetry", s.asymmetry},
        {"nonohmic", s.nonOhmic},
        {"chargerate", s.chargeRate},
        {"highpass", s.highpassHz},
        {"shelfhz", s.shelfHz},
        {"shelfgain", s.shelfGain},
        {"lowpass", s.lowpassHz},
        {"cathodelift", s.cathodeLift},
        {"decay", c.decaySeconds},
        {"sensitisation", c.sensitisation},
        {"sensitisationseconds", c.sensitisationSeconds},
        {"ladder", c.ladderDensity},
        {"ladderslope", c.ladderSlope},
        {"ladderseconds", c.ladderSeconds},
        {"capture", c.capture},
        {"middledensity", c.middleDensity},
        {"middlecapture", c.middleCapture},
        {"middleseconds", c.middleSeconds},
        {"bound", c.bound},
        {"boundhalf", c.boundHalf},
        {"quick", c.quick},
        {"quickseconds", c.quickSeconds},
        {"coupling", o.couplingHz},
        {"rise10", o.riseAt10kDb},
        {"rise20", o.riseAt20kDb},
    };

    for (std::size_t i = 0; i < FittedConstants::peakReductionGain.size(); ++i)
        shipped["knob" + std::to_string(i + 2)] = FittedConstants::peakReductionGain[i];

    for (const auto& [name, value] : shipped)
    {
        INFO(name << ". After a new fit: export_constants.py, then score again (docs/DEEP_REDUCTION.md, docs/VALIDATION.md)");
        REQUIRE(fitted.count(name) == 1);
        CHECK_THAT(value, Catch::Matchers::WithinRel(fitted[name], 5.1e-6)); // the header has six digits
    }

    // Besides, the file has the deep trap (three values, left out of the model), the recordings' level in both modes, and
    // the dial positions 0 and 1, which showed no compression.
    CHECK(fitted.size() == shipped.size() + 7);
}
