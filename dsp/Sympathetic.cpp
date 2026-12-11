// Filament - waveguide physical modeling synth
#include "Sympathetic.h"

namespace filament
{

namespace
{
    float ramp (float x, float a, float b) noexcept
    {
        const float t = clampf ((x - a) / (b - a), 0.0f, 1.0f);
        return t * t * (3.0f - 2.0f * t);
    }
}

void SympatheticBank::prepare (double sampleRate, float lowestMidi)
{
    fs = sampleRate;
    const float fLow = 440.0f * std::exp2 ((lowestMidi - 1.0f - 69.0f) / 12.0f);   // a semitone of headroom
    const int maxLen = (int) (fs / fLow) + 16;
    for (auto& s : strings) s.delay.setMaxDelay (maxLen);
    numStrings = 0;
    lastDecay = lastDamping = lastClang = -1.0f;
    reset();
}

void SympatheticBank::reset()
{
    for (auto& s : strings)
    {
        s.delay.clear(); s.loss.reset();
        for (auto& a : s.disp) a.reset();
        for (auto& a : s.scram) a.reset();
    }
    silent = true;
}

void SympatheticBank::configure (const float* midi, int count, float decay, float damping, float clang, bool panByPitch)
{
    count = std::min (kMaxStrings, std::max (0, count));
    bool changed = count != numStrings || (panByPitch ? 1 : 0) != lastLayout || std::fabs (decay - lastDecay) > 1e-4f
                || std::fabs (damping - lastDamping) > 1e-4f || std::fabs (clang - lastClang) > 1e-4f;
    for (int i = 0; i < count && ! changed; ++i)
        changed = std::fabs (midi[i] - tuned[(size_t) i]) > 1e-4f;
    if (! changed) return;

    numStrings = count;
    lastDecay = decay; lastLayout = panByPitch ? 1 : 0;
    setCharacter (damping, clang);
    float lowest = 1e9f, highest = -1e9f;
    for (int i = 0; i < count; ++i) { lowest = std::min (lowest, midi[i]); highest = std::max (highest, midi[i]); }

    for (int i = 0; i < count; ++i)
    {
        const float f = clampf (440.0f * std::exp2 ((midi[i] - 69.0f) / 12.0f), 20.0f, (float) fs * 0.2f);
        const float t60 = std::max (0.2f, decay) * std::sqrt (130.0f / f);   // higher strings ring shorter
        float pan;
        if (panByPitch)   // lowest left ... highest right
            pan = highest > lowest ? -0.9f + 1.8f * (midi[i] - lowest) / (highest - lowest) : 0.0f;
        else              // alternating sides, widening up the bank
            pan = (i % 2 == 0 ? -1.0f : 1.0f) * (0.25f + 0.6f * (float) (i / 2) / (float) std::max (1, count / 2));
        tuneString (i, midi[i], t60, 1.0f, pan);
    }
}

bool SympatheticBank::setCharacter (float damping, float clang)
{
    if (std::fabs (damping - lastDamping) <= 1e-4f && std::fabs (clang - lastClang) <= 1e-4f)
        return false;
    lastDamping = damping; lastClang = clang;
    pole = poleForRate (knob3 (damping, 0.05f, 0.25f, 0.7f), fs);
    // clang stage 1: stretched partials (dispersion); stage 2: scrambled partials
    stretch  = ramp (clang, 0.0f, 0.6f);
    scramble = 0.9f * ramp (clang, 0.3f, 1.0f);
    return true;
}

void SympatheticBank::tuneString (int i, float midi, float t60, float inputGain, float pan)
{
    if (i < 0 || i >= kMaxStrings) return;
    auto& s = strings[(size_t) i];
    tuned[(size_t) i] = midi;
    const float f = clampf (440.0f * std::exp2 ((midi - 69.0f) / 12.0f), 20.0f, (float) fs * 0.2f);
    const float w = kTwoPi * f / (float) fs;
    const float period = (float) fs / f;

    s.loss.p = pole;
    float pd = OnePoleLP::phaseDelay (pole, w);

    s.useDisp = stretch > 0.0f;
    if (s.useDisp)
    {
        const float fc = f * std::exp2 (lerpf (5.0f, 1.0f, stretch));
        float a = -(1.0f - std::min (0.9f, kTwoPi * fc / (float) fs)) * std::min (1.0f, stretch * 4.0f);
        auto dispDelay = [&] (float c) { return 2.0f * Allpass1::phaseDelay (c, w); };
        while (pd + dispDelay (a) > 0.45f * period && a < -0.001f) a = -(1.0f - (1.0f + a) * 1.3f);
        for (auto& ap : s.disp) ap.a = a;
        pd += dispDelay (a);
    }

    s.useScram = scramble > 0.0f;
    if (s.useScram)
    {
        static constexpr float kRatios[2] = { 2.76f, 5.40f };   // bell / plate mode ratios
        for (int k = 0; k < 2; ++k)
        {
            const float theta = w * kRatios[k];
            s.scram[(size_t) k].set (theta < 0.9f * kPi ? scramble : 0.0f, std::min (theta, 0.9f * kPi));
            pd += Allpass2::phaseDelay (s.scram[(size_t) k].a1, s.scram[(size_t) k].a2, w);
        }
    }

    s.length = std::max (2.0f, period - pd);
    s.gain   = std::min (0.9999f, std::pow (10.0f, -3.0f / (std::max (0.01f, t60) * f))
                                  / (OnePoleLP::magnitude (pole, w) * DelayLine::interpolationMagnitude (s.length, w)));
    s.inGain = inputGain;
    s.pan    = pan;
}

void SympatheticBank::process (const float* in, float* outL, float* outR, int n, float coupling, float outScale, float width)
{
    silent = false;
    std::array<float, kMaxStrings> gl {}, gr {};
    for (int k = 0; k < numStrings; ++k)
    {
        const float pan = strings[(size_t) k].pan * clampf (width, 0.0f, 1.0f);
        gl[(size_t) k] = std::sqrt (0.5f * (1.0f - pan)) * outScale;
        gr[(size_t) k] = std::sqrt (0.5f * (1.0f + pan)) * outScale;
    }
    for (int i = 0; i < n; ++i)
    {
        const float x = in[i] * coupling;
        float l = 0.0f, r = 0.0f;
        for (int k = 0; k < numStrings; ++k)
        {
            auto& s = strings[(size_t) k];
            float y = s.loss.process (s.delay.read (s.length));
            if (s.useDisp)  for (auto& ap : s.disp)  y = ap.process (y);
            if (s.useScram) for (auto& ap : s.scram) y = ap.process (y);
            y *= s.gain;
            s.delay.push (y + x * s.inGain);
            l += y * gl[(size_t) k];
            r += y * gr[(size_t) k];
        }
        outL[i] = l;
        outR[i] = r;
    }
}

int buildSympatheticTuning (int key, SymTuning tuning, int lowMidi, int octaves, float detuneCents, float* midi)
{
    key = std::min (11, std::max (0, key));
    octaves = std::min (4, std::max (1, octaves));
    const float base = (float) (lowMidi + key);
    int n = 0;
    auto add = [&] (float m) { if (n < SympatheticBank::kMaxStrings && m <= 120.0f) midi[n++] = m; };

    if (tuning == SymTuning::HarmonicSeries)
    {
        // the overtones of the key note: 8 per octave of range
        for (int h = 1; h <= 8 * octaves; ++h)
            add (base + 12.0f * std::log2 ((float) h));
    }
    else
    {
        // scale degrees (semitones) per octave; fixed arrays: no allocation on the audio thread
        static constexpr float kDegrees[5][12] = {
            { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11 },   // chromatic
            { 0, 7, 0.04f, 6.96f },                      // drone: tonic, fifth, and slightly detuned doubles
            { 0, 2, 4, 5, 7, 9, 11 },                    // major
            { 0, 2, 3, 5, 7, 8, 10 },                    // natural minor
            { 0, 2, 4, 7, 9 },                           // major pentatonic
        };
        static constexpr int kCount[5] = { 12, 4, 7, 7, 5 };
        const int t = std::min (4, std::max (0, (int) tuning));
        for (int o = 0; o < octaves; ++o)
            for (int k = 0; k < kCount[t]; ++k)
            {
                const float semis = kDegrees[t][k];
                add (base + 12.0f * (float) o + semis);
            }
    }

    // shimmer: a fixed, pseudo-random spread of each string's tuning
    for (int i = 0; i < n; ++i)
    {
        const float r = (float) ((i * 7919 + 13) % 17) / 8.0f - 1.0f;   // -1..1
        midi[i] += r * detuneCents / 100.0f;
    }
    return n;
}

} // namespace filament
