// SPDX-FileCopyrightText: 2026 Holtackers
// SPDX-License-Identifier: AGPL-3.0-only

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include "Parameters.h"
#include "PluginEditor.h"
#include "TestPlayHead.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <functional>
#include <utility>
#include <vector>

using Catch::Matchers::WithinAbs;
namespace params = eburklangleveler::params;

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
    EburklangLevelerProcessor p;
    const std::unique_ptr<juce::AudioProcessorEditor> editor(p.createEditor());
    auto& state = p.getValueTreeState();

    const auto sliders = all<juce::Slider>(*editor);
    REQUIRE(sliders.size() == 3);

    for (auto* slider : sliders)
    {
        const auto* id = slider->getTitle() == "Gain"        ? params::gain
                         : slider->getTitle() == "Tolerance" ? params::tolerance
                                                             : params::peakReduction;
        slider->setValue(12.0, juce::sendNotificationSync);
        CHECK_THAT(state.getRawParameterValue(id)->load(), WithinAbs(12.0, 1e-3));
    }

    const auto buttons = all<juce::TextButton>(*editor);
    REQUIRE(buttons.size() == 11);

    for (auto* button : buttons)
    {
        const auto units = p.getUnits();
        button->onClick();
        const bool redraws = button->getButtonText() == "REDRAW";
        CHECK(button->getToggleState() != redraws);
        CHECK((p.getUnits() == units) != redraws);
    }

    CHECK_THAT(state.getRawParameterValue(params::mode)->load(), WithinAbs(1.0, 0.0));
    CHECK_THAT(state.getRawParameterValue(params::meter)->load(), WithinAbs(1.0, 0.0));
    CHECK_THAT(state.getRawParameterValue(params::oversampling)->load(), WithinAbs(2.0, 0.0));

    // MONO is a switch of its own: it alone is lit, keeps the choice beneath it, and a click on a choice ends it.
    const auto named = [&](const char* text)
    { return *std::find_if(buttons.begin(), buttons.end(), [&](auto* b) { return b->getButtonText() == text; }); };
    const auto values = [&]
    { return std::pair(state.getRawParameterValue(params::stereo)->load(), state.getRawParameterValue(params::mono)->load()); };
    const auto lit = [&]
    { return std::array{named("LINKED")->getToggleState(), named("DUAL-MONO")->getToggleState(), named("MONO")->getToggleState()}; };
    CHECK(values() == std::pair(1.0f, 1.0f));
    CHECK(lit() == std::array{false, false, true});
    named("DUAL-MONO")->onClick();
    CHECK(values() == std::pair(1.0f, 0.0f));
    CHECK(lit() == std::array{false, true, false});
    named("MONO")->onClick();
    named("LINKED")->onClick();
    CHECK(values() == std::pair(0.0f, 0.0f));
    CHECK(lit() == std::array{true, false, false});
    state.getParameter(params::mono)->setValueNotifyingHost(1.0f); // from the host
    CHECK(lit() == std::array{false, false, true});

    // The front says which units these are; in Mono only the first is at work.
    const auto says = [&](const juce::String& text)
    {
        dynamic_cast<EburklangLevelerEditor&>(*editor).update();
        const auto labels = all<juce::Label>(*editor);
        return std::any_of(labels.begin(), labels.end(), [&](auto* label) { return label->getText() == text; });
    };
    const auto first = juce::String(p.getUnits().first + 1), second = juce::String(p.getUnits().second + 1);
    CHECK(says("UNIT " + first));
    named("LINKED")->onClick();
    CHECK(says("UNITS " + first + " / " + second));
}

TEST_CASE("The needle: 0 dB of reduction on 0, half the voltage at half the way", "[editor]")
{
    CHECK_THAT(VuMeter::place(-20.0f), WithinAbs(0.0, 1e-6));
    CHECK_THAT(VuMeter::place(3.0f), WithinAbs(1.0, 1e-6));
    CHECK(VuMeter::place(0.0f) > 0.65f);
    CHECK(VuMeter::place(0.0f) < 0.72f);
    CHECK(VuMeter::place(-200.0f) < 0.0f); // on its stop
}

TEST_CASE("The oversampling that runs, waits or is held back by the sample rate is told apart", "[editor]")
{
    using Status = EburklangLevelerProcessor::OversamplingStatus;
    const auto say = [](int requested, int allowed, int running, double rate, Status::Waiting waiting)
    { return EburklangLevelerEditor::describe({requested, allowed, running, rate, waiting}); };

    CHECK(say(4, 4, 4, 48000.0, Status::Waiting::Nothing).isEmpty());
    CHECK(say(8, 4, 4, 96000.0, Status::Waiting::Nothing) == "Running at 4x\nthe most at 96 kHz");
    CHECK(say(8, 2, 2, 176400.0, Status::Waiting::Nothing) == "Running at 2x\nthe most at 176.4 kHz");
    CHECK(say(8, 1, 1, 384000.0, Status::Waiting::Nothing) == "Running at 1x\nthe most at 384 kHz");
    CHECK(say(8, 8, 4, 48000.0, Status::Waiting::Playback) == "Running at 4x\n8x when playback stops");
    CHECK(say(8, 4, 2, 96000.0, Status::Waiting::Playback) == "Running at 2x, 4x when playback stops\n4x is the most at 96 kHz");
    CHECK(say(8, 8, 8, 0.0, Status::Waiting::Nothing).isEmpty());
}

