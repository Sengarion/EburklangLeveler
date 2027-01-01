// SPDX-FileCopyrightText: 2026 Holtackers
// SPDX-License-Identifier: AGPL-3.0-only

#pragma once

#include "AnalysisDrawer.h"
#include "Pictures.h"
#include "PluginLayout.h"
#include "PluginProcessor.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <memory>
#include <vector>

/** Colours, knobs and buttons: the pictures, and on them whatever moves or is lettered. */
class LevelerLook : public juce::LookAndFeel_V4
{
public:
    LevelerLook();

    void drawRotarySlider(juce::Graphics&, int x, int y, int width, int height, float position,
                          float startAngle, float endAngle, juce::Slider&) override;
    void drawButtonBackground(juce::Graphics&, juce::Button&, const juce::Colour&, bool over, bool down) override;
    void drawButtonText(juce::Graphics&, juce::TextButton&, bool over, bool down) override;

    /** A bar: a button's cap, lit as far as it is set, with the slider's title and value on it. */
    void drawLinearSlider(juce::Graphics&, int x, int y, int width, int height, float position, float least, float most,
                          juce::Slider::SliderStyle, juce::Slider&) override;
    juce::Label* createSliderTextBox(juce::Slider&) override;

    Pictures& getPictures() noexcept { return pictures; }

    /** Which picture of a knob shows its flutes turned by this angle. */
    static int knobStep(float angle) noexcept;

    static const juce::Colour panel, panelEdge, ink, brass, face, faceInk, warning;

private:
    /** The front with its lamps on, where this component lies. */
    void drawLit(juce::Graphics&, const juce::Component&, float opacity);

    Pictures pictures;
};

/** A VU meter: 0 VU is -18 dBFS. For gain reduction the needle rests on 0 and falls with it. */
class VuMeter : public juce::Component, public juce::SettableTooltipClient
{
public:
    VuMeter(EburklangLevelerProcessor&, Pictures&);

    void paint(juce::Graphics&) override;

    /** Reads the processor; repaints if the needle has moved. */
    void update();

    /** Where the needle stands, 0 (-20 VU) to 1 (+3 VU): in proportion to the voltage, as a real one. */
    static float place(float vu) noexcept;

    float getVu() const noexcept { return vu; }

private:
    EburklangLevelerProcessor& processor;
    Pictures& pictures;
    std::atomic<float>& which;
    float vu = -100.0f;
    bool showsOutput = false;
};

/** A push button of the front; its bounds are the picture's. */
class PanelButton : public juce::TextButton
{
public:
    using juce::TextButton::TextButton;
};

/** One button per choice of a parameter; the chosen one is lit. A switch may add one more button at the end: while it is
    on, only that one is lit, and a click on a choice turns it off. */
class ChoiceButtons : public juce::Component
{
public:
    /** help: a tooltip per choice. widths: of the buttons, if they aren't all alike. */
    ChoiceButtons(juce::RangedAudioParameter&, const juce::StringArray& captions, const juce::StringArray& help,
                  juce::RangedAudioParameter* lastSwitch = nullptr, const juce::Array<int>& widths = {});

    void resized() override;

private:
    void light();

    juce::OwnedArray<PanelButton> buttons;
    juce::Array<int> widths;
    std::unique_ptr<juce::ParameterAttachment> attachment, switchAttachment;
    int chosen = 0;
    bool switchedOn = false;
};

class EburklangLevelerEditor : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit EburklangLevelerEditor(EburklangLevelerProcessor&);
    ~EburklangLevelerEditor() override;

    void paint(juce::Graphics&) override;
    void resized() override;

    /** Two short lines: what runs and what it waits for, and what the sample rate allows. Empty when the
        chosen factor is running. */
    static juce::String describe(const EburklangLevelerProcessor::OversamplingStatus&);

    static constexpr int baseWidth = eburklangleveler::layout::width, baseHeight = eburklangleveler::layout::height,
                         openHeight = baseHeight + eburklangleveler::layout::drawerHeight;

    eburklangleveler::ui::AnalysisDrawer& getDrawer() noexcept { return drawer; }

    /** Reads the processor again, as the timer does. */
    void update();

private:
    void timerCallback() override { update(); }
    int contentHeight() const noexcept { return drawer.needsRoom() ? openHeight : baseHeight; }
    void fitToDrawer();
    float contentScale() const noexcept;

    using SliderAttachment = juce::AudioProcessorValueTreeState::SliderAttachment;

    EburklangLevelerProcessor& plugin;
    LevelerLook look;
    juce::Component content; ///< laid out at the base size, then scaled as a whole
    juce::Slider peakReduction, gain, tolerance;
    juce::Label peakReductionTitle, gainTitle, modeTitle, stereoTitle, meterTitle, oversamplingTitle, oversamplingStatus, units;
    PanelButton redraw{"REDRAW"};
    VuMeter meter;
    ChoiceButtons mode, stereo, meterChoice, oversampling;
    eburklangleveler::ui::AnalysisDrawer drawer;
    eburklangleveler::ui::DrawerTab drawerTab;
    SliderAttachment peakReductionAttachment, gainAttachment, toleranceAttachment;
    juce::TooltipWindow tooltips{this, 700};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(EburklangLevelerEditor)
};
