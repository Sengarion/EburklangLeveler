// SPDX-FileCopyrightText: 2026 Holtackers
// SPDX-License-Identifier: AGPL-3.0-only

// The analysis drawer: it never touches the sound, shows what is there, and opens and closes.

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include "Parameters.h"
#include "PluginEditor.h"
#include "TestPlayHead.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <memory>
#include <numbers>
#include <vector>

using Catch::Matchers::WithinAbs;
namespace params = eburklangleveler::params;
namespace dsp = eburklangleveler::dsp;

namespace
{
void set(EburklangLevelerProcessor& p, const char* id, float value)
{
    auto* parameter = p.getValueTreeState().getParameter(id);
    parameter->setValueNotifyingHost(parameter->convertTo0to1(value));
}

/** One block of a tone; the right channel at its own level. */
void play(EburklangLevelerProcessor& p, juce::AudioBuffer<float>& buffer, int& position, double hz, float left, float right, double rate,
          bool bypassed = false)
{
    juce::MidiBuffer midi;

    for (int i = 0; i < buffer.getNumSamples(); ++i, ++position)
    {
        const auto wave = static_cast<float>(std::sin(2.0 * std::numbers::pi * hz * position / rate));
        buffer.setSample(0, i, left * wave);
        buffer.setSample(1, i, right * wave);
    }

    if (bypassed)
        p.processBlockBypassed(buffer, midi);
    else
        p.processBlock(buffer, midi);
}

/** The curve's highest point within a semitone. */
float near(const std::array<float, eburklangleveler::ui::HarmonicsView::numPoints>& curve, double hz)
{
    float most = -200.0f;

    for (int i = 0; i < eburklangleveler::ui::HarmonicsView::numPoints; ++i)
        if (std::abs(std::log2(eburklangleveler::ui::HarmonicsView::pointHz(i) / hz)) < 1.0 / 12.0)
            most = std::max(most, curve[static_cast<std::size_t>(i)]);

    return most;
}
} // namespace

TEST_CASE("Watching the harmonics changes no sample, also while the oversampling changes", "[analysis]")
{
    eburklangleveler::test::TestPlayHead stopped;
    EburklangLevelerProcessor watched, plain;
    juce::AudioBuffer<float> a(2, 480), b(2, 480);
    int ahead = 0, behind = 0;
    bool same = true;

    for (auto* p : {&watched, &plain})
    {
        p->setPlayHead(&stopped);
        set(*p, params::peakReduction, 60.0f);
        p->prepareToPlay(48000.0, 480);
    }

    for (int block = 0; block < 400; ++block)
    {
        watched.setHarmonicsWanted(block % 50 > 10);

        if (block % 100 == 60)
            for (auto* p : {&watched, &plain})
                set(*p, params::oversampling, static_cast<float>(block / 100 % 3));

        play(watched, a, ahead, 300.0, 0.4f, 0.1f, 48000.0);
        play(plain, b, behind, 300.0, 0.4f, 0.1f, 48000.0);

        for (int ch = 0; ch < 2; ++ch)
            same = same && std::equal(a.getReadPointer(ch), a.getReadPointer(ch) + 480, b.getReadPointer(ch));
    }

    CHECK(same);
}

TEST_CASE("The harmonics view reads a tone's level and harmonics right", "[analysis]")
{
    const juce::ScopedJuceInitialiser_GUI gui;
    const double rate = GENERATE(44100.0, 48000.0, 96000.0, 192000.0);
    CAPTURE(rate);
    EburklangLevelerProcessor p;
    set(p, params::peakReduction, 50.0f);
    p.prepareToPlay(rate, 512);
    EburklangLevelerEditor editor(p);
    editor.getDrawer().setOpen(true, false);
    juce::AudioBuffer<float> buffer(2, 512);
    int position = 0;
    std::vector<float> out;

    while (position < static_cast<int>(1.5 * rate))
    {
        play(p, buffer, position, 1000.0, 0.5f, 0.5f, rate);
        out.insert(out.end(), buffer.getReadPointer(0), buffer.getReadPointer(0) + 512);
    }

    auto& view = editor.getDrawer().getHarmonics();
    view.updateNow();

    const auto heard = [&](double hz)
    {
        std::complex<double> sum;
        const int count = static_cast<int>(rate / 10.0);

        for (int i = 0; i < count; ++i)
            sum += static_cast<double>(out[out.size() - static_cast<std::size_t>(count - i)]) *
                   std::polar(1.0, -2.0 * std::numbers::pi * hz * i / rate);

        return static_cast<float>(20.0 * std::log10(2.0 * std::abs(sum) / count));
    };

    CHECK_THAT(near(view.getCleanDb(), 1000.0), WithinAbs(heard(1000.0), 1.5));
    CHECK_THAT(near(view.getAddedDb(), 2000.0), WithinAbs(heard(2000.0), 1.5));
    CHECK_THAT(near(view.getAddedDb(), 3000.0), WithinAbs(heard(3000.0), 1.5));
    CHECK(near(view.getCleanDb(), 2000.0) < -99.0f);
}

