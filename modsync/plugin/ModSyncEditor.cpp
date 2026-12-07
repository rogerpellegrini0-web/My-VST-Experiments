#include "ModSyncEditor.h"
#include "RhythmLibrary.h"

namespace
{
    const juce::Colour bg     { 0xff15171c };
    const juce::Colour panel  { 0xff1e2129 };
    const juce::Colour accent { 0xff6cc3a0 };
    const juce::Colour text   { 0xffd9dde6 };
    const juce::Colour dim    { 0xff7d8494 };
    const juce::Colour cvColour   { 0xff6ea4f5 };
    const juce::Colour gateColour { 0xff5fcf8a };
    const juce::Colour warnColour { 0xfff0a04b };
    const juce::Colour badColour  { 0xffef6b75 };
    constexpr int captionH = 16;

    // Build a control bound to a parameter: a knob for numbers, a box for choices,
    // a lit button for on/off.
    std::unique_ptr<ParamControl> makeControl (juce::AudioProcessorValueTreeState& apvts, juce::Component& parent,
                                               const juce::String& id, const juce::String& captionText)
    {
        auto* param = apvts.getParameter (id);
        jassert (param != nullptr);
        auto c = std::make_unique<ParamControl>();
        const auto name = captionText.isNotEmpty() ? captionText : param->getName (64);
        c->caption.setText (name.toUpperCase(), juce::dontSendNotification);
        c->caption.setJustificationType (juce::Justification::centred);
        c->caption.setFont (juce::FontOptions (11.5f, juce::Font::bold));
        c->caption.setColour (juce::Label::textColourId, dim);

        if (auto* choice = dynamic_cast<juce::AudioParameterChoice*> (param))
        {
            auto box = std::make_unique<juce::ComboBox>();
            if (id == "rhythm")
            {
                // Grouped by tradition. Headings carry no item ID, so the attachment's
                // index -> item mapping still follows the parameter's choice order.
                box->addItem (choice->choices[0], 1);
                juce::String group;
                const auto& lib = modsync::rhythmLibrary();
                for (size_t i = 0; i < lib.size(); ++i)
                {
                    if (juce::String (lib[i].group) != group)
                    {
                        group = lib[i].group;
                        box->addSectionHeading (group);
                    }
                    box->addItem (choice->choices[(int) i + 1], (int) i + 2);
                }
            }
            else
            {
                box->addItemList (choice->choices, 1);
            }
            c->comboAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (apvts, id, *box);
            c->control = std::move (box);
            c->caption.setJustificationType (juce::Justification::centredLeft);
        }
        else if (dynamic_cast<juce::AudioParameterBool*> (param) != nullptr)
        {
            auto b = std::make_unique<juce::TextButton> (name);
            b->setClickingTogglesState (true);
            c->buttonAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (apvts, id, *b);
            c->control = std::move (b);
            c->isToggle = true;
        }
        else
        {
            auto sl = std::make_unique<juce::Slider> (juce::Slider::RotaryHorizontalVerticalDrag, juce::Slider::TextBoxBelow);
            sl->setTextBoxStyle (juce::Slider::TextBoxBelow, false, 84, 16);
            sl->setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
            sl->setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
            sl->setColour (juce::Slider::textBoxTextColourId, text);
            sl->setColour (juce::Slider::textBoxHighlightColourId, dim.withAlpha (0.4f));
            c->sliderAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (apvts, id, *sl);
            sl->setDoubleClickReturnValue (true, (double) param->convertFrom0to1 (param->getDefaultValue()));
            c->control = std::move (sl);
            c->isKnob = true;
        }
        if (! c->isToggle)
            parent.addAndMakeVisible (c->caption);
        parent.addAndMakeVisible (*c->control);
        return c;
    }

    void layoutControl (ParamControl& c, juce::Rectangle<int> r)
    {
        if (c.isToggle) { c.control->setBounds (r); return; }
        c.caption.setBounds (r.removeFromTop (captionH));
        if (c.isKnob) c.control->setBounds (r);
        else          c.control->setBounds (r.removeFromTop (24));
    }

    void drawPanel (juce::Graphics& g, juce::Rectangle<int> b, const juce::String& title)
    {
        g.setColour (panel);
        g.fillRoundedRectangle (b.toFloat(), 8.0f);
        g.setColour (dim);
        g.setFont (juce::FontOptions (11.5f, juce::Font::bold));
        g.drawText (title, b.getX() + 12, b.getY() + 6, b.getWidth() - 24, 16, juce::Justification::centredLeft);
    }

    // The MIDI lanes (MIDI channels 1-4 -> outputs 5-8), shown on demand in a call-out.
    class LanesPanel final : public juce::Component
    {
    public:
        explicit LanesPanel (juce::AudioProcessorValueTreeState& apvts)
        {
            for (int i = 1; i <= modsync::kNumLanes; ++i)
            {
                modes.push_back (makeControl (apvts, *this, "lane" + juce::String (i) + "Mode", "Lane " + juce::String (i)));
                trims.push_back (makeControl (apvts, *this, "lane" + juce::String (i) + "Trim", "Trim " + juce::String (i)));
            }
            laneAdvance = makeControl (apvts, *this, "laneAdvance", "Lane Advance");
            gap = makeControl (apvts, *this, "retrigGap", "Retrig Gap");
            setSize (560, 270);
        }

        void paint (juce::Graphics& g) override
        {
            g.setColour (text);
            g.setFont (juce::FontOptions (13.0f, juce::Font::bold));
            g.drawText ("MIDI LANES", 12, 6, 200, 18, juce::Justification::centredLeft);
            g.setColour (dim);
            g.setFont (juce::FontOptions (12.0f));
            g.drawText ("MIDI channel 1-4 of the ModSync track -> outputs Lane 1-4 (5-8)", 110, 6, 440, 18,
                        juce::Justification::centredLeft);
        }

        void resized() override
        {
            auto r = getLocalBounds().reduced (12).withTrimmedTop (22);
            auto row = r.removeFromTop (44);
            const int w = (row.getWidth() - 3 * 10) / 4;
            for (int i = 0; i < modsync::kNumLanes; ++i)
            {
                layoutControl (*modes[(size_t) i], row.removeFromLeft (w));
                row.removeFromLeft (10);
            }
            r.removeFromTop (8);
            auto knobs = r;
            const int kw = knobs.getWidth() / 6;
            for (int i = 0; i < modsync::kNumLanes; ++i)
                layoutControl (*trims[(size_t) i], knobs.removeFromLeft (kw));
            layoutControl (*laneAdvance, knobs.removeFromLeft (kw));
            layoutControl (*gap, knobs.removeFromLeft (kw));
        }

