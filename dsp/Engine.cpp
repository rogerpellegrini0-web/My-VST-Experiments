// Filament - waveguide physical modeling synth
#include "Engine.h"

namespace filament
{

namespace
{
    constexpr float kLiveQuietest = 0.02f;   // Live Input quieter than -34 dBFS isn't brought up to full level

    struct Mode { float freq, q, gain; };

    // Loosely based on measured guitar/violin body responses (air mode, main wood
    // modes, upper "bridge hill"). Scaled by the Body Size control.
    constexpr Mode kBodyModes[] = {
        {  105.0f, 12.0f, 1.00f },
        {  215.0f, 14.0f, 0.80f },
        {  290.0f, 10.0f, 0.60f },
        {  450.0f, 12.0f, 0.70f },
        {  680.0f, 10.0f, 0.50f },
        { 1050.0f,  9.0f, 0.45f },
        { 1600.0f,  8.0f, 0.35f },
        { 2500.0f,  6.0f, 0.30f },
        { 3800.0f,  5.0f, 0.20f },
    };
}

//==============================================================================
void BodyResonator::prepare (double sampleRate)
{
    fs = sampleRate;
    currentSize = -1.0f;
    setSize (0.5f);
    reset();
}

void BodyResonator::setSize (float size01, float driftL, float driftR)
{
    if (std::fabs (size01 - currentSize) < 1e-4f && std::fabs (driftL - currentL) < 1e-5f && std::fabs (driftR - currentR) < 1e-5f) return;
    currentSize = size01; currentL = driftL; currentR = driftR;
    const float moveL = std::exp2 (driftL), moveR = std::exp2 (driftR);
    const float scale = std::exp2 (lerpf (1.0f, -1.0f, clampf (size01, 0.0f, 1.0f)));  // bigger = lower
    for (int i = 0; i < kModes; ++i)
    {
        const auto& m = kBodyModes[i];
        const float detune = (i % 2 == 0) ? 1.03f : 0.97f;
        left[(size_t) i] .setup (fs, m.freq * scale * moveL, m.q);
        right[(size_t) i].setup (fs, m.freq * scale * detune * moveR, m.q);
        gains[(size_t) i] = m.gain;
    }
}

void BodyResonator::reset()
{
    for (auto& b : left)  b.reset();
    for (auto& b : right) b.reset();
}

void BodyResonator::process (const float* in, float* outL, float* outR, int n, float mix)
{
    constexpr float bodyGain = 2.2f;
    const float dry = 1.0f - 0.75f * mix;
    for (int i = 0; i < n; ++i)
    {
        float l = 0.0f, r = 0.0f;
        for (int k = 0; k < kModes; ++k)
        {
            l += gains[(size_t) k] * left[(size_t) k].process (in[i]);
            r += gains[(size_t) k] * right[(size_t) k].process (in[i]);
        }
        outL[i] = dry * in[i] + mix * bodyGain * l;
        outR[i] = dry * in[i] + mix * bodyGain * r;
    }
}

//==============================================================================
namespace
{
    // Semitones above the key (from C3) for each of the 12 strings.
    constexpr int kSymTunings[SympatheticStrings::kNumTunings][SympatheticStrings::kStrings] = {
        { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11 },          // chromatic
        { 0, 7, 12, 19, 24, 31, 36, 0, 12, 24, 7, 19 },    // drone: tonic and fifth (doubles detuned)
        { 0, 2, 4, 5, 7, 9, 11, 12, 14, 16, 17, 19 },      // major
        { 0, 2, 3, 5, 7, 8, 10, 12, 14, 15, 17, 19 },      // natural minor
        { 0, 2, 4, 7, 9, 12, 14, 16, 19, 21, 24, 26 },     // major pentatonic
    };
}

void SympatheticStrings::prepare (double sampleRate)
{
    bank.prepare (sampleRate, 47.0f);   // lowest string: C3, slightly detuned
    silent = true;
}

void SympatheticStrings::reset()
{
    bank.reset();
    silent = true;
}

void SympatheticStrings::configure (int key, int tuning, float decaySeconds)
{
    key = std::min (11, std::max (0, key));
    tuning = std::min (kNumTunings - 1, std::max (0, tuning));
    float midi[kStrings];
    for (int i = 0; i < kStrings; ++i)
    {
        const bool doubled = i >= 7 && tuning == 1;                   // drone doubles: slightly detuned
        midi[i] = 48.0f + (float) (key + kSymTunings[tuning][i]) + (doubled ? 0.04f * (i % 2 == 0 ? 1.0f : -1.0f) : 0.0f);
    }
    bank.configure (midi, kStrings, decaySeconds, 0.5f, 0.0f, true);   // low strings left, high strings right
}

void SympatheticStrings::process (const float* in, float* outL, float* outR, int n, float mix)
{
    if (mix <= 0.0f)
    {
        if (! silent) reset();
        return;
    }
    silent = false;
    // coupling: how strongly the bridge drives the strings
    bank.process (in, outL, outR, n, 0.012f, 0.7f * mix);
}

//==============================================================================
void Engine::prepare (double sampleRate, int maxBlockSize)
{
    fs = sampleRate;
    samples.build (fs);
    uint32_t noiseSeed = 12345u, voiceDrift = driftSeed;
    bodyDriftL.seed (driftSeed + 0x51ED270Bu);
    bodyDriftR.seed (driftSeed + 0x2545F491u);
    for (auto& v : voices)
    {
        v.prepare (fs, noiseSeed += 0x9E3779B9u, voiceDrift += 0x9E3779B9u);
        v.setSampleLibrary (&samples);
    }
    mono.assign ((size_t) std::max (1, maxBlockSize), 0.0f);
    symL.assign (mono.size(), 0.0f);
    symR.assign (mono.size(), 0.0f);
    live.assign (mono.size(), 0.0f);
    liveDc.setup (fs, 12.0f);
    liveDc.reset();
    livePeak = kLiveQuietest;
    sympathetic.prepare (fs);
    body.prepare (fs);
    dcL.setup (fs, 12.0f);
    dcR.setup (fs, 12.0f);
    reset();
}

void Engine::reset()
{
    for (auto& v : voices) v.reset();
    sustained.fill (false);
    sustainDown = false;
    keyDown.fill (false);
    numHeld = 0;
    monoReleasePending = false;
    polyPressure.fill (0.0f);
    sympathetic.reset();
    body.reset();
    dcL.reset(); dcR.reset();
    gain = std::pow (10.0f, params.levelDb / 20.0f);
}

int Engine::polyLimit() const noexcept
{
    return std::min (kMaxVoices, std::max (1, params.polyVoices));
}

void Engine::setParams (const Params& p) noexcept
{
    // fewer poly voices than before: notes above the new limit ring out naturally
    if (p.polyVoices < params.polyVoices)
        for (int i = std::max (1, p.polyVoices); i < kMaxVoices; ++i)
            if (voices[(size_t) i].isActive() && ! voices[(size_t) i].isReleased())
                voices[(size_t) i].release();

    if (p.voiceMode != params.voiceMode)
    {
        // switching between poly and mono: let everything ring out and start clean
        for (auto& v : voices)
            if (v.isActive()) v.release();
        numHeld = 0;
        monoReleasePending = false;
        sustained.fill (false);
    }
    params = p;
    if (wasLatching && ! latching()) releaseLatched();
    wasLatching = latching();
}

bool Engine::latching() const noexcept
{
    return params.liveAlways && params.exSample == (int) ExSample::Live && params.exSampleLevel > 0.0f;
}

// let go of notes that only "Always" keeps open
void Engine::releaseLatched (int except) noexcept
{
    for (auto& v : voices)
        if (v.isActive() && ! v.isStealing() && ! v.isReleased())
        {
            const int n = v.getNote();
            if (n != except && ! keyDown[(size_t) n] && ! sustained[(size_t) n] && ! sustainDown) v.release();
        }
}

// Brings the track to a standard level whatever its fader does. It follows the loudest the
// track has been lately and forgets over many seconds, so accents, envelopes and filter sweeps
// come through as played; in silence it waits.
const float* Engine::levelLiveInput (int n) noexcept
{
    if (liveSource == nullptr || params.exSample != (int) ExSample::Live) return nullptr;
    const float forget = std::exp (-1.0f / (10.0f * (float) fs));
    const float trim = std::pow (10.0f, clampf (params.liveGainDb, -24.0f, 24.0f) / 20.0f);
    for (int i = 0; i < n; ++i)
    {
        const float in = std::isfinite (liveSource[i]) ? clampf (liveSource[i], -8.0f, 8.0f) : 0.0f;
        const float x = liveDc.process (in), size = std::fabs (x);
        if (size > livePeak) livePeak = size;
        else if (size > 0.01f * livePeak) livePeak = std::max (kLiveQuietest, livePeak * forget);
        liveTrim += (trim - liveTrim) * 0.002f;
        live[(size_t) i] = x / livePeak * liveTrim;
    }
    return live.data();
}

float Engine::expressionFor (int note) const noexcept
{
    // Aftertouch-like sources: channel pressure, poly pressure of this key, breath CC.
    float src = std::max (channelPressure, breath);
    if (note >= 0 && note < 128) src = std::max (src, polyPressure[(size_t) note]);

    const float exponent = std::exp2 (-1.5f * clampf (params.exprCurve, -1.0f, 1.0f));
    auto curve = [exponent] (float x) { return std::pow (clampf (x, 0.0f, 1.0f), exponent); };

    // Each amount blends from "fixed full drive" (0) to "drive follows the controller" (1).
    const float a = clampf (params.atToBreath, 0.0f, 1.0f);
    const float w = clampf (params.wheelToBreath, 0.0f, 1.0f);
    // Full pressure may drive up to 20 % past the knob setting (louder, brighter).
    return (1.0f - a + a * 1.2f * curve (src)) * (1.0f - w + w * 1.2f * curve (modWheel));
}

float Engine::pressureFor (int note) const noexcept
{
    float src = std::max (channelPressure, breath);
    if (note >= 0 && note < 128) src = std::max (src, polyPressure[(size_t) note]);
    const float exponent = std::exp2 (-1.5f * clampf (params.exprCurve, -1.0f, 1.0f));
    return std::pow (clampf (src, 0.0f, 1.0f), exponent);
}

float Engine::strangeFor (int note) const noexcept
{
    return clampf (params.atToStrange, 0.0f, 1.0f) * pressureFor (note);
}

void Engine::monoRemove (int note)
{
    int j = 0;
    for (int i = 0; i < numHeld; ++i)
        if (held[(size_t) i] != note) held[(size_t) j++] = held[(size_t) i];
    numHeld = j;
}

void Engine::monoNoteOn (int note, float velocity)
{
    Voice& v = voices[0];
    const bool overlapping = numHeld > 0;
    monoRemove (note);
    if (numHeld == (int) held.size()) monoRemove (held[0]);
    held[(size_t) numHeld++] = note;
    monoReleasePending = false;

    if (! v.isActive() || v.isStealing())
        v.start (note, velocity, params);
    else if (params.voiceMode == VoiceMode::Legato && overlapping && ! v.isReleased())
        v.legatoTo (note);
    else
        v.retriggerTo (note, velocity, params);
    v.setStamp (++stamp);
}

void Engine::monoNoteOff (int note)
{
    const bool wasSounding = numHeld > 0 && held[(size_t) numHeld - 1] == note;
    monoRemove (note);
    if (! wasSounding) return;

    Voice& v = voices[0];
    if (numHeld > 0)
        v.legatoTo (held[(size_t) numHeld - 1]);   // fall back to the key still held
    else if (sustainDown)
        monoReleasePending = true;
    else if (! latching())
        v.release();
}

void Engine::noteOn (int note, float velocity)
{
    if (note < 0 || note > 127) return;
    if (velocity <= 0.0f) { noteOff (note); return; }
    sustained[(size_t) note] = false;
    polyPressure[(size_t) note] = 0.0f;
    if (latching())
    {
        bool any = false;
        for (bool k : keyDown) any = any || k;
        if (! any && params.voiceMode == VoiceMode::Poly) releaseLatched (note);   // a new chord replaces the old one
    }
    keyDown[(size_t) note] = true;

    if (params.voiceMode != VoiceMode::Poly) { monoNoteOn (note, velocity); return; }

    // Same note still sounding: re-excite that voice (keeps the string/bore state).
    for (auto& v : voices)
        if (v.isActive() && ! v.isStealing() && v.getNote() == note)
        {
            v.retrigger (velocity, params);
            v.setStamp (++stamp);
            return;
        }

    const int limit = polyLimit();
    for (int i = 0; i < limit; ++i)
        if (! voices[(size_t) i].isActive())
        {
            voices[(size_t) i].start (note, velocity, params);
            voices[(size_t) i].setStamp (++stamp);
            return;
        }

    // Steal: prefer the quietest released voice, otherwise the oldest one.
    Voice* victim = nullptr;
    for (int i = 0; i < limit; ++i)
    {
        auto& v = voices[(size_t) i];
        if (! v.isStealing() && v.isReleased() && (victim == nullptr || v.getLevel() < victim->getLevel()))
            victim = &v;
    }
    if (victim == nullptr)
        for (int i = 0; i < limit; ++i)
        {
            auto& v = voices[(size_t) i];
            if (! v.isStealing() && (victim == nullptr || v.getAge() < victim->getAge()))
                victim = &v;
        }
    if (victim == nullptr) victim = &voices[0];

    victim->steal (note, velocity);
    victim->setStamp (++stamp);
}

void Engine::noteOff (int note)
{
    if (note < 0 || note > 127) return;
    keyDown[(size_t) note] = false;
    if (params.voiceMode != VoiceMode::Poly) { monoNoteOff (note); return; }
    if (sustainDown) { sustained[(size_t) note] = true; return; }
    if (latching()) return;
    for (auto& v : voices)
        if (v.isActive() && ! v.isStealing() && v.getNote() == note && ! v.isReleased())
            v.release();
}

void Engine::setSustain (bool down)
{
    sustainDown = down;
    if (! down && monoReleasePending)
    {
        monoReleasePending = false;
        if (numHeld == 0 && ! latching()) voices[0].release();
    }
    if (! down)
        for (int n = 0; n < 128; ++n)
            if (sustained[(size_t) n]) { sustained[(size_t) n] = false; noteOff (n); }
}

void Engine::allNotesOff()
{
    sustainDown = false;
    numHeld = 0;
    monoReleasePending = false;
    sustained.fill (false);
    keyDown.fill (false);
    for (auto& v : voices)
        if (v.isActive()) v.release();
}

int Engine::activeVoiceCount() const noexcept
{
    int n = 0;
    for (auto& v : voices) n += v.isActive() ? 1 : 0;
    return n;
}

void Engine::render (float* left, float* right, int numSamples)
{
    if ((int) mono.size() < numSamples)   // only if the host lied about the block size
    {
        mono.resize ((size_t) numSamples); symL.resize ((size_t) numSamples); symR.resize ((size_t) numSamples);
        live.resize ((size_t) numSamples);
    }
    std::fill (mono.begin(), mono.begin() + numSamples, 0.0f);

    VoiceMod mod;
    mod.bendSemis = bend * params.bendRange;
    mod.wheel     = modWheel;
    mod.live      = levelLiveInput (numSamples);
    liveSource    = nullptr;
    for (auto& v : voices)
        if (v.isActive())
        {
            mod.expression = expressionFor (v.getNote());
            mod.strangeAdd = strangeFor (v.getNote());
            v.render (mono.data(), numSamples, params, mod);
        }

    // Sympathetic strings: driven by everything played; their sound goes through the body
    // (mid) and is spread across the stereo field (side).
    const float symMix = clampf (params.symMix, 0.0f, 1.0f);
    sympathetic.configure (params.symKey, params.symTuning, params.symDecay);
    sympathetic.process (mono.data(), symL.data(), symR.data(), numSamples, symMix);
    if (symMix > 0.0f)
        for (int i = 0; i < numSamples; ++i)
            mono[(size_t) i] += 0.5f * (symL[(size_t) i] + symR[(size_t) i]);

    // Drift: the body's resonances wander a little, separately on each side, which moves the
    // phase between left and right
    const float drift = clampf (params.drift, 0.0f, 1.0f), bodyMix = clampf (params.bodyMix, 0.0f, 1.0f);
    for (int pos = 0; pos < numSamples;)
    {
        const int n = drift > 0.0f ? std::min (64, numSamples - pos) : numSamples - pos;
        if (drift > 0.0f)
        {
            const float dt = (float) n / (float) fs * driftRateScale (params.driftRate);
            body.setSize (params.bodySize, 0.05f * drift * bodyDriftL.advance (dt), 0.05f * drift * bodyDriftR.advance (dt));
        }
        else body.setSize (params.bodySize);
        body.process (mono.data() + pos, left + pos, right + pos, n, bodyMix);
        pos += n;
    }

    if (symMix > 0.0f)
        for (int i = 0; i < numSamples; ++i)
        {
            const float side = 0.5f * (symL[(size_t) i] - symR[(size_t) i]);
            left[i] += side;
            right[i] -= side;
        }

    const float targetGain = std::pow (10.0f, params.levelDb / 20.0f);
    const float gStep = (targetGain - gain) / (float) numSamples;
    for (int i = 0; i < numSamples; ++i)
    {
        gain += gStep;
        // soft clip keeps runaway resonances from ever exceeding full scale
        left[i]  = std::tanh (dcL.process (left[i])  * gain);
        right[i] = std::tanh (dcR.process (right[i]) * gain);
    }
}

} // namespace filament