TEST_CASE("The history agrees with the meter; channels apart when separate; nothing while bypassed", "[analysis]")
{
    EburklangLevelerProcessor p;
    set(p, params::peakReduction, 60.0f);
    set(p, params::stereo, 1.0f);
    p.prepareToPlay(48000.0, 512);
    juce::AudioBuffer<float> buffer(2, 512);
    int position = 0;
    const auto last = [&](bool bypassed)
    {
        for (int block = 0; block < 300; ++block)
            play(p, buffer, position, 1000.0, 0.5f, 0.0f, 48000.0, bypassed);

        dsp::GainReductionHistory::Entry entry;
        REQUIRE(p.getHistory().readLatest(&entry, 1) == 1);
        return entry;
    };

    const auto working = last(false);
    CHECK(working.grDb[0] > 3.0f);
    CHECK_THAT(working.grDb[0], WithinAbs(-p.getGainReductionReading(), 0.3));
    CHECK_THAT(working.grDb[1], WithinAbs(0.0, 0.1));
    CHECK_THAT(working.inputPeak, WithinAbs(0.5, 0.01));

    set(p, params::mono, 1.0f); // one unit, on half the level: what is on one side only
    const auto one = last(false);
    CHECK_THAT(one.grDb[1], WithinAbs(one.grDb[0], 1e-6));
    CHECK(one.grDb[0] > 1.0f);
    CHECK(one.grDb[0] < working.grDb[0]);
    CHECK_THAT(one.inputPeak, WithinAbs(0.25, 0.01));

    const auto resting = last(true);
    CHECK_THAT(resting.grDb[0], WithinAbs(0.0, 1e-6));
    CHECK_THAT(resting.inputPeak, WithinAbs(0.5, 0.01));
}

TEST_CASE("The tab opens the drawer beneath the front; the title line picks the view; both are remembered", "[analysis]")
{
    const juce::ScopedJuceInitialiser_GUI gui;
    EburklangLevelerProcessor p;
    p.prepareToPlay(48000.0, 512);
    constexpr int low = EburklangLevelerEditor::baseHeight, high = EburklangLevelerEditor::openHeight;

    for (const int width : {600, 601, 800, 1037, 2000})
    {
        EburklangLevelerEditor editor(p);
        auto& drawer = editor.getDrawer();
        REQUIRE_FALSE(drawer.isOpen());
        const int closed = juce::roundToInt(width * low / 800.0), open = juce::roundToInt(width * high / 800.0);
        editor.setSize(width, closed);

        for (int round = 0; round < 5; ++round) // no size creeps in
        {
            drawer.setOpen(true, false);
            CHECK((editor.getWidth() == width && editor.getHeight() == open));
            CHECK((drawer.isVisible() && juce::exactlyEqual(drawer.getAmount(), 1.0f)));
            CHECK(p.areHarmonicsWanted());
            drawer.setOpen(false, false);
            CHECK((editor.getWidth() == width && editor.getHeight() == closed));
            CHECK_FALSE(drawer.isVisible());
            CHECK_FALSE(p.areHarmonicsWanted());
        }
    }

    {
        EburklangLevelerEditor editor(p);
        auto& drawer = editor.getDrawer();
        drawer.setOpen(true, false);
        drawer.getPageButton(1).onClick();
        CHECK((drawer.getPage() == 1 && drawer.getGainReduction().isVisible() && !drawer.getHarmonics().isVisible()));
        CHECK_FALSE(p.areHarmonicsWanted());
        drawer.setOpen(false, false);
        CHECK(drawer.getPage() == 1); // the view stays chosen while closed
        drawer.setOpen(true, false);
        drawer.getPageButton(0).onClick();
        CHECK(p.areHarmonicsWanted());

        editor.setSize(800, low); // a host that gives no more room: everything gets smaller instead
        const auto area = editor.getLocalArea(&drawer, drawer.getLocalBounds());
        CHECK(editor.getLocalBounds().contains(area));
        CHECK(area.getWidth() > 400);
    }

    CHECK_FALSE(p.areHarmonicsWanted()); // no interface, no work
    const std::unique_ptr<EburklangLevelerEditor> again(new EburklangLevelerEditor(p));
    CHECK((again->getDrawer().isOpen() && again->getDrawer().getPage() == 0));
    CHECK((again->getWidth() == 800 && again->getHeight() == high));
    CHECK(p.areHarmonicsWanted());
}