    private:
        std::vector<std::unique_ptr<ParamControl>> modes, trims;
        std::unique_ptr<ParamControl> laneAdvance, gap;
    };
}

//==============================================================================
ModSyncLookAndFeel::ModSyncLookAndFeel()
{
    setColour (juce::Slider::textBoxTextColourId, text);
    setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    setColour (juce::Label::textColourId, text);
    setColour (juce::ComboBox::backgroundColourId, bg);
    setColour (juce::ComboBox::outlineColourId, dim.withAlpha (0.4f));
    setColour (juce::ComboBox::textColourId, text);
    setColour (juce::ComboBox::arrowColourId, text);
    setColour (juce::PopupMenu::backgroundColourId, panel);
    setColour (juce::PopupMenu::textColourId, text);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, accent.withAlpha (0.35f));
    setColour (juce::TextButton::textColourOffId, text);
    setColour (juce::TextButton::textColourOnId, bg);
    setColour (juce::TooltipWindow::backgroundColourId, panel);
    setColour (juce::TooltipWindow::textColourId, text);
}

void ModSyncLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos,
                                           float startAngle, float endAngle, juce::Slider& s)
{
    const auto bounds = juce::Rectangle<int> (x, y, w, h).toFloat().reduced (5.0f);
    const float radius = juce::jmin (bounds.getWidth(), bounds.getHeight()) * 0.5f;
    const auto  centre = bounds.getCentre();
    const float angle  = startAngle + pos * (endAngle - startAngle);
    const float alpha  = s.isEnabled() ? 1.0f : 0.3f;
    const float track  = juce::jmax (2.5f, radius * 0.14f);

    juce::Path back;
    back.addCentredArc (centre.x, centre.y, radius - track, radius - track, 0.0f, startAngle, endAngle, true);
    g.setColour (dim.withAlpha (0.35f * alpha));
    g.strokePath (back, juce::PathStrokeType (track, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    juce::Path val;
    val.addCentredArc (centre.x, centre.y, radius - track, radius - track, 0.0f, startAngle, angle, true);
    g.setColour (accent.withAlpha (alpha));
    g.strokePath (val, juce::PathStrokeType (track, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    const float inner = radius - track * 2.2f;
    g.setColour (panel.brighter (0.15f).withAlpha (alpha));
    g.fillEllipse (centre.x - inner, centre.y - inner, inner * 2.0f, inner * 2.0f);
    juce::Path pointer;
    pointer.addRoundedRectangle (-1.5f, -inner, 3.0f, inner * 0.55f, 1.5f);
    g.setColour (text.withAlpha (alpha));
    g.fillPath (pointer, juce::AffineTransform::rotation (angle).translated (centre));
}

void ModSyncLookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour&,
                                               bool highlighted, bool down)
{
    auto r = b.getLocalBounds().toFloat().reduced (0.5f);
    const bool lit = b.getClickingTogglesState() && b.getToggleState();
    juce::Colour fill = lit ? accent.withAlpha (0.85f) : panel.brighter (0.10f);
    if (highlighted) fill = fill.brighter (0.08f);
    if (down)        fill = fill.darker (0.15f);
    if (lit)
    {
        g.setColour (accent.withAlpha (0.25f));               // glow
        g.fillRoundedRectangle (r.expanded (2.0f), 7.0f);
    }
    g.setColour (fill);
    g.fillRoundedRectangle (r, 6.0f);
    g.setColour (lit ? accent.brighter (0.3f) : dim.withAlpha (0.45f));
    g.drawRoundedRectangle (r, 6.0f, 1.0f);
    if (b.getClickingTogglesState())
    {
        // a small lamp at the left of toggle buttons
        const float d = 7.0f;
        g.setColour (lit ? juce::Colours::white.withAlpha (0.9f) : dim.withAlpha (0.5f));
        g.fillEllipse (r.getX() + 9.0f, r.getCentreY() - d * 0.5f, d, d);
    }
}

void ModSyncLookAndFeel::drawButtonText (juce::Graphics& g, juce::TextButton& b, bool, bool)
{
    const bool lit = b.getClickingTogglesState() && b.getToggleState();
    g.setColour ((lit ? bg : text).withMultipliedAlpha (b.isEnabled() ? 1.0f : 0.45f));
    g.setFont (juce::FontOptions (12.5f, juce::Font::bold));
    auto r = b.getLocalBounds();
    if (b.getClickingTogglesState()) r.removeFromLeft (16);
    g.drawFittedText (b.getButtonText(), r.reduced (4, 0), juce::Justification::centred, 2, 0.8f);
}

void ModSyncLookAndFeel::drawCallOutBoxBackground (juce::CallOutBox&, juce::Graphics& g, const juce::Path& path, juce::Image&)
{
    g.setColour (juce::Colours::black.withAlpha (0.35f));     // shadow
    g.fillPath (path, juce::AffineTransform::translation (0.0f, 3.0f));
    g.setColour (panel.brighter (0.04f));
    g.fillPath (path);
    g.setColour (accent.withAlpha (0.6f));
    g.strokePath (path, juce::PathStrokeType (1.5f));
}

//==============================================================================
void Led::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    const float d = juce::jmin (r.getWidth(), r.getHeight() - 16.0f) * 0.55f;
    const juce::Point<float> c (r.getCentreX(), r.getY() + d * 0.5f + 6.0f);
    const float v = juce::jmax (level, steady ? 1.0f : 0.0f);
    if (v > 0.0f)
    {
        juce::ColourGradient glow (colour.withAlpha (0.55f * v), c, colour.withAlpha (0.0f), c.translated (d, 0.0f), true);
        g.setGradientFill (glow);
        g.fillEllipse (c.x - d, c.y - d, d * 2.0f, d * 2.0f);
    }
    g.setColour (colour.withAlpha (0.18f + 0.82f * v));
    g.fillEllipse (c.x - d * 0.5f, c.y - d * 0.5f, d, d);
    g.setColour (colour.withAlpha (0.6f));
    g.drawEllipse (c.x - d * 0.5f, c.y - d * 0.5f, d, d, 1.0f);
    g.setColour (v > 0.0f ? text : dim);
    g.setFont (juce::FontOptions (10.5f, juce::Font::bold));
    g.drawText (label, r.removeFromBottom (14.0f), juce::Justification::centred);
}

void StepStrip::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    g.setColour (dim);
    g.setFont (juce::FontOptions (10.5f, juce::Font::bold));
    auto top = r.removeFromTop (14.0f);
    g.drawText ("PATTERN STEP", top, juce::Justification::centredLeft);
    g.setColour (current >= 0 ? text : dim);
    g.drawText (current >= 0 ? juce::String (current + 1) + " / " + juce::String (len) : juce::String ("--"), top,
                juce::Justification::centredRight);

    const int n = juce::jlimit (1, 64, len);
    const int perRow = n > 32 ? 32 : n;
    const int rows = (n + perRow - 1) / perRow;
    r.removeFromTop (4.0f);
    const float cw = r.getWidth() / (float) perRow, ch = juce::jmin (12.0f, r.getHeight() / (float) rows);
    for (int i = 0; i < n; ++i)
    {
        const float x = r.getX() + (float) (i % perRow) * cw, y = r.getY() + (float) (i / perRow) * (ch + 2.0f);
        const bool on = i == current;
        const bool beat = (i % 4) == 0;
        g.setColour (on ? accent : (beat ? dim.withAlpha (0.55f) : dim.withAlpha (0.25f)));
        g.fillRoundedRectangle (x + 1.0f, y, cw - 2.0f, ch, 2.0f);
    }
}

void RhythmStrip::set (int r, int cell)
{
    if (r != rhythm || cell != current)
    {
        rhythm = r;
        current = cell;
        repaint();
    }
}

void RhythmStrip::paint (juce::Graphics& g)
{
    auto r = getLocalBounds().toFloat();
    const auto& lib = modsync::rhythmLibrary();
    auto top = r.removeFromTop (16.0f);
    g.setFont (juce::FontOptions (11.0f, juce::Font::bold));
    if (rhythm <= 0 || rhythm > (int) lib.size())
    {
        g.setColour (dim);
        g.drawText ("RHYTHM OFF", top, juce::Justification::centredLeft);
        g.setFont (juce::FontOptions (12.5f));
        g.setColour (text);
        g.drawFittedText ("The Rhythm output sends the same pulses as the Clock (chase clocks "
                          "included), so row 3 of the 568 runs with rows 1 and 2.",
                          r.reduced (0.0f, 6.0f).toNearestInt(), juce::Justification::topLeft, 3);
        return;
    }

    const auto& p = lib[(size_t) rhythm - 1];
    static const char* gridNames[] = { "", "quarters", "8ths", "8th triplets", "16ths", "", "16th triplets" };
    const juce::String gridName = p.grid >= 1 && p.grid <= 6 ? juce::String (gridNames[p.grid]) : juce::String (p.grid) + " per beat";
    g.setColour (dim);
    g.drawText (juce::String (p.group).toUpperCase() + "   " + juce::String (p.meter) + "   " + gridName + "   "
                    + juce::String ((int) p.hits.size()) + (p.hits.size() == 1 ? " cell" : " cells")
                    + (p.mutate ? "   mutates every 2 bars" : ""),
                top, juce::Justification::centredLeft);

    r.removeFromTop (6.0f);
    const int n = (int) p.hits.size();
    const int perRow = juce::jmax (n, 16) > 32 ? 32 : juce::jmax (n, 1);
    const float cw = juce::jmin (r.getWidth() / (float) juce::jmax (perRow, 8), 30.0f);
    const float ch = juce::jmin (22.0f, r.getHeight() - 2.0f);
    for (int i = 0; i < n; ++i)
    {
        const float x = r.getX() + (float) (i % perRow) * cw, y = r.getY() + (float) (i / perRow) * (ch + 3.0f);
        const char sym = p.hits[(size_t) i];
        const bool hit = sym != '.';
        const bool on = i == current;
        juce::Rectangle<float> cell (x + 1.5f, y, cw - 3.0f, ch);
        const juce::Colour pink (0xfff07bd0);
        g.setColour (hit ? (on ? pink.brighter (0.4f) : pink.withAlpha (0.75f)) : (on ? dim.withAlpha (0.7f) : dim.withAlpha (0.2f)));
        g.fillRoundedRectangle (cell, 3.0f);
        if (on)
        {
            g.setColour (text);
            g.drawRoundedRectangle (cell, 3.0f, 1.5f);
        }
        if (sym >= '2' && sym <= '9')
        {
            g.setColour (bg);
            g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
            g.drawText (juce::String::charToString ((juce::juce_wchar) sym), cell, juce::Justification::centred);
        }
    }
}

//==============================================================================
ModSyncEditor::ModSyncEditor (ModSyncProcessor& p)
    : AudioProcessorEditor (p), proc (p)
{
    setLookAndFeel (&lnf);

    add ("advance");      add ("latency", "Latency");
    add ("swing");        add ("swingOn", "Swing On");
    add ("groove", "Groove");               add ("grooveAmount", "Amount");
    add ("rhythm", "Rhythm (568 row 3)");   add ("rhythmPhase", "Rhythm Phase");
    add ("resolution", "Clock Resolution"); add ("startMode", "Start Behaviour"); add ("chase", "Mid-pattern Start");
    add ("patternSteps", "Pattern");        add ("patternBars", "Bars");
    add ("resetLead", "Reset Lead");        add ("chaseInterval", "Chase");
    add ("resync", "Reset Every Pattern");  add ("resetOnStop", "Reset On Stop");
    add ("outCoupling", "Interface Outputs"); add ("pulseWidth", "Pulse Width"); add ("level", "Level");
    add ("calPulse", "Calibrate Through");  add ("midiInput", "MIDI Gate Input");
    add ("calReported", "Host Round Trip"); add ("calMargin", "Pitch Margin");  add ("midiNotes", "MIDI Notes");

    for (auto* led : { &clockLed, &resetLed, &runLed, &barLed, &rhythmLed, &chaseLed, &waitLed })
        addAndMakeVisible (*led);
    addAndMakeVisible (stepStrip);
    addAndMakeVisible (rhythmStrip);

    presetButton.setTooltip ("Settings for the Moon 568: 1/16, pattern 32 steps (Bars: use steps), Reset then clock plays step 1, "
                             "Reset Lead 10 ms, Chase 10 ms, Reset Every Pattern on");
    presetButton.onClick = [this] { proc.applyMoon568Preset(); };
    lanesButton.setTooltip ("MIDI channel 1-4 -> gate / trigger lanes on outputs 5-8");
    lanesButton.onClick = [this] { openLanes(); };
    addAndMakeVisible (presetButton);
    addAndMakeVisible (lanesButton);

    calibrateButton.onClick = [this]
    {
        if (proc.calibrationState() == modsync::Calibrator::State::Running)
            proc.cancelCalibration();
        else if (! proc.startCalibration())
            resultText.setText ("Stop the transport first: calibration needs the outputs to itself.");
        showingMidi = false;
        shownState = -1;
    };
    midiButton.onClick = [this]
    {
        using MS = modsync::MidiLatencyMeter::State;
        const auto st = proc.midiState();
        midiError = {};
        if (st == MS::Armed || st == MS::Measuring)
            proc.stopMidiMeasurement();
        else
            midiError = proc.startMidiMeasurement();
        showingMidi = true;
        shownMidiState = -1;
    };
    applyButton.onClick = [this] { proc.applyCalibration(); refreshCalibration(); };
    for (auto* b : { &calibrateButton, &applyButton, &midiButton })
        addAndMakeVisible (*b);

    resultText.setMultiLine (true);
    resultText.setReadOnly (true);
    resultText.setCaretVisible (false);
    resultText.setFont (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), 12.5f, juce::Font::plain));
    resultText.setColour (juce::TextEditor::backgroundColourId, bg);
    resultText.setColour (juce::TextEditor::textColourId, text);
    resultText.setColour (juce::TextEditor::outlineColourId, panel.brighter (0.2f));
    addAndMakeVisible (resultText);
    addAndMakeVisible (cvGraph);

    statusLabel.setColour (juce::Label::textColourId, dim);
    statusLabel.setFont (juce::FontOptions (12.5f));
    addAndMakeVisible (statusLabel);

    setSize (1040, 920);
    refreshCalibration();                       // also labels the buttons
    showingMidi = proc.midiWasLastActivity();
    if (showingMidi)
        refreshMidi();
    for (int i = 0; i < modsync::kNumOutputs; ++i)
        lastActivity[(size_t) i] = proc.outputActivity[(size_t) i].load();
    lastStartCount = proc.startCount.load();
    startTimerHz (30);
}

