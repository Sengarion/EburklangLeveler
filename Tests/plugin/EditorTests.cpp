// SPDX-FileCopyrightText: 2026 Holtackers
// SPDX-License-Identifier: AGPL-3.0-only

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include "Parameters.h"
#include "PluginEditor.h"

#include <cmath>
#include <cstdlib>
#include <functional>
#include <vector>

using Catch::Matchers::WithinAbs;
namespace params = lustreleveler::params;

namespace
{
template <typename Type>
std::vector<Type*> all(juce::Component& root)
{
    std::vector<Type*> found;
    const std::function<void(juce::Component&)> look = [&](juce::Component& c)
    {
        if (auto* one = dynamic_cast<Type*>(&c))
            found.push_back(one);

        for (auto* child : c.getChildren())
            look(*child);
    };
    look(root);
    return found;
}
} // namespace

TEST_CASE("The interface moves the parameters and follows them", "[editor]")
{
    const juce::ScopedJuceInitialiser_GUI gui;
    LustreLevelerProcessor p;
    const std::unique_ptr<juce::AudioProcessorEditor> editor(p.createEditor());
    auto& state = p.getValueTreeState();

    const auto sliders = all<juce::Slider>(*editor);
    REQUIRE(sliders.size() == 2);

    for (auto* slider : sliders)
    {
        const auto* id = slider->getTitle() == "Gain" ? params::gain : params::peakReduction;
        slider->setValue(12.0, juce::sendNotificationSync);
        CHECK_THAT(state.getRawParameterValue(id)->load(), WithinAbs(12.0, 1e-3));
    }

    const auto buttons = all<juce::TextButton>(*editor);
    REQUIRE(buttons.size() == 9);

    for (auto* button : buttons)
    {
        button->onClick();
        CHECK(button->getToggleState());
    }

    CHECK_THAT(state.getRawParameterValue(params::mode)->load(), WithinAbs(1.0, 0.0));
    CHECK_THAT(state.getRawParameterValue(params::meter)->load(), WithinAbs(1.0, 0.0));
    CHECK_THAT(state.getRawParameterValue(params::oversampling)->load(), WithinAbs(2.0, 0.0));
}

TEST_CASE("The needle: 0 dB of reduction on 0, half the voltage at half the way", "[editor]")
{
    CHECK_THAT(VuMeter::place(-20.0f), WithinAbs(0.0, 1e-6));
    CHECK_THAT(VuMeter::place(3.0f), WithinAbs(1.0, 1e-6));
    CHECK(VuMeter::place(0.0f) > 0.65f);
    CHECK(VuMeter::place(0.0f) < 0.72f);
    CHECK(VuMeter::place(-200.0f) < 0.0f); // on its stop
}

// LUSTRELEVELER_SNAPSHOT=<file.png> LustreLevelerPluginTests "[snapshot]"
TEST_CASE("Snapshot of the interface (hidden)", "[.][snapshot]")
{
    const char* path = std::getenv("LUSTRELEVELER_SNAPSHOT");
    REQUIRE(path != nullptr);
    const juce::ScopedJuceInitialiser_GUI gui;
    LustreLevelerProcessor p;
    p.prepareToPlay(48000.0, 512);
    auto* dial = p.getValueTreeState().getParameter(params::peakReduction);
    dial->setValueNotifyingHost(0.6f);
    juce::AudioBuffer<float> buffer(2, 512);
    juce::MidiBuffer midi;

    for (int block = 0; block < 300; ++block)
    {
        for (int ch = 0; ch < 2; ++ch)
            for (int i = 0; i < 512; ++i)
                buffer.setSample(ch, i, 0.18f * std::sin(0.06f * static_cast<float>(i + 512 * block)));

        p.processBlock(buffer, midi);
    }

    const std::unique_ptr<juce::AudioProcessorEditor> editor(p.createEditor());

    for (auto* meter : all<VuMeter>(*editor))
        meter->update();

    const auto image = editor->createComponentSnapshot(editor->getLocalBounds(), true, 2.0f);
    const juce::File file(juce::String::fromUTF8(path));
    file.deleteFile();
    juce::FileOutputStream stream(file);
    REQUIRE(juce::PNGImageFormat().writeImageToStream(image, stream));
}
