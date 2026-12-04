// Shared look for the Filament plugins (synth and effect).
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace fui
{
    inline const juce::Colour kBackground { 0xff15171c };
    inline const juce::Colour kPanel      { 0xff1e2129 };
    inline const juce::Colour kText       { 0xffd9dde6 };
    inline const juce::Colour kDim        { 0xff7d8494 };
}

class FilamentLookAndFeel final : public juce::LookAndFeel_V4
{
public:
    FilamentLookAndFeel();
    void drawRotarySlider (juce::Graphics&, int x, int y, int w, int h, float pos,
                           float startAngle, float endAngle, juce::Slider&) override;
    juce::Colour accent { 0xffe0a64b };
};

//==============================================================================
inline FilamentLookAndFeel::FilamentLookAndFeel()
{
    setColour (juce::Slider::textBoxTextColourId, fui::kText);
    setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    setColour (juce::Label::textColourId, fui::kText);
    setColour (juce::ComboBox::backgroundColourId, fui::kPanel);
    setColour (juce::ComboBox::outlineColourId, fui::kDim.withAlpha (0.4f));
    setColour (juce::ComboBox::textColourId, fui::kText);
    setColour (juce::ComboBox::arrowColourId, fui::kText);
    setColour (juce::PopupMenu::backgroundColourId, fui::kPanel);
    setColour (juce::PopupMenu::textColourId, fui::kText);
}

inline void FilamentLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos,
                                            float startAngle, float endAngle, juce::Slider& s)
{
    const auto bounds = juce::Rectangle<int> (x, y, w, h).toFloat().reduced (6.0f);
    const float radius = juce::jmin (bounds.getWidth(), bounds.getHeight()) * 0.5f;
    const auto  centre = bounds.getCentre();
    const float angle  = startAngle + pos * (endAngle - startAngle);
    const float alpha  = s.isEnabled() ? 1.0f : 0.3f;
    const float track  = juce::jmax (2.5f, radius * 0.14f);

    juce::Path bg;
    bg.addCentredArc (centre.x, centre.y, radius - track, radius - track, 0.0f, startAngle, endAngle, true);
    g.setColour (fui::kDim.withAlpha (0.35f * alpha));
    g.strokePath (bg, juce::PathStrokeType (track, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    juce::Path val;
    val.addCentredArc (centre.x, centre.y, radius - track, radius - track, 0.0f, startAngle, angle, true);
    const auto custom = s.getProperties()["accent"];
    g.setColour ((custom.isVoid() ? accent : juce::Colour ((juce::uint32) (int) custom)).withAlpha (alpha));
    g.strokePath (val, juce::PathStrokeType (track, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    const float inner = radius - track * 2.2f;
    g.setColour (fui::kPanel.brighter (0.15f).withAlpha (alpha));
    g.fillEllipse (centre.x - inner, centre.y - inner, inner * 2.0f, inner * 2.0f);

    juce::Path pointer;
    pointer.addRoundedRectangle (-1.5f, -inner, 3.0f, inner * 0.55f, 1.5f);
    g.setColour (fui::kText.withAlpha (alpha));
    g.fillPath (pointer, juce::AffineTransform::rotation (angle).translated (centre));
}