ModSyncEditor::~ModSyncEditor()
{
    stopTimer();
    setLookAndFeel (nullptr);
}

ParamControl& ModSyncEditor::add (const char* paramId, const juce::String& caption)
{
    auto c = makeControl (proc.apvts, *this, paramId, caption);
    auto& ref = *c;
    controls[paramId] = std::move (c);
    return ref;
}

ParamControl& ModSyncEditor::control (const char* paramId)
{
    return *controls.at (paramId);
}

void ModSyncEditor::placeKnob (const char* id, juce::Rectangle<int> r)   { layoutControl (control (id), r); }
void ModSyncEditor::placeBox (const char* id, juce::Rectangle<int> r)    { layoutControl (control (id), r); }
void ModSyncEditor::placeToggle (const char* id, juce::Rectangle<int> r) { layoutControl (control (id), r); }

void ModSyncEditor::openLanes()
{
    juce::CallOutBox::launchAsynchronously (std::make_unique<LanesPanel> (proc.apvts), lanesButton.getBounds(), this);
}

void ModSyncEditor::paint (juce::Graphics& g)
{
    g.fillAll (bg);

    // "ROBOTMAKERS MODSYNC", stacked, as on Filament
    g.setColour (text);
    g.setFont (juce::FontOptions (15.5f, juce::Font::bold));
    g.drawFittedText ("ROBOTMAKERS", 20, 9, 150, 18, juce::Justification::centredLeft, 1, 0.8f);
    g.setColour (accent);
    g.setFont (juce::FontOptions (26.0f, juce::Font::bold));
    g.drawFittedText ("MODSYNC", 20, 25, 150, 30, juce::Justification::centredLeft, 1, 0.8f);
    g.setColour (dim);
    g.setFont (juce::FontOptions (12.0f));
    g.drawText (juce::String::fromUTF8 ("Cubase \xe2\x86\x92 modular sync \xc2\xb7 latency & pitch calibration"),
                20, 56, 310, 16, juce::Justification::centredLeft);

    for (const auto* pnl : { &timingPanel, &groovePanel, &seqPanel, &outPanel, &calPanel })
        drawPanel (g, pnl->bounds, pnl->title);
}