TEST_CASE("The drawer slides: the window grows first, and shrinks when it is in", "[analysis]")
{
    const juce::ScopedJuceInitialiser_GUI gui;
    EburklangLevelerProcessor p;
    p.prepareToPlay(48000.0, 512);
    EburklangLevelerEditor editor(p);
    auto& drawer = editor.getDrawer();
    int sizes = 0;
    const auto room = drawer.onRoom;
    drawer.onRoom = [&]
    {
        ++sizes;
        room();
    };
    juce::Button* tab = nullptr;

    for (auto* child : editor.getChildComponent(0)->getChildren())
        if (auto* one = dynamic_cast<eburklangleveler::ui::DrawerTab*>(child))
            tab = one;

    REQUIRE(tab != nullptr);
    CHECK(tab->getTooltip().isNotEmpty());
    const auto wait = [](int milliseconds)
    {
        for (int passed = 0; passed < milliseconds; passed += 10)
        {
            juce::Thread::sleep(10);
            juce::Timer::callPendingTimersSynchronously();
        }
    };

    tab->onClick();
    CHECK((drawer.isOpen() && juce::exactlyEqual(drawer.getAmount(), 0.0f)));
    CHECK(editor.getHeight() == EburklangLevelerEditor::openHeight);
    CHECK(tab->getTooltip().isEmpty());
    wait(400);
    CHECK(juce::exactlyEqual(drawer.getAmount(), 1.0f));

    tab->onClick();
    CHECK_FALSE(drawer.isOpen());
    CHECK(editor.getHeight() == EburklangLevelerEditor::openHeight); // until it is in
    tab->onClick(); // a change of mind
    wait(400);
    CHECK((drawer.isOpen() && juce::exactlyEqual(drawer.getAmount(), 1.0f) && sizes == 1));
    tab->onClick();
    wait(400);
    CHECK(juce::exactlyEqual(drawer.getAmount(), 0.0f));
    CHECK(editor.getHeight() == EburklangLevelerEditor::baseHeight);
    CHECK(sizes == 2); // one request to the host each way
}

// EburklangLevelerPluginTests "[load]": nanoseconds per stereo sample, the fastest of several passes
TEST_CASE("Processor load of the analysis (hidden)", "[.][load]")
{
    for (const int choice : {0, 1, 2})
        for (const bool wanted : {false, true})
        {
            EburklangLevelerProcessor p;
            set(p, params::peakReduction, 60.0f);
            set(p, params::oversampling, static_cast<float>(choice));
            p.prepareToPlay(48000.0, 512);
            p.setHarmonicsWanted(wanted);
            juce::AudioBuffer<float> buffer(2, 512);
            int position = 0;
            double best = 1.0e9;

            for (int pass = 0; pass < 40; ++pass)
            {
                const auto start = std::chrono::steady_clock::now();

                for (int block = 0; block < 40; ++block)
                    play(p, buffer, position, 300.0, 0.4f, 0.4f, 48000.0);

                best = std::min(best, std::chrono::duration<double, std::nano>(std::chrono::steady_clock::now() - start).count() / (40 * 512));
            }

            std::printf("%dx, harmonics %s: %.0f ns per sample, %.2f %% of real time\n", 2 << choice, wanted ? "shown" : "off", best,
                        best * 48000.0 * 1.0e-7);
        }
}
