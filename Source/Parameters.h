// SPDX-FileCopyrightText: 2026 Holtackers
// SPDX-License-Identifier: AGPL-3.0-only

#pragma once

// Parameter IDs, ranges, defaults and value texts.
//
// FINAL since version 0.1.0: never rename an ID, reorder the
// choices or change a version hint: hosts store them in sessions, and CLAP hashes the ID strings.

#include <juce_audio_processors/juce_audio_processors.h>

#include <cmath>
#include <functional>
#include <memory>

namespace eburklangleveler::params
{
inline constexpr auto peakReduction = "peakReduction";
inline constexpr auto gain = "gain";
inline constexpr auto mode = "mode";
inline constexpr auto stereo = "stereo";
inline constexpr auto meter = "meter";
inline constexpr auto oversampling = "oversampling";

/** Since 0.3.0. A switch of its own, not a third choice of `stereo`: VST3 hosts keep automation as 0 to 1, where a third
    choice would turn every "Dual-Mono" (1) in existing projects into "Mono". */
inline constexpr auto mono = "mono";

/** Since 0.3.0, in percent: how far this instance's two units differ from the fitted model (dsp/UnitVariations.h). 0 is the
    model as it was before, and what a project saved without this parameter opens with. */
inline constexpr auto tolerance = "tolerance";

/** Every ID, in layout order. New ones go to the end. */
inline constexpr const char* allIds[] = {peakReduction, gain, mode, stereo, meter, oversampling, mono, tolerance};

inline constexpr int versionHint = 1, versionHint030 = 2;

/** Choice indices. Never append one to an automatable choice (see `mono`). */
enum class Mode
{
    Compress = 0,
    Limit
};

/** Linked: both channels are reduced alike, by the mean of the two (the original's link). DualMono was called "Separate" up to
    0.2.1. */
enum class Stereo
{
    Linked = 0,
    DualMono
};

enum class Meter
{
    GainReduction = 0,
    Output
};

/** There is no "off": the light loop needs at least 2x (docs/ARCHITECTURE.md). */
enum class Oversampling
{
    x2 = 0,
    x4,
    x8
};

/** The dial's own numbers, 0 to 100. dsp::sidechainGain() counts the same dial from 0 to 10. */
inline constexpr float peakReductionMax = 100.0f;
inline constexpr float peakReductionDefault = 0.0f;

/** In dB, input to output without gain reduction; the original's dial has no scale in dB. Its most is
    40 dB (the manual's figure). */
inline constexpr float gainMinDb = -20.0f;
inline constexpr float gainMaxDb = 40.0f;
inline constexpr float gainDefaultDb = 0.0f;

inline constexpr float toleranceDefault = 100.0f;

inline juce::StringArray modeChoices() { return {"Compress", "Limit"}; }
inline juce::StringArray stereoChoices() { return {"Linked", "Dual-Mono"}; }
inline juce::StringArray meterChoices() { return {"Gain Reduction", "Output"}; }
inline juce::StringArray oversamplingChoices() { return {"2x", "4x", "8x"}; }

/** Units are part of the text (CLAP shows no labels). Text to value reads the leading number. */
inline juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout()
{
    using juce::String;

    const auto withText = [](std::function<String(float)> format)
    {
        return juce::AudioParameterFloatAttributes()
            .withStringFromValueFunction([f = std::move(format)](float v, int) { return f(v); })
            .withValueFromStringFunction([](const String& text) { return text.trimStart().getFloatValue(); });
    };
    const auto decimal = [](float v)
    {
        const float rounded = std::round(v * 10.0f) / 10.0f;
        return String(std::abs(rounded) < 0.05f ? 0.0f : rounded, 1); // never "-0.0"
    };

    juce::AudioProcessorValueTreeState::ParameterLayout layout;

    const auto addFloat = [&](const char* id, const char* name, float least, float most, float start,
                              const juce::AudioParameterFloatAttributes& attributes, int hint = versionHint)
    {
        layout.add(std::make_unique<juce::AudioParameterFloat>(
            juce::ParameterID{id, hint}, name, juce::NormalisableRange<float>{least, most}, start,
            attributes));
    };
    const auto addChoice = [&](const char* id, const char* name, const juce::StringArray& choices, int start,
                               bool automatable)
    {
        layout.add(std::make_unique<juce::AudioParameterChoice>(
            juce::ParameterID{id, versionHint}, name, choices, start,
            juce::AudioParameterChoiceAttributes().withAutomatable(automatable)));
    };

    addFloat(peakReduction, "Peak Reduction", 0.0f, peakReductionMax, peakReductionDefault, withText(decimal));
    addFloat(gain, "Gain", gainMinDb, gainMaxDb, gainDefaultDb,
             withText([decimal](float v) { return (v >= 0.05f ? "+" : "") + decimal(v) + " dB"; }));
    addChoice(mode, "Mode", modeChoices(), static_cast<int>(Mode::Compress), true);
    addChoice(stereo, "Stereo", stereoChoices(), static_cast<int>(Stereo::Linked), true);
    addChoice(meter, "Meter", meterChoices(), static_cast<int>(Meter::GainReduction), false);
    addChoice(oversampling, "Oversampling", oversamplingChoices(), static_cast<int>(Oversampling::x4), false);
    layout.add(std::make_unique<juce::AudioParameterBool>(
        juce::ParameterID{mono, versionHint030}, "Mono", false,
        juce::AudioParameterBoolAttributes()
            .withStringFromValueFunction([](bool on, int) { return String(on ? "On" : "Off"); })
            .withValueFromStringFunction([](const String& text) { return text.trim().equalsIgnoreCase("on") || text.getIntValue() != 0; })));
    addFloat(tolerance, "Tolerance", 0.0f, 100.0f, toleranceDefault,
             withText([](float v) { return String(juce::roundToInt(v)) + " %"; }), versionHint030);
    return layout;
}
} // namespace eburklangleveler::params