void ModSyncEditor::resized()
{
    const int m = 14, gap = 10;
    auto area = getLocalBounds().reduced (m, 0);

    // header: title | lights | pattern step | buttons
    auto header = area.removeFromTop (80);
    header.removeFromLeft (290);
    auto buttons = header.removeFromRight (160);
    presetButton.setBounds (buttons.getX(), 12, 160, 26);
    lanesButton.setBounds (buttons.getX(), 44, 160, 26);
    header.removeFromRight (14);
    stepStrip.setBounds (header.removeFromRight (190).withTrimmedTop (16).withHeight (40));
    header.removeFromRight (14);
    auto leds = header.withTrimmedTop (12).withHeight (52);
    const int lw = juce::jmin (50, leds.getWidth() / 7);
    for (auto* led : { &clockLed, &resetLed, &runLed, &barLed, &rhythmLed, &chaseLed, &waitLed })
        led->setBounds (leds.removeFromLeft (lw));

    statusLabel.setBounds (area.removeFromBottom (26).withTrimmedBottom (4));
    area.removeFromBottom (4);

    // row 1: timing | sequencer | outputs
    auto row1 = area.removeFromTop (236);
    area.removeFromTop (gap);
    timingPanel.bounds = row1.removeFromLeft (200);  row1.removeFromLeft (gap);
    outPanel.bounds    = row1.removeFromRight (196); row1.removeFromRight (gap);
    seqPanel.bounds    = row1;

    auto knobRow = [] (juce::Rectangle<int> r, int n) { return r.getWidth() / n; };
    {
        auto r = timingPanel.bounds.reduced (10).withTrimmedTop (22);
        const int w = knobRow (r, 2);
        placeKnob ("advance", r.removeFromLeft (w).withHeight (118));
        placeKnob ("latency", r.removeFromLeft (w).withHeight (118));
    }
    {
        auto r = seqPanel.bounds.reduced (12).withTrimmedTop (22);
        auto boxes = r.removeFromLeft (juce::jmin (240, r.getWidth() / 2));
        r.removeFromLeft (12);
        placeBox ("resolution", boxes.removeFromTop (40)); boxes.removeFromTop (12);
        placeBox ("startMode", boxes.removeFromTop (40));  boxes.removeFromTop (12);
        placeBox ("chase", boxes.removeFromTop (40));
        auto knobs = r.removeFromTop (118);
        const int w = knobRow (knobs, 4);
        placeKnob ("patternSteps", knobs.removeFromLeft (w));
        placeKnob ("patternBars", knobs.removeFromLeft (w));
        placeKnob ("resetLead", knobs.removeFromLeft (w));
        placeKnob ("chaseInterval", knobs.removeFromLeft (w));
        r.removeFromTop (14);
        auto toggles = r.removeFromTop (30);
        placeToggle ("resync", toggles.removeFromLeft (toggles.getWidth() / 2).withTrimmedRight (5));
        placeToggle ("resetOnStop", toggles.withTrimmedLeft (5));
    }
    {
        auto r = outPanel.bounds.reduced (10).withTrimmedTop (22);
        placeBox ("outCoupling", r.removeFromTop (40));
        r.removeFromTop (12);
        const int w = knobRow (r, 2);
        placeKnob ("pulseWidth", r.removeFromLeft (w).withHeight (118));
        placeKnob ("level", r.removeFromLeft (w).withHeight (118));
    }

    // row 2: groove (swing) and the rhythm output
    groovePanel.bounds = area.removeFromTop (150);
    area.removeFromTop (gap);
    {
        auto r = groovePanel.bounds.reduced (12).withTrimmedTop (20);
        placeKnob ("swing", r.removeFromLeft (92).withHeight (112));
        r.removeFromLeft (6);
        auto col = r.removeFromLeft (170);
        col.removeFromTop (8);
        placeBox ("swingOn", col.removeFromTop (40));
        col.removeFromTop (10);
        placeBox ("groove", col.removeFromTop (40));
        r.removeFromLeft (4);
        placeKnob ("grooveAmount", r.removeFromLeft (86).withHeight (112));
        r.removeFromLeft (16);
        auto rcol = r.removeFromLeft (250);
        rcol.removeFromTop (8);
        placeBox ("rhythm", rcol.removeFromTop (40));
        rcol.removeFromTop (10);
        placeBox ("rhythmPhase", rcol.removeFromTop (40));
        r.removeFromLeft (20);
        rhythmStrip.setBounds (r.withTrimmedTop (8));
    }

    // row 3: Q960 graph | calibration
    graphPanel.bounds = area.removeFromLeft (area.getWidth() / 2 - gap / 2);
    area.removeFromLeft (gap);
    calPanel.bounds = area;
    cvGraph.setBounds (graphPanel.bounds);
    {
        auto r = calPanel.bounds.reduced (12).withTrimmedTop (22);
        auto boxes = r.removeFromTop (40);
        placeBox ("calPulse", boxes.removeFromLeft (boxes.getWidth() / 2).withTrimmedRight (6));
        placeBox ("midiInput", boxes.withTrimmedLeft (6));
        r.removeFromTop (8);
        auto knobs = r.removeFromTop (104);
        const int w = knobRow (knobs, 3);
        placeKnob ("calReported", knobs.removeFromLeft (w));
        placeKnob ("calMargin", knobs.removeFromLeft (w));
        placeKnob ("midiNotes", knobs.removeFromLeft (w));
        r.removeFromTop (8);
        auto row = r.removeFromTop (30);
        const int bw = (row.getWidth() - 16) / 3;
        calibrateButton.setBounds (row.removeFromLeft (bw)); row.removeFromLeft (8);
        applyButton.setBounds (row.removeFromLeft (bw));     row.removeFromLeft (8);
        midiButton.setBounds (row);
        r.removeFromTop (8);
        resultText.setBounds (r);
    }
}

