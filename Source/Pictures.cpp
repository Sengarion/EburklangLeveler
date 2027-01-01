// SPDX-FileCopyrightText: 2026 Holtackers
// SPDX-License-Identifier: AGPL-3.0-only

#include "Pictures.h"

#include "EburklangLevelerPictures.h"

#include <algorithm>

namespace layout = eburklangleveler::layout;

Pictures::Pictures()
{
    const auto load = [this](int name, const juce::String& resource)
    {
        int size = 0;
        const char* const data = EburklangLevelerPictures::getNamedResource(resource.toRawUTF8(), size);
        jassert(data != nullptr);
        pictures[static_cast<std::size_t>(name)].original = juce::ImageCache::getFromMemory(data, size); // one for all instances
    };
    load(front, "panel_jpg");
    load(frontLit, "panel_lit_jpg");
    load(drawer, "drawer_jpg");
    load(glass, "glass_png");

    for (int step = 0; step < layout::knobSteps; ++step)
    {
        load(gainKnob + step, "knob_" + juce::String(step) + "_jpg");
        load(peakKnob + step, "peak_" + juce::String(step) + "_jpg");
    }
}

void Pictures::draw(juce::Graphics& g, int name, juce::Rectangle<float> target, juce::Rectangle<float> source, float alpha)
{
    auto& [original, fitted] = pictures[static_cast<std::size_t>(name)];

    if (original.isNull() || target.isEmpty() || source.isEmpty())
        return;

    constexpr float rendered = 3.0f; // pixels per unit: SCALE in tools/ui/render_ui.py
    const float scale = g.getInternalContext().getPhysicalPixelScaleFactor() * target.getWidth() / source.getWidth();
    const int width = std::max(1, juce::roundToInt(static_cast<float>(original.getWidth()) * scale / rendered)),
              height = std::max(1, juce::roundToInt(static_cast<float>(original.getHeight()) * scale / rendered));

    if (fitted.getWidth() != width || fitted.getHeight() != height)
    {
        fitted = original;

        while (fitted.getWidth() > 2 * width) // by halves, so that no pixel is skipped
            fitted = fitted.rescaled(fitted.getWidth() / 2, fitted.getHeight() / 2, juce::Graphics::highResamplingQuality);

        if (fitted.getWidth() != width || fitted.getHeight() != height)
            fitted = fitted.rescaled(width, height, juce::Graphics::highResamplingQuality);
    }

    const float across = static_cast<float>(width) * rendered / static_cast<float>(original.getWidth()),
                down = static_cast<float>(height) * rendered / static_cast<float>(original.getHeight());
    const juce::Graphics::ScopedSaveState state(g);
    g.reduceClipRegion(target.getSmallestIntegerContainer());
    g.setOpacity(alpha);
    g.drawImageTransformed(fitted, juce::AffineTransform::translation(-source.getX() * across, -source.getY() * down)
                                       .scaled(target.getWidth() / (source.getWidth() * across), target.getHeight() / (source.getHeight() * down))
                                       .translated(target.getX(), target.getY()));
}
