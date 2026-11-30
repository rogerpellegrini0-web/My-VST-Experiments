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
    addGroup ("CALIBRATION", { "calPulse", "calReported", "calMargin", "midiInput", "midiNotes" });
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
    presetButton.setTooltip ("1/16, pattern 32, Reset then clock plays step 1, Reset Lead 10 ms, Chase Interval 10 ms, Reset Every Pattern on");
    presetButton.onClick = [this] { proc.applyMoon568Preset(); };
    addAndMakeVisible (presetButton);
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
    presetButton.setBounds (getWidth() - 12 - 150, 8, 150, 24);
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
    if (proc.startCount.load() > 0)
    {
        s << "   |   last start: ";
        const double past = proc.startMsAfterStep.load();
        if (past < 0.05) s << "on a step";
        else             s << juce::String (past, 1) << " ms after a step";
        if (proc.startWaited.load())          s << ", waited for pattern";
        else if (proc.startChase.load() > 0)  s << ", " << proc.startChase.load() << " chase clock" << (proc.startChase.load() > 1 ? "s" : "");
    }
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