void ModSyncEditor::timerCallback()
{
    // indicator lights
    Led* outLeds[] = { &clockLed, &resetLed, nullptr, &barLed };
    for (int i = 0; i < 4; ++i)
    {
        const auto a = proc.outputActivity[(size_t) i].load();
        if (a != lastActivity[(size_t) i])
        {
            lastActivity[(size_t) i] = a;
            if (outLeds[i] != nullptr) outLeds[i]->flash();
        }
    }
    runLed.setOn (proc.isPlaying());
    waitLed.setOn (proc.isWaitingForPattern());
    if (proc.startCount.load() != lastStartCount)
    {
        lastStartCount = proc.startCount.load();
        if (proc.startChase.load() > 0) chaseLed.flash();
    }
    {
        const auto a = proc.outputActivity[(size_t) modsync::kRhythm].load();
        if (a != lastActivity[(size_t) modsync::kRhythm])
        {
            lastActivity[(size_t) modsync::kRhythm] = a;
            rhythmLed.flash();
        }
    }
    for (auto* led : { &clockLed, &resetLed, &barLed, &rhythmLed, &chaseLed })
        led->decay();
    stepStrip.set (proc.isPlaying() ? proc.patternStep.load() : -1, proc.patternLength.load());
    rhythmStrip.set ((int) proc.apvts.getRawParameterValue ("rhythm")->load(), proc.isPlaying() ? proc.rhythmCell.load() : -1);

    if (++tick % 3 != 0)
        return;     // the rest at 10 Hz

    juce::String s;
    s << (proc.isPlaying() ? "Playing" : "Stopped")
      << "   |   latency " << juce::String (proc.activeLatencyMs(), 0) << " ms"
      << "   |   " << proc.tsNum.load() << "/" << proc.tsDen.load() << ", pattern " << proc.patternLength.load() << " steps";
    if (proc.apvts.getRawParameterValue ("patternBars")->load() >= 0.5f)
        s << " (" << (int) proc.apvts.getRawParameterValue ("patternBars")->load() << " bars)";
    if (proc.latencyChangePending())
        s << " (new budget applies when stopped)";
    if (proc.apvts.getRawParameterValue ("outCoupling")->load() < 0.5f)
        s << "   |   AC outputs";
    if (proc.startCount.load() > 0)
    {
        s << "   |   last start: ";
        const double past = proc.startMsAfterStep.load();
        if (past < 0.05) s << "on a step";
        else             s << juce::String (past, 1) << " ms after a step";
        if (proc.startWaited.load())          s << ", waited for pattern";
        else if (proc.startChase.load() > 0)  s << ", " << proc.startChase.load() << " chase clock" << (proc.startChase.load() > 1 ? "s" : "");
    }
    statusLabel.setText (s, juce::dontSendNotification);

    if (showingMidi)
    {
        if ((int) proc.midiState() != shownMidiState || proc.midiNotesMeasured() != shownMidiCount)
            refreshMidi();
        if ((int) proc.calibrationState() != shownState && proc.calibrationState() == modsync::Calibrator::State::Running)
            showingMidi = false;
        return;
    }
    const int st = (int) proc.calibrationState();
    if (st != shownState || proc.calibrationState() == modsync::Calibrator::State::Running)
        refreshCalibration();
}

