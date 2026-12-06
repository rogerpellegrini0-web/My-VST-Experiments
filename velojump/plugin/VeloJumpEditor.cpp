#include "VeloJumpEditor.h"

using namespace velojump;

namespace
{
    const juce::Colour kBackground { 0xff15171c };
    const juce::Colour kPanel      { 0xff1e2129 };
    const juce::Colour kText       { 0xffd9dde6 };
    const juce::Colour kDim        { 0xff7d8494 };

    const juce::Colour kAccent[kNumWindows] = {
        juce::Colour (0xff57b8a0),   // 1 teal
        juce::Colour (0xff7d9be8),   // 2 blue
        juce::Colour (0xffb67cf2),   // 3 violet
        juce::Colour (0xffe08a4b),   // 4 orange
    };

    constexpr double kFlashSeconds = 0.3;   // a short note still lights the indicator this long
    constexpr double kMarkerFadeSeconds = 2.0;
    constexpr int kHeaderHeight = 66;

    juce::String jumpText (int v) { return (v > 0 ? "+" : "") + juce::String (v); }
}

//==============================================================================
VeloJumpLookAndFeel::VeloJumpLookAndFeel()
{
    setColour (juce::Slider::textBoxTextColourId, kText);
    setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
    setColour (juce::Slider::textBoxHighlightColourId, kDim.withAlpha (0.4f));
    setColour (juce::Label::textColourId, kText);
    setColour (juce::TextEditor::textColourId, kText);
}

void VeloJumpLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos,
                                            float startAngle, float endAngle, juce::Slider& s)
{
    const auto bounds = juce::Rectangle<int> (x, y, w, h).toFloat().reduced (5.0f);
    const float radius = juce::jmin (bounds.getWidth(), bounds.getHeight()) * 0.5f;
    const auto  centre = bounds.getCentre();
    const float angle  = startAngle + pos * (endAngle - startAngle);
    const float alpha  = (float) s.getProperties().getWithDefault ("alpha", 1.0f);
    const float track  = juce::jmax (2.5f, radius * 0.14f);
    const auto  accent = juce::Colour ((juce::uint32) (int) s.getProperties()["accent"]);

    juce::Path bg;
    bg.addCentredArc (centre.x, centre.y, radius - track, radius - track, 0.0f, startAngle, endAngle, true);
    g.setColour (kDim.withAlpha (0.35f * alpha));
    g.strokePath (bg, juce::PathStrokeType (track, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    // Bipolar knobs (jump, velocity offset) draw their arc from the centre.
    const bool bipolar = (bool) s.getProperties().getWithDefault ("bipolar", false);
    const float from = bipolar ? (startAngle + endAngle) * 0.5f : startAngle;
    juce::Path val;
    val.addCentredArc (centre.x, centre.y, radius - track, radius - track, 0.0f,
                       juce::jmin (from, angle), juce::jmax (from, angle), true);
    g.setColour (accent.withAlpha (alpha));
    g.strokePath (val, juce::PathStrokeType (track, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    const float inner = radius - track * 2.2f;
    g.setColour (kPanel.brighter (0.15f).withAlpha (alpha));
    g.fillEllipse (centre.x - inner, centre.y - inner, inner * 2.0f, inner * 2.0f);

    juce::Path pointer;
    pointer.addRoundedRectangle (-1.5f, -inner, 3.0f, inner * 0.55f, 1.5f);
    g.setColour (kText.withAlpha (alpha));
    g.fillPath (pointer, juce::AffineTransform::rotation (angle).translated (centre));
}

void VeloJumpLookAndFeel::drawToggleButton (juce::Graphics& g, juce::ToggleButton& b, bool highlighted, bool)
{
    const auto accent = juce::Colour ((juce::uint32) (int) b.getProperties()["accent"]);
    const bool on = b.getToggleState();
    auto r = b.getLocalBounds().toFloat().reduced (1.0f);

    g.setColour (on ? accent.withAlpha (0.85f) : kDim.withAlpha (highlighted ? 0.35f : 0.25f));
    g.fillRoundedRectangle (r, r.getHeight() * 0.5f);

    const float d = r.getHeight() - 4.0f;
    const float knobX = on ? r.getRight() - d - 2.0f : r.getX() + 2.0f;
    g.setColour (on ? kBackground : kText.withAlpha (0.8f));
    g.fillEllipse (knobX, r.getY() + 2.0f, d, d);

    g.setColour (on ? kBackground : kText.withAlpha (0.8f));
    g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
    auto textArea = on ? r.withTrimmedRight (d + 2.0f) : r.withTrimmedLeft (d + 2.0f);
    g.drawText (on ? "ON" : "OFF", textArea, juce::Justification::centred);
}

//==============================================================================
void VelocityMap::update (int lastVelocity, int lastWindow, float markerAlpha)
{
    std::array<Window, kNumWindows> now;
    for (int i = 0; i < kNumWindows; ++i)
        now[(size_t) i] = processor.readWindow (i);

    bool changed = lastVelocity != velocity || lastWindow != window || std::abs (markerAlpha - alpha) > 0.01f;
    for (int i = 0; i < kNumWindows; ++i)
    {
        const auto& a = now[(size_t) i];
        const auto& b = shown[(size_t) i];
        changed = changed || a.enabled != b.enabled || a.low() != b.low() || a.high() != b.high();
    }

    if (changed)
    {
        shown = now;
        velocity = lastVelocity;
        window = lastWindow;
        alpha = markerAlpha;
        repaint();
    }
}

void VelocityMap::paint (juce::Graphics& g)
{
    auto area = getLocalBounds().toFloat();
    g.setColour (kPanel);
    g.fillRoundedRectangle (area, 6.0f);

    area = area.reduced (10.0f, 8.0f);
    auto labels = area.removeFromLeft (22.0f);
    auto axis = area.removeFromBottom (16.0f);
    const float laneH = area.getHeight() / (float) kNumWindows;

    auto xOf = [&] (float v) { return area.getX() + (v - 1.0f) / 127.0f * area.getWidth(); };

    // Grid
    g.setColour (kDim.withAlpha (0.15f));
    for (int v : { 32, 64, 96 })
        g.fillRect (xOf ((float) v), area.getY(), 1.0f, area.getHeight());

    g.setFont (juce::FontOptions (11.0f));
    for (int v : { 1, 32, 64, 96, 127 })
    {
        g.setColour (kDim);
        g.drawText (juce::String (v), juce::Rectangle<float> (xOf ((float) v + 0.5f) - 20.0f, axis.getY() + 2.0f, 40.0f, 14.0f),
                    juce::Justification::centred);
    }

    for (int i = 0; i < kNumWindows; ++i)
    {
        const auto& w = shown[(size_t) i];
        const auto lane = juce::Rectangle<float> (area.getX(), area.getY() + laneH * (float) i, area.getWidth(), laneH).reduced (0.0f, 2.0f);

        g.setColour (w.enabled ? kAccent[i] : kDim);
        g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
        g.drawText (juce::String (i + 1), labels.getX(), lane.getY(), labels.getWidth(), lane.getHeight(),
                    juce::Justification::centredLeft);

        g.setColour (kDim.withAlpha (0.08f));
        g.fillRoundedRectangle (lane, 3.0f);

        const auto band = juce::Rectangle<float>::leftTopRightBottom (xOf ((float) w.low()), lane.getY(),
                                                                       xOf ((float) w.high() + 1.0f), lane.getBottom());
        if (w.enabled)
        {
            const bool hit = i == window && velocity > 0;
            g.setColour (kAccent[i].withAlpha (hit ? 0.55f + 0.45f * alpha : 0.55f));
            g.fillRoundedRectangle (band, 3.0f);
        }
        else
        {
            g.setColour (kDim.withAlpha (0.35f));
            g.drawRoundedRectangle (band.reduced (0.5f), 3.0f, 1.0f);
        }
    }

    if (velocity > 0)
    {
        const float x = xOf ((float) velocity + 0.5f);
        g.setColour (kText.withAlpha (0.35f + 0.65f * alpha));
        g.fillRect (x - 1.0f, area.getY() - 2.0f, 2.0f, area.getHeight() + 4.0f);
    }
}

//==============================================================================
WindowPanel::WindowPanel (VeloJumpProcessor& p, int i)
    : processor (p), index (i), accent (kAccent[i])
{
    onButton.getProperties().set ("accent", (int) accent.getARGB());
    onButton.setTooltip ("Switch window " + juce::String (i + 1) + " on or off");
    addAndMakeVisible (onButton);
    onAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (
        processor.apvts, VeloJumpProcessor::paramId (i, "On"), onButton);

    keepButton.getProperties().set ("accent", (int) accent.getARGB());
    keepButton.setTooltip ("Also play the original note, unchanged, under the harmonic note");
    addAndMakeVisible (keepButton);
    keepAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (
        processor.apvts, VeloJumpProcessor::paramId (i, "Keep"), keepButton);
    keepLabel.setText ("KEEP ORIGINAL", juce::dontSendNotification);
    keepLabel.setFont (juce::FontOptions (11.0f, juce::Font::bold));
    keepLabel.setColour (juce::Label::textColourId, kDim);
    keepLabel.setJustificationType (juce::Justification::centredLeft);
    addAndMakeVisible (keepLabel);

    setupKnob (trigger, "Vel", "TRIGGER VEL");
    setupKnob (range, "Range", juce::String::fromUTF8 ("WINDOW \xc2\xb1").toRawUTF8());
    setupKnob (jump, "Jump", "JUMP");
    setupKnob (velOfs, "VelOfs", "VEL OFFSET");
    setupKnob (channel, "Chan", "CHANNEL");
    setupKnob (ccNum, "CC", "CC NUMBER");
    setupKnob (ccVal, "CCVal", "CC VALUE");

    trigger.slider.textFromValueFunction = [] (double v) { return juce::String (juce::roundToInt (v)); };
    range.slider.textFromValueFunction = [] (double v)
    {
        return juce::String::fromUTF8 ("\xc2\xb1") + juce::String (juce::roundToInt (v));
    };
    range.slider.valueFromTextFunction = [] (const juce::String& s)
    {
        return (double) s.retainCharacters ("0123456789").getIntValue();
    };
    jump.slider.textFromValueFunction = [] (double v) { return jumpText (juce::roundToInt (v)) + " st"; };
    jump.slider.valueFromTextFunction = [] (const juce::String& s)
    {
        return (double) s.trim().trimCharactersAtStart ("+").getIntValue();
    };
    velOfs.slider.textFromValueFunction = [] (double v) { return VeloJumpProcessor::signedText (juce::roundToInt (v)); };
    velOfs.slider.valueFromTextFunction = [] (const juce::String& s) { return (double) VeloJumpProcessor::parseSigned (s); };
    channel.slider.textFromValueFunction = [] (double v) { return VeloJumpProcessor::channelText (juce::roundToInt (v)); };
    channel.slider.valueFromTextFunction = [] (const juce::String& s) { return (double) VeloJumpProcessor::parseChannel (s); };
    ccNum.slider.textFromValueFunction = [] (double v) { return VeloJumpProcessor::ccText (juce::roundToInt (v)); };
    ccNum.slider.valueFromTextFunction = [] (const juce::String& s) { return (double) VeloJumpProcessor::parseCc (s); };
    ccVal.slider.textFromValueFunction = [] (double v) { return juce::String (juce::roundToInt (v)); };

    for (auto* k : { &trigger, &range, &jump, &velOfs, &channel, &ccNum, &ccVal })
        k->slider.updateText();
    jump.slider.getProperties().set ("bipolar", true);
    velOfs.slider.getProperties().set ("bipolar", true);

    velOfs.slider.setTooltip ("Added to the harmonic note's velocity: negative is softer, positive louder");
    channel.slider.setTooltip ("MIDI channel for the harmonic note: Same keeps the played note's channel");
    ccNum.slider.setTooltip ("Controller sent just before the harmonic note starts (Off = none)");
    ccVal.slider.setTooltip ("Value of that controller while the harmonic note sounds; it returns to 0 when the note ends");

    trigger.slider.setTooltip ("The velocity at the centre of the window");
    range.slider.setTooltip ("How far either side of the trigger velocity still counts");
    jump.slider.setTooltip ("Semitones added to notes whose velocity falls in the window");

    intervalLabel.setJustificationType (juce::Justification::centred);
    intervalLabel.setFont (juce::FontOptions (13.0f, juce::Font::bold));
    intervalLabel.setColour (juce::Label::textColourId, accent);
    addAndMakeVisible (intervalLabel);

    spanLabel.setJustificationType (juce::Justification::centred);
    spanLabel.setFont (juce::FontOptions (12.0f));
    spanLabel.setColour (juce::Label::textColourId, kDim);
    addAndMakeVisible (spanLabel);

    refreshText();
}

void WindowPanel::setupKnob (Knob& k, const char* param, const char* text)
{
    k.slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    k.slider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 80, 18);
    k.slider.setColour (juce::Slider::textBoxTextColourId, kText);
    k.slider.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    k.slider.setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
    k.slider.setColour (juce::Slider::textBoxHighlightColourId, kDim.withAlpha (0.4f));
    k.slider.getProperties().set ("accent", (int) accent.getARGB());
    k.label.setText (juce::String::fromUTF8 (text), juce::dontSendNotification);
    k.label.setJustificationType (juce::Justification::centred);
    k.label.setFont (juce::FontOptions (11.0f, juce::Font::bold));
    k.label.setColour (juce::Label::textColourId, kDim);
    addAndMakeVisible (k.slider);
    addAndMakeVisible (k.label);
    k.attachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (
        processor.apvts, VeloJumpProcessor::paramId (index, param), k.slider);
}

void WindowPanel::refreshText()
{
    const auto w = processor.readWindow (index);
    if (w.enabled == shown.enabled && w.low() == shown.low() && w.high() == shown.high()
        && w.jump == shown.jump && w.cc == shown.cc && ! intervalLabel.getText().isEmpty())
        return;

    shown = w;
    intervalLabel.setText (juce::String (intervalName (w.jump)), juce::dontSendNotification);
    spanLabel.setText ("velocity " + juce::String (w.low()) + juce::String::fromUTF8 (" \xe2\x80\x93 ") + juce::String (w.high()),
                       juce::dontSendNotification);

    const float a = w.enabled ? 1.0f : 0.4f;
    for (auto* k : { &trigger, &range, &jump, &velOfs, &channel, &ccNum, &ccVal })
    {
        const bool unused = k == &ccVal && w.cc == kCcOff;   // no CC chosen: its value doesn't matter
        k->slider.getProperties().set ("alpha", unused ? a * 0.45f : a);
        k->slider.setAlpha (w.enabled ? 1.0f : 0.75f);
        k->slider.repaint();
    }
    intervalLabel.setAlpha (a);
    spanLabel.setAlpha (a);
    repaint();
}

void WindowPanel::setLit (float brightness)
{
    if (std::abs (brightness - lit) > 0.01f)
    {
        lit = brightness;
        repaint();
    }
}

void WindowPanel::paint (juce::Graphics& g)
{
    paintPanel (g);

    // "HARMONIC NOTE" divider above the controls that shape the transposed note
    const auto h = harmonicHeading.toFloat();
    g.setColour (kDim.withAlpha (0.3f));
    g.fillRect (h.getX(), h.getCentreY(), h.getWidth(), 1.0f);
    const auto text = juce::String ("HARMONIC NOTE");
    const auto font = juce::FontOptions (11.0f, juce::Font::bold);
    const float tw = juce::GlyphArrangement::getStringWidth (juce::Font (font), text) + 12.0f;
    g.setColour (kPanel);
    g.fillRect (h.withSizeKeepingCentre (tw, h.getHeight()));
    g.setColour (shown.enabled ? accent.withAlpha (0.9f) : kDim);
    g.setFont (font);
    g.drawText (text, h, juce::Justification::centred);
}

void WindowPanel::paintPanel (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    g.setColour (kPanel);
    g.fillRoundedRectangle (r, 8.0f);
    if (lit > 0.0f)
    {
        g.setColour (accent.withAlpha (0.9f * lit));
        g.drawRoundedRectangle (r.reduced (1.0f), 8.0f, 2.0f);
    }

    // Header
    g.setColour (shown.enabled ? kText : kDim);
    g.setFont (juce::FontOptions (14.0f, juce::Font::bold));
    g.drawText ("WINDOW " + juce::String (index + 1), 40, 10, 100, 20, juce::Justification::centredLeft);

    // Indicator LED
    const auto led = ledBounds;
    if (lit > 0.0f)
    {
        g.setColour (accent.withAlpha (0.35f * lit));
        g.fillEllipse (led.expanded (5.0f));
    }
    g.setColour (kBackground);
    g.fillEllipse (led);
    g.setColour (accent.withAlpha (0.18f + 0.82f * lit));
    g.fillEllipse (led.reduced (2.0f));
    if (lit > 0.0f)
    {
        g.setColour (juce::Colours::white.withAlpha (0.6f * lit));
        g.fillEllipse (led.reduced (6.0f).translated (-1.5f, -1.5f));
    }
}

void WindowPanel::resized()
{
    auto r = getLocalBounds().reduced (10, 8);

    auto header = r.removeFromTop (24);
    ledBounds = juce::Rectangle<float> (14.0f, 0.0f, 18.0f, 18.0f).withCentre ({ 22.0f, (float) header.getCentreY() });
    onButton.setBounds (header.removeFromRight (52).withSizeKeepingCentre (52, 22));

    auto pair = [&r] (Knob& left, Knob& right, int height)
    {
        auto row = r.removeFromTop (height);
        const int half = row.getWidth() / 2;
        for (auto* k : { &left, &right })
        {
            auto cell = row.removeFromLeft (half);
            k->label.setBounds (cell.removeFromTop (14));
            k->slider.setBounds (cell);
        }
    };

    r.removeFromTop (8);
    pair (trigger, range, 96);
    spanLabel.setBounds (r.removeFromTop (16));

    r.removeFromTop (6);
    jump.label.setBounds (r.removeFromTop (14));
    auto jumpArea = r.removeFromTop (96);
    jump.slider.setBounds (jumpArea.withSizeKeepingCentre (juce::jmin (jumpArea.getWidth(), 110), jumpArea.getHeight()));
    intervalLabel.setBounds (r.removeFromTop (20));

    r.removeFromTop (8);
    harmonicHeading = r.removeFromTop (20);
    r.removeFromTop (6);
    auto keepRow = r.removeFromTop (22).reduced (8, 0);
    keepButton.setBounds (keepRow.removeFromRight (52));
    keepLabel.setBounds (keepRow);
    r.removeFromTop (6);
    pair (velOfs, channel, 84);
    r.removeFromTop (4);
    pair (ccNum, ccVal, 84);
}

//==============================================================================
VeloJumpEditor::VeloJumpEditor (VeloJumpProcessor& p)
    : AudioProcessorEditor (p), processor (p), map (p)
{
    setLookAndFeel (&lnf);
    addAndMakeVisible (map);

    for (int i = 0; i < kNumWindows; ++i)
    {
        panels.push_back (std::make_unique<WindowPanel> (p, i));
        addAndMakeVisible (*panels.back());
        seenTriggers[(size_t) i] = p.activity.triggers[(size_t) i].load();
    }
    seenNotes = p.activity.noteCount.load();

    setSize (780, 720);
    startTimerHz (30);
}

VeloJumpEditor::~VeloJumpEditor()
{
    stopTimer();
    setLookAndFeel (nullptr);
}

void VeloJumpEditor::timerCallback()
{
    const double now = juce::Time::getMillisecondCounterHiRes() * 0.001;
    auto& a = processor.activity;

    for (int i = 0; i < kNumWindows; ++i)
    {
        const auto t = a.triggers[(size_t) i].load();
        if (t != seenTriggers[(size_t) i])
        {
            seenTriggers[(size_t) i] = t;
            flashUntil[(size_t) i] = now + kFlashSeconds;
        }

        float lit = 0.0f;
        if (a.held[(size_t) i].load() > 0)
            lit = 1.0f;
        else if (now < flashUntil[(size_t) i])
            lit = (float) ((flashUntil[(size_t) i] - now) / kFlashSeconds);

        panels[(size_t) i]->setLit (lit);
        panels[(size_t) i]->refreshText();
    }

    const auto notes = a.noteCount.load();
    if (notes != seenNotes)
    {
        seenNotes = notes;
        lastNoteTime = now;
    }

    const int vel = a.lastVelocity.load();
    const int win = a.lastWindow.load();
    const float markerAlpha = (float) juce::jlimit (0.0, 1.0, 1.0 - (now - lastNoteTime) / kMarkerFadeSeconds);
    map.update (vel, win, markerAlpha);

    juce::String text;
    if (vel > 0)
        text = "Last velocity " + juce::String (vel) + juce::String::fromUTF8 ("  \xe2\x86\x92  ")
             + (win >= 0 ? "Window " + juce::String (win + 1) : juce::String ("no jump"));
    if (text != velocityText)
    {
        velocityText = text;
        repaint (getLocalBounds().removeFromTop (kHeaderHeight));
    }
}

void VeloJumpEditor::paint (juce::Graphics& g)
{
    g.fillAll (kBackground);

    // "ROBOTMAKERS VELOJUMP", stacked like Filament's title
    auto header = getLocalBounds().reduced (16, 0).removeFromTop (kHeaderHeight);
    auto title = header.removeFromLeft (150);
    g.setColour (kText);
    g.setFont (juce::FontOptions (15.5f, juce::Font::bold));
    g.drawFittedText ("ROBOTMAKERS", title.getX(), 10, title.getWidth(), 18, juce::Justification::centredLeft, 1, 0.8f);
    g.setColour (kAccent[0]);
    g.setFont (juce::FontOptions (26.0f, juce::Font::bold));
    g.drawFittedText ("VELOJUMP", title.getX(), 26, title.getWidth(), 30, juce::Justification::centredLeft, 1, 0.8f);
    g.setColour (kDim);
    g.setFont (juce::FontOptions (13.0f));
    g.drawText ("velocity-triggered harmonic jumps", header.removeFromLeft (240).withTrimmedTop (22),
                juce::Justification::centredLeft);

    const int win = processor.activity.lastWindow.load();
    g.setColour (win >= 0 ? kAccent[win] : kDim);
    g.setFont (juce::FontOptions (13.0f, juce::Font::bold));
    g.drawText (velocityText, header.withTrimmedTop (22), juce::Justification::centredRight);
}

void VeloJumpEditor::resized()
{
    auto r = getLocalBounds().reduced (16, 0);
    r.removeFromTop (kHeaderHeight);
    map.setBounds (r.removeFromTop (100));
    r.removeFromTop (12);
    r.removeFromBottom (16);

    const int gap = 10;
    const int w = (r.getWidth() - gap * (kNumWindows - 1)) / kNumWindows;
    for (auto& p : panels)
    {
        p->setBounds (r.removeFromLeft (w));
        r.removeFromLeft (gap);
    }
}
