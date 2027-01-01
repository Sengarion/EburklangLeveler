// SPDX-FileCopyrightText: 2026 Holtackers
// SPDX-License-Identifier: AGPL-3.0-only

#pragma once

// Where things are on the front, in the editor's units. The pictures in Resources/ui are rendered from the same numbers:
// keep them equal to those at the top of tools/ui/render_ui.py, and render again after a change.

#include <juce_graphics/juce_graphics.h>

namespace eburklangleveler::layout
{
inline constexpr int width = 800, height = 400, drawerHeight = 230;
inline constexpr int knobCrop = 148, knobSteps = 8, flutes = 32;

inline const juce::Point<int> gainKnob{130, 216}, peakKnob{670, 216};
inline const juce::Rectangle<int> meter{250, 62, 300, 176}, badge{34, 15, 230, 30};
inline constexpr int meterFrame = 17;
inline const juce::Rectangle<int> mode{330, 256, 220, 28}, stereo{330, 292, 220, 28}, meterChoice{330, 328, 220, 28},
    oversampling{596, 16, 168, 28}, tolerance{46, 354, 168, 28}, redraw{678, 354, 76, 28};
inline constexpr int stereoWidths[] = {66, 88, 66}; ///< the other rows' buttons are equally wide
inline const juce::Rectangle<int> screen{26, 14, 748, 198}; ///< in the drawer
inline const juce::Rectangle<int> tab{368, 381, 64, 19};

/** The tops of raised parts are drawn a little higher than their feet: this many units per unit of height. */
inline constexpr float lean = 0.20f;
} // namespace eburklangleveler::layout