TEST_CASE("The processor knows what its oversampling waits for", "[editor]")
{
    using Waiting = EburklangLevelerProcessor::OversamplingStatus::Waiting;
    eburklangleveler::test::TestPlayHead transport;
    EburklangLevelerProcessor p;
    p.setPlayHead(&transport);
    p.prepareToPlay(96000.0, 256);
    juce::AudioBuffer<float> buffer(2, 256);
    juce::MidiBuffer midi;
    const auto run = [&](bool playing, bool known, int blocks)
    {
        transport.playing = playing;
        transport.known = known;

        for (int i = 0; i < blocks; ++i)
        {
            buffer.clear();
            p.processBlock(buffer, midi);
        }

        return p.getOversamplingStatus();
    };
    auto* choice = p.getValueTreeState().getParameter(params::oversampling);

    choice->setValueNotifyingHost(1.0f); // 8x: 4x is the most here, and runs already
    auto status = run(true, true, 1);
    CHECK((status.requested == 8 && status.allowed == 4 && status.running == 4 && status.waiting == Waiting::Nothing));

    choice->setValueNotifyingHost(0.0f);
    status = run(true, true, 1);
    CHECK((status.requested == 2 && status.allowed == 2 && status.running == 4 && status.waiting == Waiting::Playback));
    CHECK(run(true, false, 1).waiting == Waiting::Restart);
    CHECK(run(false, true, 1).waiting == Waiting::Handoff);
    status = run(false, true, 200);
    CHECK((status.running == 2 && status.waiting == Waiting::Nothing));
}

// EBURKLANGLEVELER_SNAPSHOT=<file.png> EburklangLevelerPluginTests "[snapshot]"
TEST_CASE("Snapshot of the interface (hidden)", "[.][snapshot]")
{
    const char* path = std::getenv("EBURKLANGLEVELER_SNAPSHOT");
    REQUIRE(path != nullptr);
    const juce::ScopedJuceInitialiser_GUI gui;
    EburklangLevelerProcessor p;
    const char* rate = std::getenv("EBURKLANGLEVELER_SNAPSHOT_RATE"); // 96000 shows the longest status text
    p.prepareToPlay(rate != nullptr ? std::atof(rate) : 48000.0, 512);

    if (rate != nullptr)
    {
        p.getValueTreeState().getParameter(params::oversampling)->setValueNotifyingHost(0.0f);
        p.prepareToPlay(std::atof(rate), 512);
        p.getValueTreeState().getParameter(params::oversampling)->setValueNotifyingHost(1.0f);
    }

    if (const char* tolerance = std::getenv("EBURKLANGLEVELER_SNAPSHOT_TOLERANCE")) // 0 to 1
        p.getValueTreeState().getParameter(params::tolerance)->setValueNotifyingHost(static_cast<float>(std::atof(tolerance)));

    auto* dial = p.getValueTreeState().getParameter(params::peakReduction);
    dial->setValueNotifyingHost(0.6f);
    juce::AudioBuffer<float> buffer(2, 512);
    juce::MidiBuffer midi;

    int position = 0;
    const auto play = [&](int blocks) // notes that come and go
    {
        for (int block = 0; block < blocks; ++block)
        {
            for (int i = 0; i < 512; ++i, ++position)
            {
                const float level = 0.06f + 0.30f * std::exp(-static_cast<float>(position % 36000) / 12000.0f);
                const float sample = level * std::sin(0.02f * static_cast<float>(position % 314159));
                buffer.setSample(0, i, sample);
                buffer.setSample(1, i, sample);
            }

            p.processBlock(buffer, midi);
        }
    };
    play(900);

    const std::unique_ptr<juce::AudioProcessorEditor> editor(p.createEditor());

    for (auto* meter : all<VuMeter>(*editor))
        meter->update();

    const char* page = std::getenv("EBURKLANGLEVELER_SNAPSHOT_PAGE"); // 0 harmonics, 1 gain reduction
    const char* size = std::getenv("EBURKLANGLEVELER_SNAPSHOT_SCALE"); // pixels per unit

    if (page != nullptr)
    {
        auto& leveler = dynamic_cast<EburklangLevelerEditor&>(*editor);
        leveler.getDrawer().setPage(std::atoi(page));
        leveler.getDrawer().setOpen(true, false);
        play(200);
        leveler.getDrawer().getHarmonics().updateNow();
        leveler.getDrawer().getGainReduction().updateNow();
    }

    const auto image = editor->createComponentSnapshot(editor->getLocalBounds(), true, size != nullptr ? static_cast<float>(std::atof(size)) : 2.0f);
    const juce::File file(juce::String::fromUTF8(path));
    file.deleteFile();
    juce::FileOutputStream stream(file);
    REQUIRE(juce::PNGImageFormat().writeImageToStream(image, stream));
}
