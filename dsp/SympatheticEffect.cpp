// Filament Sympathetic - a sympathetic-string resonator effect.
#include "SympatheticEffect.h"

namespace filament
{

namespace
{
    float dbToGain (float db) noexcept { return std::pow (10.0f, db / 20.0f); }
    constexpr float kCoupling = 0.012f;   // input -> strings (same as Filament's bridge)
    constexpr float kWetScale = 0.7f;     // strings -> output for a 12-string bank
    constexpr float kMidiWetScale = 3.0f; // strings -> output in the MIDI-played mode (one string per note: louder)

    // MIDI-played mode: the strings stacked on every held note (semitones, input gain)
    struct Stack { int count; float offset[SympatheticEffect::kMaxStack]; float gain[SympatheticEffect::kMaxStack]; };
    constexpr Stack kStacks[(int) SymNoteStack::Count] = {
        { 1, { 0 },            { 1.0f } },                 // unison
        { 2, { 0, 12 },        { 1.0f, 0.7f } },           // + octave
        { 3, { 0, 12, 19 },    { 1.0f, 0.7f, 0.5f } },     // + octave + fifth above it
        { 3, { -12, 0, 12 },   { 0.7f, 1.0f, 0.7f } },     // octave below and above
    };

    // a fixed, pseudo-random -1..1 per string: the Shimmer spread
    float shimmerOf (int i) noexcept { return (float) ((i * 7919 + 13) % 17) / 8.0f - 1.0f; }
}

void SympatheticEffect::prepare (double sampleRate, int maxBlockSize)
{
    fs = sampleRate;
    bank.prepare (fs, 23.0f);             // lowest possible string: C1 minus detune headroom
    body.prepare (fs);
    dcL.setup (fs, 12.0f);
    dcR.setup (fs, 12.0f);
    for (auto* v : { &mono, &wetL, &wetR, &bodyL, &bodyR })
        v->assign ((size_t) std::max (1, maxBlockSize), 0.0f);
    reset();
}

void SympatheticEffect::reset()
{
    bank.reset();
    body.reset();
    dcL.reset(); dcR.reset();
    slots = {};
    active = 0; clock = 0.0; sustain = false; bend = 0.0f;
    lastSource = SymSource::KeyScale;
    lastDecay = lastRelease = lastDetune = -1.0f; lastBend = 0.0f; lastLayout = -1;
    exciteGain = dbToGain (params.exciteDb);
    mixGain    = clampf (params.mix, 0.0f, 1.0f);
    outGain    = dbToGain (params.outputDb);
    firstBlock = true;
}

void SympatheticEffect::process (float* left, float* right, int n)
{
    if ((int) mono.size() < n)   // only if the host lied about the block size
        for (auto* v : { &mono, &wetL, &wetR, &bodyL, &bodyR }) v->resize ((size_t) n);

    // tune the strings (cheap when nothing changed)
    float outScale;
    if (params.source == SymSource::Midi)
    {
        if (lastSource != SymSource::Midi) enterMidiMode();
        const int layout = params.panByPitch ? 1 : 0;
        const bool changed = bank.setCharacter (params.damping, params.clang)
                          || std::fabs (params.decay - lastDecay) > 1e-4f || std::fabs (params.release - lastRelease) > 1e-4f
                          || std::fabs (params.detune - lastDetune) > 1e-4f || std::fabs (bend - lastBend) > 1e-5f || layout != lastLayout;
        lastDecay = params.decay; lastRelease = params.release; lastDetune = params.detune; lastBend = bend; lastLayout = layout;
        if (changed)
            for (int i = 0; i < active; ++i) retuneSlot (i);
        outScale = kMidiWetScale;
    }
    else
    {
        if (lastSource == SymSource::Midi) { slots = {}; active = 0; }
        lastSource = SymSource::KeyScale;
        const int count = buildSympatheticTuning (params.key, params.tuning, params.lowMidi, params.octaves, params.detune, midi);
        bank.configure (midi, count, params.decay, params.damping, params.clang, params.panByPitch);
        // more strings resonate more: keep the wet level roughly independent of the count
        outScale = kWetScale * std::sqrt (12.0f / (float) std::max (1, count));
    }

    // smoothed gains (linear ramps across the block)
    // (no ramp on the first block: parameters may have been set after prepare)
    const float exc1 = dbToGain (params.exciteDb), mix1 = clampf (params.mix, 0.0f, 1.0f), out1 = dbToGain (params.outputDb);
    const float exc0 = firstBlock ? exc1 : exciteGain;
    const float mix0 = firstBlock ? mix1 : mixGain;
    const float out0 = firstBlock ? out1 : outGain;
    firstBlock = false;
    exciteGain = exc1; mixGain = mix1; outGain = out1;
    const float inv = 1.0f / (float) n;

    for (int i = 0; i < n; ++i)
        mono[(size_t) i] = 0.5f * (left[i] + right[i]) * lerpf (exc0, exc1, (float) i * inv);

    bank.process (mono.data(), wetL.data(), wetR.data(), n, kCoupling, outScale, params.width);

    // the strings' sound goes through the body (mid); their stereo spread is kept (side)
    for (int i = 0; i < n; ++i)
        mono[(size_t) i] = 0.5f * (wetL[(size_t) i] + wetR[(size_t) i]);
    body.setSize (params.bodySize);
    body.process (mono.data(), bodyL.data(), bodyR.data(), n, clampf (params.bodyMix, 0.0f, 1.0f));

    for (int i = 0; i < n; ++i)
    {
        const float side = 0.5f * (wetL[(size_t) i] - wetR[(size_t) i]);
        const float wl = std::tanh (dcL.process (bodyL[(size_t) i] + side));
        const float wr = std::tanh (dcR.process (bodyR[(size_t) i] - side));
        const float t = (float) i * inv;
        const float m = lerpf (mix0, mix1, t), g = lerpf (out0, out1, t);
        const float dl = left[i], dr = right[i];
        left[i]  = (dl * (1.0f - m) + wl * m) * g;
        right[i] = (dr * (1.0f - m) + wr * m) * g;
    }

    clock += (double) n;
    if (lastSource == SymSource::Midi) trimActive();
}

// ---------------------------------------------------------------- MIDI-played mode

void SympatheticEffect::enterMidiMode()
{
    // the scale's strings ring out like released notes; nothing is held yet
    active = bank.count();
    for (int i = 0; i < SympatheticBank::kMaxStrings; ++i)
    {
        auto& sl = slots[(size_t) i];
        sl = {};
        sl.offset = bank.stringMidi (i);    // note -1: offset is the absolute pitch
        if (i < active) sl.stamp = clock;
    }
    lastSource = SymSource::Midi;
    lastDecay = -1.0f;                      // retune everything on this block
    bank.setActiveCount (active);
}

void SympatheticEffect::retuneSlot (int i)
{
    const auto& sl = slots[(size_t) i];
    const float pitch = (sl.note >= 0 ? (float) sl.note : 0.0f) + sl.offset + bend + shimmerOf (i) * params.detune / 100.0f;
    const float f = 440.0f * std::exp2 ((pitch - 69.0f) / 12.0f);
    const float t60 = sl.held ? std::max (0.2f, params.decay) * std::sqrt (130.0f / std::max (20.0f, f))
                              : std::max (0.03f, params.release);
    const float pan = params.panByPitch ? clampf ((pitch - 60.0f) / 30.0f, -0.9f, 0.9f)    // C4 in the middle
                                        : (i % 2 == 0 ? -0.6f : 0.6f);
    bank.tuneString (i, pitch, t60, sl.held ? sl.input : 0.0f, pan);   // released: damped, no longer excited
}

void SympatheticEffect::releaseSlot (int i)
{
    auto& sl = slots[(size_t) i];
    if (! sl.held) return;
    sl.held = sl.keyDown = false;
    sl.stamp = clock;
    retuneSlot (i);
}

void SympatheticEffect::trimActive()
{
    // stop processing strings at the top of the bank once they have died away
    const double quiet = 2.0 * (double) std::max (0.03f, params.release) * fs;
    int n = active;
    while (n > 0 && ! slots[(size_t) n - 1].held && clock - slots[(size_t) n - 1].stamp > quiet) --n;
    if (n != active) { active = n; bank.setActiveCount (active); }
}

void SympatheticEffect::noteOn (int note, float velocity)
{
    if (params.source != SymSource::Midi) return;
    if (velocity <= 0.0f) { noteOff (note); return; }
    if (lastSource != SymSource::Midi) enterMidiMode();
    if (bank.setCharacter (params.damping, params.clang)) lastDecay = -1.0f;   // the rest retune on the next block

    const auto& st = kStacks[std::min ((int) SymNoteStack::Count - 1, std::max (0, (int) params.stack))];
    const float vel = 0.3f + 0.7f * clampf (velocity, 0.0f, 1.0f);
    const double quiet = 2.0 * (double) std::max (0.03f, params.release) * fs;

    for (int k = 0; k < st.count; ++k)
    {
        const float off = st.offset[k];
        if ((float) note + off < 12.0f || (float) note + off > 120.0f) continue;

        // the same note again: re-strike its string rather than doubling it
        int pick = -1;
        for (int i = 0; i < active && pick < 0; ++i)
            if (slots[(size_t) i].note == note && slots[(size_t) i].offset == off) pick = i;
        // else the lowest silent string, else the longest-released one, else the oldest held one
        for (int i = 0; i < SympatheticBank::kMaxStrings && pick < 0; ++i)
            if (i >= active || (! slots[(size_t) i].held && clock - slots[(size_t) i].stamp > quiet)) pick = i;
        for (int pass = 0; pass < 2 && pick < 0; ++pass)
        {
            double oldest = 1e300;
            for (int i = 0; i < active; ++i)
                if (slots[(size_t) i].held == (pass == 1) && slots[(size_t) i].stamp < oldest) { oldest = slots[(size_t) i].stamp; pick = i; }
        }
        if (pick < 0) continue;

        auto& sl = slots[(size_t) pick];
        sl.note = note; sl.offset = off; sl.input = vel * st.gain[k];
        sl.held = sl.keyDown = true; sl.stamp = clock;
        retuneSlot (pick);
        if (pick >= active) { active = pick + 1; bank.setActiveCount (active); }
    }
}

void SympatheticEffect::noteOff (int note)
{
    for (int i = 0; i < active; ++i)
    {
        auto& sl = slots[(size_t) i];
        if (sl.note != note || ! sl.keyDown) continue;
        sl.keyDown = false;
        if (! sustain) releaseSlot (i);
    }
}

void SympatheticEffect::setSustain (bool down)
{
    sustain = down;
    if (! down)
        for (int i = 0; i < active; ++i)
            if (slots[(size_t) i].held && ! slots[(size_t) i].keyDown) releaseSlot (i);
}

void SympatheticEffect::setPitchBend (float semitones) { bend = semitones; }

void SympatheticEffect::allNotesOff()
{
    sustain = false;
    for (int i = 0; i < active; ++i) releaseSlot (i);
}

int SympatheticEffect::heldStringCount() const noexcept
{
    int n = 0;
    for (int i = 0; i < active; ++i) n += slots[(size_t) i].held ? 1 : 0;
    return n;
}

} // namespace filament
