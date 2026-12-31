// SPDX-FileCopyrightText: 2026 Holtackers
// SPDX-License-Identifier: AGPL-3.0-only

#pragma once

#include "PluginProcessor.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <memory>
#include <vector>

/** Colours, knobs and buttons. Drawn, no pictures. */
class LevelerLook : public juce::LookAndFeel_V4
{
public:
    LevelerLook();

    void drawRotarySlider(juce::Graphics&, int x, int y, int width, int height, float position,
                          float startAngle, float endAngle, juce::Slider&) override;
    void drawButtonBackground(juce::Graphics&, juce::Button&, const juce::Colour&, bool over, bool down) override;
    void drawButtonText(juce::Graphics&, juce::TextButton&, bool over, bool down) override;
    juce::Label* createSliderTextBox(juce::Slider&) override;

    static const juce::Colour panel, panelEdge, ink, faintInk, brass, face, faceInk, warning;
};

/** A VU meter: 0 VU is -18 dBFS. For gain reduction the needle rests on 0 and falls with it. */
class VuMeter : public juce::Component, public juce::SettableTooltipClient
{
public:
    explicit VuMeter(EburklangLevelerProcessor&);

    void paint(juce::Graphics&) override;

    /** Reads the processor; repaints if the needle has moved. */
    void update();

    /** Where the needle stands, 0 (-20 VU) to 1 (+3 VU): in proportion to the voltage, as a real one. */
    static float place(float vu) noexcept;

    float getVu() const noexcept { return vu; }

private:
    EburklangLevelerProcessor& processor;
    std::atomic<float>& which;
    float vu = -100.0f;
    bool showsOutput = false;
};

/** One button per choice of a parameter; the chosen one is lit. */
class ChoiceButtons : public juce::Component
{
public:
    /** help: a tooltip per choice. */
    ChoiceButtons(juce::RangedAudioParameter&, const juce::StringArray& captions, const juce::StringArray& help);

    void resized() override;

private:
    juce::OwnedArray<juce::TextButton> buttons;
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

    static constexpr int baseWidth = 720, baseHeight = 364;

private:
    void timerCallback() override { update(); }
    void update();

    using SliderAttachment = juce::AudioProcessorValueTreeState::SliderAttachment;

    EburklangLevelerProcessor& plugin;
    LevelerLook look;
    juce::Component content; ///< laid out at the base size, then scaled as a whole
    juce::Slider peakReduction, gain;
    juce::Label peakReductionTitle, gainTitle, modeTitle, stereoTitle, meterTitle, oversamplingTitle, oversamplingStatus;
    VuMeter meter;
    ChoiceButtons mode, stereo, meterChoice, oversampling;
    SliderAttachment peakReductionAttachment, gainAttachment;
    juce::TooltipWindow tooltips{this, 700};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(EburklangLevelerEditor)
};
