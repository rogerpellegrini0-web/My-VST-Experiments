#include "ModelDisplays.h"

using namespace filament;

namespace
{
    const juce::Colour kPanel { 0xff1e2129 };
    const juce::Colour kWell  { 0xff15171c };
    const juce::Colour kText  { 0xffd9dde6 };
    const juce::Colour kDim   { 0xff7d8494 };

    void drawPanel (juce::Graphics& g, juce::Rectangle<int> bounds, const juce::String& title, const juce::String& right)
    {
        g.setColour (kPanel);
        g.fillRoundedRectangle (bounds.toFloat(), 8.0f);
        auto top = bounds.reduced (12, 0).withTrimmedTop (5).removeFromTop (16);
        g.setColour (kDim);
        g.setFont (juce::FontOptions (11.5f, juce::Font::bold));
        g.drawText (title, top, juce::Justification::centredLeft);
        g.setFont (juce::FontOptions (11.5f));
        g.setColour (kText.withAlpha (0.8f));
        g.drawText (right, top.withTrimmedLeft (juce::GlyphArrangement::getStringWidthInt (g.getCurrentFont(), title) + 24), juce::Justification::centredRight);
    }

    void drawScope (juce::Graphics& g, juce::Rectangle<float> area, const ScopeReader::Frame& frame, float zoom, juce::Colour colour)
    {
        g.setColour (kWell);
        g.fillRoundedRectangle (area, 4.0f);
        g.setColour (kDim.withAlpha (0.3f));
        g.drawHorizontalLine (juce::roundToInt (area.getCentreY()), area.getX() + 2.0f, area.getRight() - 2.0f);
        juce::Path wave;
        const float half = area.getHeight() * 0.5f - 3.0f;
        for (int k = 0; k < OutputScope::kWavePoints; ++k)
        {
            const juce::Point<float> p (area.getX() + area.getWidth() * (float) k / (float) (OutputScope::kWavePoints - 1),
                                        area.getCentreY() - half * juce::jlimit (-1.0f, 1.0f, frame.wave[(size_t) k] * zoom));
            if (k == 0) wave.startNewSubPath (p); else wave.lineTo (p);
        }
        g.setColour (colour);
        g.strokePath (wave, juce::PathStrokeType (1.4f, juce::PathStrokeType::curved));
    }

    juce::String timeText (float seconds)
    {
        return seconds < 0.9995f ? juce::String (juce::roundToInt (seconds * 1000.0f)) + " ms"
                                 : juce::String (seconds, seconds < 9.95f ? 1 : 0) + " s";
    }
}

//==============================================================================
void ExciterDisplay::update (const ModelViewData& d, const juce::String& description, float fullScale, juce::Colour accent)
{
    wave = d.excitation;
    sampleRate = d.sampleRate;
    window = d.windowSeconds;
    steadyStart = d.steadyStart;
    steadyLength = d.steadyLength;
    title = description;
    colour = accent;

    // a fixed scale per exciter, so level and breath visibly grow; only extremes are fitted
    auto peakOf = [this] (int start, int n)
    {
        float peak = 0.0f;
        for (int i = start; i < std::min (start + n, (int) wave.size()); ++i) peak = std::max (peak, std::abs (wave[(size_t) i]));
        return peak;
    };
    scale = 1.0f / std::max (fullScale, peakOf (0, (int) std::ceil (window * sampleRate)));
    steadyScale = 0.9f / std::max (1.0e-6f, peakOf (steadyStart, steadyLength));
    repaint();
}

std::vector<ExciterDisplay::Column> ExciterDisplay::columns (const std::vector<float>& x, double start, double length, int count, float scale)
{
    std::vector<Column> out ((size_t) count);
    const double perColumn = length / count;
    auto at = [&x] (double pos)
    {
        const int i = (int) pos;
        const float f = (float) (pos - i);
        auto get = [&x] (int k) { return k >= 0 && k < (int) x.size() ? x[(size_t) k] : 0.0f; };
        return get (i) + f * (get (i + 1) - get (i));
    };
    for (int c = 0; c < count; ++c)
    {
        const double from = start + c * perColumn, to = from + perColumn;
        auto& col = out[(size_t) c];
        col.lo = std::min (at (from), at (to));
        col.hi = std::max (at (from), at (to));
        for (int i = (int) std::ceil (from); i <= (int) to && i < (int) x.size(); ++i)
        {
            col.lo = std::min (col.lo, x[(size_t) i]);
            col.hi = std::max (col.hi, x[(size_t) i]);
        }
        col.lo = juce::jlimit (-1.0f, 1.0f, col.lo * scale);
        col.hi = juce::jlimit (-1.0f, 1.0f, col.hi * scale);
    }
    return out;
}