void ModSyncEditor::refreshMidi()
{
    using MS = modsync::MidiLatencyMeter::State;
    const auto state = proc.midiState();
    shownMidiState = (int) state;
    shownMidiCount = proc.midiNotesMeasured();
    midiButton.setButtonText (state == MS::Armed || state == MS::Measuring ? "Stop MIDI" : "Measure MIDI");

    auto ms = [] (double v) { return juce::String (v, 2) + " ms"; };
    juce::String t;
    t << "MIDI LATENCY (e.g. Encore Expressionist)\n\n";
    if (midiError.isNotEmpty())
    {
        t << midiError;
        resultText.setText (t, juce::dontSendNotification);
        return;
    }
    switch (state)
    {
        case MS::Idle:
            t << "Patch a converter gate output to the MIDI Gate Input,\n"
                 "play a MIDI part with one short note on every beat\n"
                 "to the converter, and press Measure MIDI.";
            break;
        case MS::Armed:
            t << "Ready: press Play in Cubase.\n(Don't use the cycle loop while measuring.)";
            break;
        case MS::Measuring:
            t << "Measuring... " << proc.midiNotesMeasured() << " / " << proc.midiNotesWanted() << " notes\n"
              << "Stop MIDI ends early and keeps what was measured.";
            break;
        case MS::Captured:
            t << "Analysing...";
            break;
        case MS::Aborted:
            t << "Stopped before 4 notes were measured.\n"
                 "Check the gate patch, the MIDI Gate Input setting,\n"
                 "and that the return track is monitored and sent to ModSync.";
            break;
        case MS::Done:
        {
            const auto& r = proc.midiResult();
            t << "Notes measured: " << r.lateness.count << "  (round trip used " << ms (r.roundTripMs) << ")\n\n"
              << "Gate vs. grid: " << ms (r.lateness.median) << (r.lateness.median >= 0 ? " late" : " early") << " (median)\n"
              << "  earliest " << ms (r.lateness.min) << ", latest " << ms (r.lateness.max) << "\n"
              << "  jitter: spread " << ms (r.jitterMs) << ", std. dev. " << ms (r.stdDevMs) << "\n\n"
              << "=> Set the Delay of the converter's MIDI track(s)\n"
              << "   in the Cubase Inspector to " << ms (r.suggestedTrackDelayMs) << "\n";
            if (r.lateness.median < -0.5 * proc.activeLatencyMs())
                t << "\n   The gates come out early by about the plugin latency:\n"
                     "   Cubase isn't delaying MIDI to this port for plugin\n"
                     "   latency. The track delay above corrects that too.\n";
            if (r.jitterMs > 2.0)
                t << "\nJitter over 2 ms: fine for sustained parts; for tight\n"
                     "percussive parts use ModSync's lanes or the 568 instead.\n";
            break;
        }
    }
    resultText.setText (t, juce::dontSendNotification);
}

