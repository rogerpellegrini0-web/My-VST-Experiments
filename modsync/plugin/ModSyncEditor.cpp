#include "ModSyncEditor.h"

namespace
{
    const juce::Colour bg     { 0xff1c1f24 };
    const juce::Colour panel  { 0xff262a31 };
    const juce::Colour accent { 0xff6cc3a0 };
    const juce::Colour text   { 0xffe6e6e6 };
    const juce::Colour dim    { 0xff9aa0a8 };
    const juce::Colour cvColour   { 0xff6ea4f5 };
    const juce::Colour gateColour { 0xff5fcf8a };
    const juce::Colour warnColour { 0xfff0a04b };
    const juce::Colour badColour  { 0xffef6b75 };
    constexpr int rowH = 24;
    constexpr int titleH = 26;
}

ModSyncEditor::ModSyncEditor (ModSyncProcessor& p)
    : AudioProcessorEditor (p), proc (p)
{
    addGroup ("TIMING",    { "advance", "laneAdvance", "latency" });
    addGroup ("SEQUENCER", { "resolution", "patternSteps", "startMode", "chase", "resetLead",
                             "chaseInterval", "resync", "resetOnStop" });
    addGroup ("OUTPUTS", { "outCoupling", "pulseWidth", "level" });
    juce::StringArray laneIds;
    for (int i = 1; i <= modsync::kNumLanes; ++i)
        laneIds.addArray ({ "lane" + juce::String (i) + "Mode", "lane" + juce::String (i) + "Trim" });
    laneIds.add ("retrigGap");
    addGroup ("MIDI LANES  (MIDI channel 1-4 -> Lane 1-4)", laneIds);

    // The calibration group is built like the others, then gets the buttons and report.
    addGroup ("CALIBRATION", { "calPulse", "calReported", "calCvInput", "calMargin", "midiInput", "midiNotes" });
    calGroup = std::move (groups.back());
    groups.pop_back();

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
    addAndMakeVisible (midiButton);
    applyButton.onClick = [this] { proc.applyCalibration(); refreshCalibration(); };
    addAndMakeVisible (calibrateButton);
    addAndMakeVisible (applyButton);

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
    addAndMakeVisible (statusLabel);

    setSize (900, 980);
    refreshCalibration();                       // also labels the buttons
    showingMidi = proc.midiWasLastActivity();
    if (showingMidi)
        refreshMidi();
    startTimerHz (10);
}

ModSyncEditor::~ModSyncEditor()
{
    stopTimer();
}

void ModSyncEditor::addGroup (const juce::String& title, std::initializer_list<const char*> ids)
{
    juce::StringArray a;
    for (auto* id : ids) a.add (id);
    addGroup (title, a);
}

void ModSyncEditor::addGroup (const juce::String& title, const juce::StringArray& ids)
{
    Group g;
    g.title = title;
    for (const auto& id : ids)
    {
        auto* param = proc.apvts.getParameter (id);
        if (param == nullptr)
            continue;
        auto row = std::make_unique<Row>();
        row->label.setText (param->getName (64), juce::dontSendNotification);
        row->label.setColour (juce::Label::textColourId, text);

        if (auto* choice = dynamic_cast<juce::AudioParameterChoice*> (param))
        {
            auto box = std::make_unique<juce::ComboBox>();
            box->addItemList (choice->choices, 1);
            row->comboAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ComboBoxAttachment> (proc.apvts, id, *box);
            row->control = std::move (box);
        }
        else if (dynamic_cast<juce::AudioParameterBool*> (param) != nullptr)
        {
            auto t = std::make_unique<juce::ToggleButton>();
            row->buttonAttachment = std::make_unique<juce::AudioProcessorValueTreeState::ButtonAttachment> (proc.apvts, id, *t);
            row->control = std::move (t);
        }
        else
        {
            auto s = std::make_unique<juce::Slider> (juce::Slider::LinearBar, juce::Slider::TextBoxLeft);
            s->setColour (juce::Slider::trackColourId, accent.withAlpha (0.45f));
            s->setColour (juce::Slider::textBoxTextColourId, text);
            row->sliderAttachment = std::make_unique<juce::AudioProcessorValueTreeState::SliderAttachment> (proc.apvts, id, *s);
            row->control = std::move (s);
        }
        addAndMakeVisible (row->label);
        addAndMakeVisible (*row->control);
        g.rows.push_back (std::move (row));
    }
    groups.push_back (std::move (g));
}