void ExciterDisplay::drawWave (juce::Graphics& g, juce::Rectangle<float> area, const std::vector<float>& x, double start, double length, float s) const
{
    g.setColour (kWell);
    g.fillRoundedRectangle (area, 4.0f);
    const int count = 2 * (int) area.getWidth();   // half-pixel columns: sharp on high-dpi screens
    const auto cols = columns (x, start, length, count, s);
    float lowest = 0.0f;
    for (const auto& c : cols) lowest = std::min (lowest, c.lo);
    // breath and picks mostly push one way: put the zero line low then, and draw larger
    const bool oneSided = lowest > -0.25f;
    const float mid  = oneSided ? area.getBottom() - area.getHeight() * 0.22f : area.getCentreY();
    const float half = mid - area.getY() - 4.0f;
    g.setColour (kDim.withAlpha (0.3f));
    g.drawHorizontalLine (juce::roundToInt (mid), area.getX() + 2.0f, area.getRight() - 2.0f);
    juce::RectangleList<float> bars, glow;
    for (int c = 0; c < count; ++c)
    {
        const auto& col = cols[(size_t) c];
        const float px = area.getX() + 0.5f * (float) c;
        const float y1 = mid - col.hi * half, y2 = mid - col.lo * half;
        bars.addWithoutMerging ({ px, y1 - 0.6f, 0.55f, y2 - y1 + 1.2f });
        glow.addWithoutMerging ({ px, std::min (mid, y1), 0.55f, std::max (mid, y2) - std::min (mid, y1) });
    }
    g.setColour (colour.withAlpha (0.25f));
    g.fillRectList (glow);
    g.setColour (colour);
    g.fillRectList (bars);
}

void ExciterDisplay::paint (juce::Graphics& g)
{
    drawPanel (g, getLocalBounds(), "INTO THE RESONATOR", title);
    auto area = getLocalBounds().reduced (10, 0).withTrimmedTop (24).withTrimmedBottom (18).toFloat();
    if (wave.empty() || area.getHeight() < 10.0f) return;

    auto caption = [&] (juce::Rectangle<float> a, const juce::String& left, const juce::String& right)
    {
        const auto strip = juce::Rectangle<float> (a.getX(), a.getBottom() + 1.0f, a.getWidth(), 14.0f);
        g.setColour (kDim);
        g.setFont (juce::FontOptions (11.0f));
        g.drawText (left, strip, juce::Justification::centredLeft);
        g.drawText (right, strip, juce::Justification::centredRight);
    };

    if (steadyLength > 0)   // bow / breath: the attack, then a few periods close up
    {
        const auto steady = area.removeFromRight (std::floor (area.getWidth() * 0.34f));
        area.removeFromRight (6.0f);
        drawWave (g, steady, wave, steadyStart, steadyLength, steadyScale);
        caption (steady, "4 cycles, held", {});
    }
    drawWave (g, area, wave, 0.0, window * sampleRate, scale);
    caption (area, steadyLength > 0 ? "attack" : "0", timeText (window));
}

//==============================================================================
void ResonatorDisplay::update (const ModelViewData& d, const juce::String& noteName, juce::Colour accent)
{
    partials = d.partials;
    spectrum = d.spectrum;
    noteHz = d.noteHz;
    note = noteName;
    colour = accent;
    repaint();
}

juce::Rectangle<float> ResonatorDisplay::plot() const
{
    return getLocalBounds().reduced (10, 0).withTrimmedTop (24).withTrimmedBottom (18).toFloat();
}

float ResonatorDisplay::xFor (float ratio) const
{
    const auto a = plot();
    return a.getX() + a.getWidth() * ratio / ModelViewData::kMaxRatio;
}

