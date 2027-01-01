// SPDX-FileCopyrightText: 2026 Holtackers
// SPDX-License-Identifier: AGPL-3.0-only

#pragma once

#include "AnalysisPanel.h"
#include "PluginLayout.h"
#include "PluginProcessor.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <memory>
#include <vector>

/** The rendered pictures, each kept at the size it was last drawn at, so that drawing is a plain copy. */
class Pictures
{
public:
    enum Name
    {
        front,
        frontLit,
        drawer,
        glass,
        gainKnob,
        peakKnob = gainKnob + eburklangleveler::layout::knobSteps,
        count = peakKnob + eburklangleveler::layout::knobSteps
    };

    Pictures();

    /** The part of a picture that shows `source` (in editor units, from the picture's corner), into target. */
    void draw(juce::Graphics&, int name, juce::Rectangle<float> target, juce::Rectangle<float> source, float alpha = 1.0f);

private:
    struct One
    {
        juce::Image original, fitted;
    };

    std::array<One, count> pictures;
};

/** Colours, knobs and buttons: the pictures, and on them whatever moves or is lettered. */
class LevelerLook : public juce::LookAndFeel_V4
{
public:
    LevelerLook();

    void drawRotarySlider(juce::Graphics&, int x, int y, int width, int height, float position,
                          float startAngle, float endAngle, juce::Slider&) override;
    void drawButtonBackground(juce::Graphics&, juce::Button&, const juce::Colour&, bool over, bool down) override;
    void drawButtonText(juce::Graphics&, juce::TextButton&, bool over, bool down) override;
    juce::Label* createSliderTextBox(juce::Slider&) override;

    Pictures& getPictures() noexcept { return pictures; }

    /** Which picture of a knob shows its flutes turned by this angle. */
    static int knobStep(float angle) noexcept;

    static const juce::Colour panel, panelEdge, ink, brass, face, faceInk, warning;

private:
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

/** One button per choice of a parameter; the chosen one is lit. */
class ChoiceButtons : public juce::Component
{
public:
    /** help: a tooltip per choice. */
    ChoiceButtons(juce::RangedAudioParameter&, const juce::StringArray& captions, const juce::StringArray& help);

    void resized() override;

private:
    juce::OwnedArray<PanelButton> buttons;
    std::unique_ptr<juce::ParameterAttachment> attachment;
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

    using Page = eburklangleveler::ui::AnalysisPanel::Page;

    /** Opens the analysis panel below the front, or closes it. The front keeps its size. */
    void showPage(Page);
    eburklangleveler::ui::AnalysisPanel& getAnalysis() noexcept { return analysis; }

private:
    void timerCallback() override { update(); }
    void update();
    int contentHeight() const noexcept { return analysis.getPage() == Page::Closed ? baseHeight : openHeight; }
    float contentScale() const noexcept;

    using SliderAttachment = juce::AudioProcessorValueTreeState::SliderAttachment;

    EburklangLevelerProcessor& plugin;
    LevelerLook look;
    juce::Component content; ///< laid out at the base size, then scaled as a whole
    juce::Slider peakReduction, gain;
    juce::Label peakReductionTitle, gainTitle, modeTitle, stereoTitle, meterTitle, analysisTitle, oversamplingTitle, oversamplingStatus;
    VuMeter meter;
    ChoiceButtons mode, stereo, meterChoice, oversampling;
    PanelButton harmonicsButton{"HARMONICS"}, historyButton{"GR HISTORY"};
    eburklangleveler::ui::AnalysisPanel analysis;
    SliderAttachment peakReductionAttachment, gainAttachment;
    juce::TooltipWindow tooltips{this, 700};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(EburklangLevelerEditor)
};