void ModSyncEditor::paint (juce::Graphics& g)
{
    g.fillAll (bg);
    g.setColour (accent);
    g.setFont (juce::FontOptions (20.0f, juce::Font::bold));
    g.drawText ("MODSYNC", 16, 8, 200, 28, juce::Justification::centredLeft);
    g.setColour (dim);
    g.setFont (juce::FontOptions (13.0f));
    g.drawText ("DAW -> modular clock, reset and gates, with latency calibration", 130, 8, 500, 28,
                juce::Justification::centredLeft);

    auto drawPanel = [&] (const Group& grp)
    {
        g.setColour (panel);
        g.fillRoundedRectangle (grp.bounds.toFloat(), 6.0f);
        g.setColour (accent);
        g.setFont (juce::FontOptions (12.5f, juce::Font::bold));
        g.drawText (grp.title, grp.bounds.getX() + 10, grp.bounds.getY() + 4, 300, titleH - 6, juce::Justification::centredLeft);
    };
    for (const auto& grp : groups) drawPanel (grp);
    drawPanel (calGroup);
}

void ModSyncEditor::layoutGroup (Group& g, juce::Rectangle<int> area)
{
    g.bounds = area;
    auto r = area.reduced (10, 0).withTrimmedTop (titleH);
    for (auto& row : g.rows)
    {
        auto line = r.removeFromTop (rowH);
        row->label.setBounds (line.removeFromLeft (160));
        row->control->setBounds (line.reduced (0, 2));
        r.removeFromTop (3);
    }
}

void ModSyncEditor::resized()
{
    auto area = getLocalBounds().reduced (12).withTrimmedTop (32);
    statusLabel.setBounds (area.removeFromBottom (22));
    area.removeFromBottom (6);

    auto left = area.removeFromLeft (area.getWidth() / 2 - 6);
    area.removeFromLeft (12);
    auto heightFor = [] (const Group& g) { return titleH + (int) g.rows.size() * (rowH + 3) + 8; };

    // Timing, sequencer and outputs on the left; lanes and calibration on the right.
    for (size_t i = 0; i < groups.size(); ++i)
    {
        auto& column = i < 3 ? left : area;
        layoutGroup (groups[i], column.removeFromTop (heightFor (groups[i])));
        column.removeFromTop (10);
    }

    // The Q960 graph fills what is left of the left column.
    cvGraph.setVisible (left.getHeight() > 140);
    cvGraph.setBounds (left);

    layoutGroup (calGroup, area);
    auto r = area.reduced (10, 0).withTrimmedTop (heightFor (calGroup));
    auto buttons = r.removeFromTop (28);
    calibrateButton.setBounds (buttons.removeFromLeft (110));
    buttons.removeFromLeft (8);
    applyButton.setBounds (buttons.removeFromLeft (150));
    buttons.removeFromLeft (8);
    midiButton.setBounds (buttons.removeFromLeft (140));
    r.removeFromTop (8);
    resultText.setBounds (r.withTrimmedBottom (10));
}

void ModSyncEditor::timerCallback()
{
    juce::String s;
    s << (proc.isPlaying() ? "Playing" : "Stopped")
      << "   |   reported latency " << juce::String (proc.activeLatencyMs(), 0) << " ms";
    if (proc.latencyChangePending())
        s << " (new budget applies when stopped)";
    if (proc.apvts.getRawParameterValue ("outCoupling")->load() < 0.5f)
        s << "   |   AC outputs: Run and lanes send triggers";
    if (proc.isWaitingForPattern())
        s << "   |   waiting for the next pattern start";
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
                 "Return B left : Q960 row CV\n"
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
              << stat ("  CV settled ", r.cvSettle)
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
            if (r.inputHighpassHz1 > 0.0)
                t << "CV input high-pass undone: " << juce::String (r.inputHighpassHz1, 2) << " Hz"
                  << (r.inputHighpassHz2 > 0.0 ? " + " + juce::String (r.inputHighpassHz2, 2) + " Hz" : juce::String())
                  << "\n";
            t << "\n";
            if (r.ref.count >= 3 && (r.gate.count > 0 || r.cvSettle.count > 0))
            {
                // The same events, measured from the moment the clock reaches the modular.
                t << "After the clock (loopback removed):\n";
                if (r.gate.count > 0)
                    t << "  gate delay (568 + 511AC)   " << ms (r.gate.median - r.ref.median) << "\n";
                if (r.cvSettle.count > 0)
                    t << "  Q960 CV within 5 %         " << ms (r.cvSettle5.median - r.ref.median) << "\n"
                      << "  Q960 CV within 2 %         " << ms (r.cvSettle.median - r.ref.median) << "\n";
                t << "\n";
            }
            if (r.marginValid)
            {
                t << "Q960 CV -> gate margin (worst):\n"
                  << "  to within 5 %: " << ms (r.margin5.min) << "\n"
                  << "  to within 2 %: " << ms (r.margin.min) << "\n";
                if (r.suggestedExtraGateDelayMs > 0.0)
                    t << "=> Gate opens while the CV is still moving.\n"
                         "   Turn the 511AC delay up by about " << ms (r.suggestedExtraGateDelay5Ms) << " (5 %)\n"
                         "   to " << ms (r.suggestedExtraGateDelayMs) << " (2 %), then calibrate again.\n"
                         "   2 % of an octave is about 24 cents, 5 % about 60 cents:\n"
                         "   trust your ears for where the slide stops.\n";
                else
                    t << "=> OK: the CV has settled before every gate.\n";
            }
            else
            {
                t << "Q960 margin not measured (patch Return B to see it).\n";
            }
            break;
    }
    resultText.setText (t, juce::dontSendNotification);
}