void ResonatorDisplay::paint (juce::Graphics& g)
{
    const auto area = plot();
    auto yFor = [&] (float db) { return area.getBottom() - (area.getHeight() - 5.0f) * juce::jlimit (0.0f, 1.0f, 1.0f - db / ModelViewData::kFloorDb); };

    // the partial under the mouse, else the first strong one, is described in the title bar
    int active = -1;
    if (hover.x >= 0.0f && area.expanded (0.0f, 20.0f).contains (hover))
    {
        float best = 14.0f;
        for (int i = 0; i < (int) partials.size(); ++i)
        {
            const float dist = std::abs (xFor (partials[(size_t) i].ratio) - hover.x);
            if (dist < best) { best = dist; active = i; }
        }
    }
    juce::String info = note + ", point at a bar for details";
    if (active >= 0)
    {
        const auto& p = partials[(size_t) active];
        const float hz = p.ratio * noteHz, nearest = std::max (1.0f, std::round (p.ratio));
        const int cents = juce::roundToInt (1200.0f * std::log2 (p.ratio / nearest));
        info = juce::String (hz, hz < 1000.0f ? 1 : 0) + " Hz   x" + juce::String (p.ratio, 2)
             + " (harmonic " + juce::String ((int) nearest) + (cents == 0 ? juce::String() : juce::String (cents > 0 ? " +" : " ") + juce::String (cents) + " cents") + ")   "
             + (p.ring >= Partial::kEndless ? juce::String ("sustains itself") : "rings " + timeText (p.ring));
    }
    drawPanel (g, getLocalBounds(), "PARTIALS", info);
    if (area.getHeight() < 10.0f) return;

    g.setColour (kWell);
    g.fillRoundedRectangle (area, 4.0f);

    // the harmonic grid: partials that leave it are inharmonic
    g.setFont (juce::FontOptions (11.0f));
    for (int h = 1; h <= (int) ModelViewData::kMaxRatio; ++h)
    {
        const float x = xFor ((float) h);
        const bool major = h == 1 || h % 4 == 0;
        g.setColour (kDim.withAlpha (major ? 0.38f : 0.18f));
        g.fillRect (x - 0.5f, area.getY() + 2.0f, 1.0f, area.getHeight() - 4.0f);
        if (major)
        {
            g.setColour (kDim);
            g.drawText (juce::String (h), juce::Rectangle<float> (x - 15.0f, area.getBottom() + 1.0f, 30.0f, 14.0f), juce::Justification::centred);
        }
    }

    // the sound of the note (exciter and all): filled behind the partials, outlined in front
    juce::Path soundLine;
    if (! spectrum.empty())
    {
        juce::Path p;
        const float dx = area.getWidth() / (float) spectrum.size();
        p.startNewSubPath (area.getX(), area.getBottom());
        for (size_t i = 0; i < spectrum.size(); ++i)
            p.lineTo (area.getX() + ((float) i + 0.5f) * dx, yFor (spectrum[i]));
        p.lineTo (area.getRight(), area.getBottom());
        p.closeSubPath();
        g.setColour (kText.withAlpha (0.10f));
        g.fillPath (p);
        soundLine = std::move (p);
    }

    // partials: height = how strongly it resonates, brightness = how long it rings
    for (int i = 0; i < (int) partials.size(); ++i)
    {
        const auto& p = partials[(size_t) i];
        const float x = xFor (p.ratio), y = yFor (p.level);
        const float glow = juce::jlimit (0.0f, 1.0f, std::log10 (p.ring / 0.01f) / 3.0f);   // 10 ms .. 10 s
        const auto c = i == active ? kText : colour.withMultipliedSaturation (0.5f + 0.5f * glow).withAlpha (0.25f + 0.75f * glow);
        g.setColour (c);
        g.fillRoundedRectangle (x - 2.0f, y, 4.0f, area.getBottom() - y, 1.5f);
        g.fillEllipse (x - 3.0f, y - 3.0f, 6.0f, 6.0f);
    }

    juce::Graphics::ScopedSaveState state (g);
    g.reduceClipRegion (area.toNearestInt());
    g.setColour (kText.withAlpha (0.55f));
    g.strokePath (soundLine, juce::PathStrokeType (1.0f));
}

//==============================================================================
OutputDisplay::OutputDisplay (FilamentProcessor& p) : processor (p)
{
    frame = reader.update (processor.scope, 220.0f);
    processor.scope.watch (true);
    startTimerHz (30);
}

OutputDisplay::~OutputDisplay()
{
    stopTimer();
    processor.scope.watch (false);
}

void OutputDisplay::timerCallback()
{
    if (! isShowing()) return;
    const bool wasSilent = frame.silent;
    frame = reader.update (processor.scope, (float) juce::MidiMessage::getMidiNoteInHertz (processor.lastNote.load()));

    // quiet notes are enlarged (up to 10 x), smoothly, so the shape stays readable
    float peak = 0.0f;
    for (float v : frame.wave) peak = std::max (peak, std::abs (v));
    const float target = 1.0f / juce::jlimit (0.1f, 1.0f, peak * 1.1f);
    zoom = target < zoom ? target : zoom + 0.08f * (target - zoom);
    if (! (frame.silent && wasSilent)) repaint();
}

