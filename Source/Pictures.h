// SPDX-FileCopyrightText: 2026 Holtackers
// SPDX-License-Identifier: AGPL-3.0-only

#pragma once

#include "PluginLayout.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>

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