// =======================================================================================
void CvSettleGraph::setResult (const modsync::CalibrationResult* r)
{
    const bool newValid = r != nullptr && ! r->cvCurves.empty() && r->ref.count >= 3;
    if (! newValid)
    {
        if (valid || ! curves.empty()) { valid = false; curves.clear(); repaint(); }
        return;
    }
    valid = true;
    curves = r->cvCurves;
    stepMs = r->curveStepMs;
    refMs = r->ref.median;
    startMs = r->cvStart.median - refMs;
    settle5Ms = r->cvSettle5.median - refMs;
    settle2Ms = r->cvSettle.median - refMs;
    hasGate = r->gate.count > 0;
    gateMs = hasGate ? r->gate.median - refMs : 0.0;
    repaint();
}

void CvSettleGraph::paint (juce::Graphics& g)
{
    auto b = getLocalBounds().toFloat();
    g.setColour (panel);
    g.fillRoundedRectangle (b, 6.0f);
    g.setColour (accent);
    g.setFont (juce::FontOptions (12.5f, juce::Font::bold));
    g.drawText ("Q960 CV STEP (NORMALISED)", b.withHeight (22.0f).withTrimmedLeft (10.0f).translated (0, 4), juce::Justification::centredLeft);

    auto plot = b.reduced (10.0f).withTrimmedTop (22.0f).withTrimmedLeft (30.0f).withTrimmedBottom (34.0f);
    if (! valid)
    {
        g.setColour (dim);
        g.setFont (juce::FontOptions (13.0f));
        g.drawFittedText ("Calibrate with Return B patched (Q960 CV + 511AC gate)\nto see how the Q960 CV settles before the gate opens.",
                          plot.toNearestInt(), juce::Justification::centred, 3);
        return;
    }

    // ranges
    const double lengthMs = (double) curves.front().size() * stepMs - refMs;
    double t0 = std::floor (std::min (startMs, hasGate ? gateMs : startMs) - 3.0);
    double t1 = std::ceil (std::max (settle2Ms, hasGate ? gateMs : settle2Ms) + 8.0);
    t1 = std::min (std::max (t1, t0 + 15.0), lengthMs);
    const float y0 = -0.15f, y1 = 1.2f;
    auto X = [&] (double t) { return plot.getX() + (float) ((t - t0) / (t1 - t0)) * plot.getWidth(); };
    auto Y = [&] (double v) { return plot.getBottom() - (float) ((v - y0) / (y1 - y0)) * plot.getHeight(); };

    // tolerance bands around the new pitch
    g.setColour (gateColour.withAlpha (0.10f));
    g.fillRect (juce::Rectangle<float>::leftTopRightBottom (plot.getX(), Y (1.05), plot.getRight(), Y (0.95)));
    g.setColour (gateColour.withAlpha (0.16f));
    g.fillRect (juce::Rectangle<float>::leftTopRightBottom (plot.getX(), Y (1.02), plot.getRight(), Y (0.98)));

    // grid
    g.setFont (juce::FontOptions (11.0f));
    const double tick = (t1 - t0) > 40.0 ? 10.0 : 5.0;
    for (double t = std::ceil (t0 / tick) * tick; t <= t1; t += tick)
    {
        g.setColour (dim.withAlpha (0.25f));
        g.drawVerticalLine ((int) X (t), plot.getY(), plot.getBottom());
        g.setColour (dim);
        g.drawText (juce::String ((int) t), juce::Rectangle<float> (X (t) - 20.0f, plot.getBottom() + 2.0f, 40.0f, 14.0f), juce::Justification::centred);
    }
    g.drawText ("ms after the clock reaches the modular", juce::Rectangle<float> (plot.getX(), plot.getBottom() + 16.0f, plot.getWidth(), 14.0f),
                juce::Justification::centred);
    for (int level = 0; level <= 1; ++level)
    {
        const double v = (double) level;
        g.setColour (dim.withAlpha (0.5f));
        const float dashes[] { 3.0f, 3.0f };
        g.drawDashedLine (juce::Line<float> (plot.getX(), Y (v), plot.getRight(), Y (v)), dashes, 2, 1.0f);
        g.setColour (dim);
        g.drawText (level == 0 ? "old" : "new", juce::Rectangle<float> (plot.getX() - 32.0f, Y (v) - 7.0f, 28.0f, 14.0f), juce::Justification::centredRight);
    }

    // every transition, then the median of them
    auto pathFor = [&] (const std::vector<float>& c)
    {
        juce::Path p;
        bool started = false;
        for (size_t j = 0; j < c.size(); ++j)
        {
            const double t = (double) j * stepMs - refMs;
            if (t < t0 || t > t1) continue;
            const float v = juce::jlimit (y0, y1, c[j]);
            if (! started) { p.startNewSubPath (X (t), Y (v)); started = true; }
            else p.lineTo (X (t), Y (v));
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

    // markers
    struct Label { double t; juce::Colour c; juce::String text; int row; };
    std::vector<Label> labels;
    auto marker = [&] (double t, juce::Colour c, const juce::String& label, int row)
    {
        if (t < t0 || t > t1) return;
        g.setColour (c);
        g.drawLine (X (t), plot.getY(), X (t), plot.getBottom(), 1.5f);
        labels.push_back ({ t, c, label, row });
    };
    marker (settle5Ms, warnColour, "5 % " + juce::String (settle5Ms, 1) + " ms", 0);
    marker (settle2Ms, cvColour.brighter (0.3f), "2 % " + juce::String (settle2Ms, 1) + " ms", 1);
    if (hasGate)
        marker (gateMs, gateColour, "gate " + juce::String (gateMs, 1) + " ms", 2);

    // Labels go on top of all lines, each on a small backing so lines don't cross them.
    const juce::FontOptions labelFont (11.0f, juce::Font::bold);
    g.setFont (labelFont);
    for (const auto& l : labels)
    {
        const float w = juce::GlyphArrangement::getStringWidth (juce::Font (labelFont), l.text) + 8.0f;
        float lx = X (l.t) + 4.0f;
        if (lx + w > plot.getRight()) lx = X (l.t) - 4.0f - w;
        const juce::Rectangle<float> box (lx, plot.getY() + 2.0f + 15.0f * (float) l.row, w, 14.0f);
        g.setColour (panel.withAlpha (0.9f));
        g.fillRoundedRectangle (box, 3.0f);
        g.setColour (l.c);
        g.drawText (l.text, box, juce::Justification::centred);
    }

    if (hasGate)
    {
        const double m = gateMs - settle2Ms;
        g.setColour (m >= 0.0 ? gateColour : badColour);
        g.setFont (juce::FontOptions (12.0f, juce::Font::bold));
        const juce::String msg = "gate opens " + juce::String (std::abs (m), 1)
                                 + (m >= 0.0 ? " ms after the 2 % point" : " ms before the 2 % point");
        const juce::FontOptions f (12.0f, juce::Font::bold);
        g.setFont (f);
        const float w = juce::GlyphArrangement::getStringWidth (juce::Font (f), msg) + 10.0f;
        const juce::Rectangle<float> box (plot.getRight() - w - 4.0f, plot.getBottom() - 20.0f, w, 16.0f);
        g.setColour (panel.withAlpha (0.92f));
        g.fillRoundedRectangle (box, 3.0f);
        g.setColour (m >= 0.0 ? gateColour : badColour);
        g.drawText (msg, box, juce::Justification::centred);
    }
}