void OutputDisplay::paint (juce::Graphics& g)
{
    const bool hot = frame.peakDb > -0.1f;
    drawPanel (g, getLocalBounds(), "OUTPUT", frame.peakDb <= OutputScope::kFloorDb + 0.5f ? juce::String ("silent")
                                                                                            : juce::String (frame.peakDb, 1) + " dB" + (hot ? " MAX" : ""));
    auto area = getLocalBounds().reduced (10, 0).withTrimmedTop (24).withTrimmedBottom (18).toFloat();
    auto top = area.removeFromTop (std::floor (area.getHeight() * 0.5f) - 2.0f);
    area.removeFromTop (4.0f);

    drawScope (g, top, frame, zoom, colour);

    // spectrum
    g.setColour (kWell);
    g.fillRoundedRectangle (area, 4.0f);
    g.setFont (juce::FontOptions (11.0f));
    const float octaves = std::log (OutputScope::kHighHz / OutputScope::kLowHz);
    for (auto [hz, text] : { std::pair<float, const char*> { 100.0f, "100" }, { 1000.0f, "1k" }, { 10000.0f, "10k" } })
    {
        const float x = area.getX() + area.getWidth() * std::log (hz / OutputScope::kLowHz) / octaves;
        g.setColour (kDim.withAlpha (0.3f));
        g.fillRect (x - 0.5f, area.getY() + 2.0f, 1.0f, area.getHeight() - 4.0f);
        g.setColour (kDim);
        g.drawText (text, juce::Rectangle<float> (x - 20.0f, area.getBottom() + 1.0f, 40.0f, 14.0f), juce::Justification::centred);
    }
    juce::Path line;
    for (int k = 0; k < OutputScope::kBands; ++k)
    {
        const juce::Point<float> p (area.getX() + area.getWidth() * (float) k / (float) (OutputScope::kBands - 1),
                                    area.getBottom() - (area.getHeight() - 3.0f) * juce::jlimit (0.0f, 1.0f, 1.0f - frame.bands[(size_t) k] / OutputScope::kFloorDb));
        if (k == 0) line.startNewSubPath (p); else line.lineTo (p);
    }
    juce::Path fill (line);
    fill.lineTo (area.getBottomRight());
    fill.lineTo (area.getBottomLeft());
    fill.closeSubPath();
    g.setColour (colour.withAlpha (0.25f));
    g.fillPath (fill);
    g.setColour (colour);
    g.strokePath (line, juce::PathStrokeType (1.2f));
}

//==============================================================================
LiveInputDisplay::LiveInputDisplay (FilamentProcessor& p) : processor (p) {}

LiveInputDisplay::~LiveInputDisplay()
{
    stopTimer();
    if (watching) processor.liveScope.watch (false);
}

void LiveInputDisplay::visibilityChanged()
{
    if (isVisible() == watching) return;
    watching = isVisible();
    processor.liveScope.watch (watching);
    if (watching) { frame = reader.update (processor.liveScope, 220.0f); startTimerHz (30); }
    else stopTimer();
}

void LiveInputDisplay::timerCallback()
{
    if (! isShowing()) return;
    frame = reader.update (processor.liveScope, (float) juce::MidiMessage::getMidiNoteInHertz (processor.lastNote.load()));
    float peak = 0.0f;
    for (float v : frame.wave) peak = std::max (peak, std::abs (v));
    const float target = 1.0f / juce::jlimit (0.02f, 1.0f, peak * 1.1f);   // (the engine levels it too)
    zoom = target < zoom ? target : zoom + 0.08f * (target - zoom);
    repaint();
}