void ModSyncEditor::refreshCalibration()
{
    using State = modsync::Calibrator::State;
    const auto state = proc.calibrationState();
    shownState = (int) state;
    calibrateButton.setButtonText (state == State::Running ? "Cancel" : "Calibrate");

    const auto& r = proc.calibrationResult();
    cvGraph.setResult (state == State::Done ? &r : nullptr);
    applyButton.setEnabled (state == State::Done && r.advanceValid);
    applyButton.setButtonText (proc.calibratedLane() ? "Apply Lane Advance" : "Apply Advance");

    auto ms = [] (double v) { return juce::String (v, 2) + " ms"; };
    auto stat = [&] (const char* name, const modsync::Stat& st) -> juce::String
    {
        if (st.count == 0)
            return juce::String (name) + "no response\n";
        juce::String line = juce::String (name) + ms (st.median) + "  (spread " + ms (st.spread()) + ", n=" + juce::String (st.count);
        if (st.max - st.min > st.spread() + 1.0)
            line << ", outliers to " << ms (st.max - st.median > st.median - st.min ? st.max : st.min);
        return line + ")\n";
    };

    juce::String t;
    switch (state)
    {
        case State::Idle:
            t << "Stop the transport, patch the returns, press Calibrate.\n\n"
                 "Return A left : mult of the Clock output (loopback)\n"
                 "Return A right: voice audio\n"
                 "Return B left : VCO audio (follows Q960 row 1,\n"
                 "                lowest note >= 800 Hz, no VCA)\n"
                 "Return B right: 511AC gate out\n\n"
                 "Each pulse steps the 568, so press Play once afterwards:\n"
                 "the start reset puts everything back on step 1.";
            break;
        case State::Running:
            t << "Measuring... " << juce::roundToInt (proc.calibrationProgress() * 100.0) << " %";
            break;
        case State::Captured:
            t << "Analysing...";
            break;
        case State::Aborted:
            t << "Calibration stopped (transport started or cancelled).";
            break;
        case State::Done:
            t << "Pulses sent: " << r.pulsesSent << "\n\n"
              << "Round trip after each pulse:\n"
              << stat ("  loopback   ", r.ref)
              << stat ("  voice      ", r.voice)
              << stat ("  pitch (5c) ", r.pitchFine)
              << stat ("  gate opens ", r.gate) << "\n";
            if (r.advanceValid)
            {
                t << "Modular response: " << ms (r.moduleDelayMs) << "\n";
                if (r.driverErrorKnown)
                    t << "Unreported interface latency: " << ms (r.driverErrorMs) << "\n";
                t << "=> " << (proc.calibratedLane() ? "Lane Advance" : "Advance") << " = " << ms (r.suggestedAdvanceMs) << "\n";
            }
            else
            {
                t << "No advance: need the voice return plus the loopback\n"
                     "(or the host's round-trip latency).\n";
            }
            if (r.voice.count > 0 && r.voice.spread() > 2.0)
                t << "Voice timing spread over 2 ms: check the 568 clock input,\n"
                     "and use a fast envelope attack while calibrating.\n";
            t << "\n";
            if (r.ref.count >= 3 && (r.gate.count > 0 || r.pitchFine.count > 0))
            {
                // The same events, measured from the moment the clock reaches the modular.
                t << "After the clock (loopback removed):\n";
                if (r.gate.count > 0)
                    t << "  gate delay (568 + 511AC)     " << ms (r.gate.median - r.ref.median) << "\n";
                if (r.pitchFine.count > 0)
                    t << "  pitch within " << juce::String (juce::roundToInt (r.coarseCents)) << " cents        " << ms (r.pitchCoarse.median - r.ref.median) << "\n"
                      << "  pitch within " << juce::String (juce::roundToInt (r.fineCents)) << " cents         " << ms (r.pitchFine.median - r.ref.median) << "\n";
                t << "\n";
            }
            if (r.pitchSignal)
            {
                t << "VCO seen: " << juce::roundToInt (r.pitchLowHz) << " - " << juce::roundToInt (r.pitchHighHz)
                  << " Hz, " << r.pitchStepsMeasured << " of " << r.pulsesSent << " steps measured\n";
                if (r.pitchLowHz < 450.0)
                    t << "=> The VCO is too low for good timing: raise its coarse\n"
                         "   tune until the lowest note is 800 Hz or more.\n";
                else if (r.pitchStepsMeasured < r.pulsesSent / 2)
                    t << "=> Many steps not measured: use a plain waveform (sine,\n"
                         "   triangle, saw) straight to the input, and give Q960\n"
                         "   row 1 different pitches on its stages.\n";
                t << "\n";
            }
            if (r.marginValid)
            {
                t << "At the gate: " << juce::roundToInt (r.errorAtGate.max) << " cents off (worst), "
                  << juce::roundToInt (r.errorAtGate.median) << " typical\n"
                  << "Gate margin (worst): " << ms (r.marginCoarse.min) << " to " << juce::String (juce::roundToInt (r.coarseCents)) << " c, "
                  << ms (r.marginFine.min) << " to " << juce::String (juce::roundToInt (r.fineCents)) << " c\n";
                if (r.inTuneAtGate)
                {
                    t << "=> OK: every note is within " << juce::roundToInt (r.errorAtGate.max)
                      << " cents of its pitch when its gate opens.\n";
                }
                else if (r.suggestedExtraGateDelayFineMs > 0.0)
                {
                    t << "=> The gate opens before the note is in tune.\n";
                    if (r.suggestedExtraGateDelayCoarseMs > 0.0)
                        t << "   Turn the 511AC delay up by about " << ms (r.suggestedExtraGateDelayCoarseMs)
                          << " (" << juce::roundToInt (r.coarseCents) << " c)\n"
                             "   to " << ms (r.suggestedExtraGateDelayFineMs) << " (" << juce::roundToInt (r.fineCents) << " c),";
                    else
                        t << "   Within " << juce::roundToInt (r.coarseCents) << " c already; turn the 511AC up by\n"
                             "   " << ms (r.suggestedExtraGateDelayFineMs) << " to be within " << juce::roundToInt (r.fineCents) << " c,";
                    t << " then calibrate again.\n"
                         "   Trust your ears for where the slide stops.\n";
                }
                else
                    t << "=> OK: every note is in tune before its gate opens.\n";
            }
            else if (! r.pitchSignal)
            {
                t << "Pitch not measured: patch a VCO (following Q960 row 1,\n"
                     "lowest note >= 800 Hz, no VCA) into Return B left.\n";
            }
            else if (r.pitchStepsMeasured < 2)
            {
                t << "Pitch margin not measured: too few usable pitch steps\n"
                     "(see the VCO line above).\n";
            }
            else
            {
                t << "Pitch margin not measured: patch the 511AC gate (mult of\n"
                     "OUT 1) to Return B right.\n";
            }
            break;
    }
    resultText.setText (t, juce::dontSendNotification);
}

// =======================================================================================
void CvSettleGraph::setResult (const modsync::CalibrationResult* r)
{
    const bool newValid = r != nullptr && ! r->pitchCurves.empty() && r->ref.count >= 3;
    if (! newValid)
    {
        if (valid || ! curves.empty()) { valid = false; curves.clear(); repaint(); }
        return;
    }
    valid = true;
    curves = r->pitchCurves;
    stepMs = r->curveStepMs;
    refMs = r->ref.median;
    startMs = r->pitchStart.median - refMs;
    coarseMs = r->pitchCoarse.median - refMs;
    fineMs = r->pitchFine.median - refMs;
    coarseCents = r->coarseCents;
    fineCents = r->fineCents;
    hasGate = r->gate.count > 0;
    gateMs = hasGate ? r->gate.median - refMs : 0.0;
    errorAtGate = r->errorAtGate.count > 0 ? r->errorAtGate.median : -1.0;
    repaint();
}

void CvSettleGraph::paint (juce::Graphics& g)
{
    auto b = getLocalBounds().toFloat();
    g.setColour (panel);
    g.fillRoundedRectangle (b, 6.0f);
    g.setColour (accent);
    g.setFont (juce::FontOptions (12.5f, juce::Font::bold));
    g.drawText ("Q960 STEP: PITCH vs. TIME", b.withHeight (22.0f).withTrimmedLeft (10.0f).translated (0, 4), juce::Justification::centredLeft);

    auto plot = b.reduced (10.0f).withTrimmedTop (22.0f).withTrimmedLeft (40.0f).withTrimmedBottom (34.0f);
    if (! valid)
    {
        g.setColour (dim);
        g.setFont (juce::FontOptions (13.0f));
        g.drawFittedText ("Calibrate with Return B patched (VCO audio + 511AC gate)\nto see how each Q960 note arrives at its pitch.",
                          plot.toNearestInt(), juce::Justification::centred, 3);
        return;
    }

    // ranges: time around the step, cents just below and above the new pitch
    const double lengthMs = (double) curves.front().size() * stepMs - refMs;
    double t0 = std::floor (std::min (startMs, hasGate ? gateMs : startMs) - 2.0);
    double t1 = std::ceil (std::max (fineMs, hasGate ? gateMs : fineMs) + 6.0);
    t1 = std::min (std::max (t1, t0 + 12.0), lengthMs);
    const double y0 = -100.0, y1 = 25.0;
    auto X = [&] (double t) { return plot.getX() + (float) ((t - t0) / (t1 - t0)) * plot.getWidth(); };
    auto Y = [&] (double v) { return plot.getBottom() - (float) ((juce::jlimit (y0, y1, v) - y0) / (y1 - y0)) * plot.getHeight(); };

    // tolerance bands around the new pitch
    g.setColour (gateColour.withAlpha (0.10f));
    g.fillRect (juce::Rectangle<float>::leftTopRightBottom (plot.getX(), Y (coarseCents), plot.getRight(), Y (-coarseCents)));
    g.setColour (gateColour.withAlpha (0.18f));
    g.fillRect (juce::Rectangle<float>::leftTopRightBottom (plot.getX(), Y (fineCents), plot.getRight(), Y (-fineCents)));

    // grid
    g.setFont (juce::FontOptions (11.0f));
    const double tick = (t1 - t0) > 40.0 ? 10.0 : (t1 - t0) > 20.0 ? 5.0 : 2.0;
    for (double t = std::ceil (t0 / tick) * tick; t <= t1; t += tick)
    {
        g.setColour (dim.withAlpha (0.25f));
        g.drawVerticalLine ((int) X (t), plot.getY(), plot.getBottom());
        g.setColour (dim);
        g.drawText (juce::String ((int) t), juce::Rectangle<float> (X (t) - 20.0f, plot.getBottom() + 2.0f, 40.0f, 14.0f), juce::Justification::centred);
    }
    g.drawText ("ms after the clock reaches the modular", juce::Rectangle<float> (plot.getX(), plot.getBottom() + 16.0f, plot.getWidth(), 14.0f),
                juce::Justification::centred);
    for (int c : { -100, -50, -20, 0, 20 })
    {
        g.setColour (c == 0 ? dim.withAlpha (0.6f) : dim.withAlpha (0.2f));
        g.drawHorizontalLine ((int) Y (c), plot.getX(), plot.getRight());
        g.setColour (dim);
        g.drawText (c == 0 ? juce::String ("new") : juce::String (c) + juce::String::fromUTF8 ("\xc2\xa2"),
                    juce::Rectangle<float> (plot.getX() - 42.0f, Y (c) - 7.0f, 38.0f, 14.0f), juce::Justification::centredRight);
    }

    // every step, then the median of them
    auto pathFor = [&] (const std::vector<float>& c)
    {
        juce::Path p;
        bool started = false;
        for (size_t j = 0; j < c.size(); ++j)
        {
            const double t = (double) j * stepMs - refMs;
            if (t < t0 || t > t1) continue;
            if (! started) { p.startNewSubPath (X (t), Y (c[j])); started = true; }
            else p.lineTo (X (t), Y (c[j]));
        }
        return p;
    };
    g.setColour (cvColour.withAlpha (0.28f));
    for (const auto& c : curves)
        g.strokePath (pathFor (c), juce::PathStrokeType (1.0f));

    std::vector<float> median (curves.front().size()), column;
    for (size_t j = 0; j < median.size(); ++j)
    {
        column.clear();
        for (const auto& c : curves) if (j < c.size()) column.push_back (c[j]);
        std::nth_element (column.begin(), column.begin() + (long) column.size() / 2, column.end());
        median[j] = column[column.size() / 2];
    }
    g.setColour (cvColour);
    g.strokePath (pathFor (median), juce::PathStrokeType (2.2f));

    // markers and their labels (on small backings so lines don't cross them)
    struct Label { double t; juce::Colour c; juce::String text; int row; };
    std::vector<Label> labels;
    auto marker = [&] (double t, juce::Colour c, const juce::String& label, int row)
    {
        if (t < t0 || t > t1) return;
        g.setColour (c);
        g.drawLine (X (t), plot.getY(), X (t), plot.getBottom(), 1.5f);
        labels.push_back ({ t, c, label, row });
    };
    const auto cent = juce::String::fromUTF8 ("\xc2\xa2");
    marker (coarseMs, warnColour, juce::String (juce::roundToInt (coarseCents)) + cent + " " + juce::String (coarseMs, 1) + " ms", 0);
    marker (fineMs, cvColour.brighter (0.3f), juce::String (juce::roundToInt (fineCents)) + cent + " " + juce::String (fineMs, 1) + " ms", 1);
    if (hasGate)
        marker (gateMs, gateColour, "gate " + juce::String (gateMs, 1) + " ms", 2);

    const juce::FontOptions labelFont (11.0f, juce::Font::bold);
    g.setFont (labelFont);
    for (const auto& l : labels)
    {
        const float w = juce::GlyphArrangement::getStringWidth (juce::Font (labelFont), l.text) + 8.0f;
        float lx = X (l.t) + 4.0f;
        if (lx + w > plot.getRight()) lx = X (l.t) - 4.0f - w;
        const juce::Rectangle<float> box (lx, plot.getBottom() - 20.0f - 15.0f * (float) (2 - l.row) - 22.0f, w, 14.0f);
        g.setColour (panel.withAlpha (0.9f));
        g.fillRoundedRectangle (box, 3.0f);
        g.setColour (l.c);
        g.drawText (l.text, box, juce::Justification::centred);
    }

    if (hasGate && errorAtGate >= 0.0)
    {
        const bool ok = errorAtGate <= fineCents;
        const juce::String msg = "at the gate: " + juce::String (juce::roundToInt (errorAtGate)) + cent + " from the new pitch";
        const juce::FontOptions f (12.0f, juce::Font::bold);
        g.setFont (f);
        const float w = juce::GlyphArrangement::getStringWidth (juce::Font (f), msg) + 10.0f;
        const juce::Rectangle<float> box (plot.getRight() - w - 4.0f, plot.getBottom() - 20.0f, w, 16.0f);
        g.setColour (panel.withAlpha (0.92f));
        g.fillRoundedRectangle (box, 3.0f);
        g.setColour (ok ? gateColour : errorAtGate <= coarseCents ? warnColour : badColour);
        g.drawText (msg, box, juce::Justification::centred);
    }
}