void LiveInputDisplay::paint (juce::Graphics& g)
{
    const bool silent = frame.peakDb <= -80.0f;
    drawPanel (g, getLocalBounds(), "LIVE INPUT", silent ? juce::String ("no signal") : juce::String (frame.peakDb, 1) + " dB");
    const auto area = getLocalBounds().reduced (10, 0).withTrimmedTop (24).withTrimmedBottom (18).toFloat();
    if (! silent) drawScope (g, area, frame, zoom, colour);
    else { g.setColour (kWell); g.fillRoundedRectangle (area, 4.0f); }
    g.setFont (juce::FontOptions (11.0f));
    g.setColour (kDim);
    g.drawText ("another track, before it enters the resonator", area.withTop (area.getBottom() + 1.0f).withHeight (14.0f), juce::Justification::centredLeft);
    if (silent)
    {
        g.setColour (kText);
        g.setFont (juce::FontOptions (12.5f));
        const bool standalone = processor.wrapperType == juce::AudioProcessor::wrapperType_Standalone;
        g.drawFittedText (standalone ? juce::String ("Live Input needs a host:\nuse the VST3 in Cubase")
                                     : juce::String ("Turn on Side-Chain in the frame\nof this window and choose a track"),
                          area.reduced (8.0f).toNearestInt(), juce::Justification::centred, 3);
    }
}

//==============================================================================
ModelDisplays::ModelDisplays (FilamentProcessor& p) : processor (p), liveInput (p), output (p)
{
    addAndMakeVisible (exciter);
    addChildComponent (liveInput);
    addAndMakeVisible (resonator);
    addAndMakeVisible (output);
    setInterceptsMouseClicks (false, true);
}

void ModelDisplays::resized()
{
    auto r = getLocalBounds();
    constexpr int gap = 10;
    exciter.setBounds (r.removeFromLeft (250));
    liveInput.setBounds (exciter.getBounds());
    r.removeFromLeft (gap);
    output.setBounds (r.removeFromRight (220));
    r.removeFromRight (gap);
    resonator.setBounds (r);
}

void ModelDisplays::refresh (juce::Colour accent)
{
    output.setAccent (accent);
    liveInput.setAccent (accent);
    auto p = processor.readParams();
    const bool live = p.exSample == (int) ExSample::Live;
    exciter.setVisible (! live);
    liveInput.setVisible (live);
    if (live) p.exSample = 0;   // the resonator is shown as if plucked (or bowed, blown)
    const int note = processor.lastNote.load();
    const float velocity = processor.lastVelocity.load();
    const auto sample = processor.getDisplaySample();

    // everything that changes the picture
    std::vector<float> now { (float) (int) p.exciter, (float) (int) p.resonator, p.tone, p.shape, p.pressure, p.noise, p.attack, p.bite,
                             (float) p.exSample, p.exSampleLevel, p.exSamplePitch, p.exSampleLength,
                             p.position, p.decay, p.damping, p.stiffness, p.release, p.velocitySens, p.velToBite,
                             p.growl, p.strange, p.buzz, (float) note, velocity, (float) accent.getARGB() };
    if (now == shown && sample == shownSample) return;
    shown = std::move (now);

    if (sample != shownSample)
    {
        shownSample = sample;
        std::vector<float> resampled;
        if (sample != nullptr && ! sample->data.empty())
        {
            const double step = sample->sampleRate / view.sampleRate();
            resampled.resize ((size_t) std::max (1.0, std::floor ((double) sample->data.size() / step)));
            for (size_t i = 0; i < resampled.size(); ++i)
            {
                const double pos = (double) i * step;
                const size_t k = std::min ((size_t) pos, sample->data.size() - 1), k1 = std::min (k + 1, sample->data.size() - 1);
                resampled[i] = sample->data[k] + (float) (pos - (double) k) * (sample->data[k1] - sample->data[k]);
            }
        }
        view.setUserSample (std::move (resampled));
    }

    const auto& data = view.analyse (p, note, velocity);

    const auto noteName = juce::MidiMessage::getMidiNoteName (note, true, true, 3);
    static constexpr const char* kNames[] = { "Pick burst", "Bow", "Reed", "Lips", "Air jet" };
    static constexpr float kFullScale[] = { 0.55f, 0.2f, 0.5f, 0.9f, 1.6f };   // typical peak at full velocity
    juce::String what (kNames[(int) p.exciter]);
    const bool sampled = p.exSample > 0 && p.exSampleLevel > 0.0f && (p.exSample != (int) ExSample::User || sample != nullptr);
    if (sampled)
    {
        const auto name = p.exSample == (int) ExSample::User ? processor.getUserSampleName() : FilamentProcessor::exSampleNames()[p.exSample];
        what = p.exciter == Exciter::Pluck && p.exSampleLevel >= 0.999f ? name : what + " + " + name;
    }
    exciter.update (data, what, kFullScale[(int) p.exciter], accent);
    resonator.update (data, noteName, accent);
}
