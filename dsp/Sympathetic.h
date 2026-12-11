// Filament - waveguide physical modeling synth
// A bank of undriven strings excited by an input signal: sympathetic resonance.
// Used by Filament's sympathetic strings and by the Filament Sympathetic effect.
#pragma once

#include "DspUtils.h"

#include <array>

namespace filament
{

class SympatheticBank
{
public:
    static constexpr int kMaxStrings = 64;

    // lowestMidi: the lowest note any string will ever be tuned to (sizes the delay lines)
    void prepare (double sampleRate, float lowestMidi);
    void reset();

    // Tunes the strings. Recomputes only when something changed (cheap to call per block).
    //   midi    : pitch of each string (fractional MIDI note numbers)
    //   decay   : T60 in seconds of a ~130 Hz string (higher strings ring shorter)
    //   damping : 0..1, high-frequency loss (0.5 = the classic setting)
    //   clang   : 0..1, inharmonicity: stretched, then scrambled (bell / gong / metal) partials
    //   panByPitch : stereo layout - false: alternating sides, widening up the bank;
    //                true: lowest string left ... highest string right (like facing a harp)
    void configure (const float* midi, int count, float decay, float damping, float clang, bool panByPitch = false);

    // in: mono excitation. Writes (does not add) the strings' stereo output, scaled by outScale.
    // width 0..1 narrows the stereo spread of the strings.
    void process (const float* in, float* outL, float* outR, int n, float coupling, float outScale, float width = 1.0f);

    int  count() const noexcept { return numStrings; }
    float stringMidi (int i) const noexcept { return tuned[(size_t) std::min (kMaxStrings - 1, std::max (0, i))]; }

    // ---- per-string control (the MIDI-played mode of the effect) --------------------------
    // Shared character of all strings; returns true if it changed (the strings then need retuning).
    bool setCharacter (float damping, float clang);
    // Tunes string i to `midi` with an absolute T60 of t60 seconds, its own input gain and pan.
    void tuneString (int i, float midi, float t60, float inputGain, float pan);
    // Strings [0, n) are processed. Forces the next configure() to retune everything.
    void setActiveCount (int n) noexcept { numStrings = std::min (kMaxStrings, std::max (0, n)); lastDecay = -1.0f; }

private:
    struct String
    {
        DelayLine delay;
        OnePoleLP loss;
        std::array<Allpass1, 2> disp;   // stretched partials
        std::array<Allpass2, 2> scram;  // scrambled (bell / plate) partials
        bool  useDisp = false, useScram = false;
        float length = 100.0f, gain = 0.99f, pan = 0.0f, inGain = 1.0f;
    };

    double fs = 48000.0;
    std::array<String, kMaxStrings> strings;
    std::array<float, kMaxStrings> tuned {};
    int   numStrings = 0;
    float lastDecay = -1.0f, lastDamping = -1.0f, lastClang = -1.0f;
    int   lastLayout = -1;
    float pole = 0.5f, stretch = 0.0f, scramble = 0.0f;   // from setCharacter()
    bool  silent = true;
};

// Tunings for a multi-octave string bank (the Filament Sympathetic effect).
enum class SymTuning : int { Chromatic = 0, Drone, Major, Minor, Pentatonic, HarmonicSeries, Count };

// Fills `midi` (capacity SympatheticBank::kMaxStrings) and returns the number of strings.
//   key: 0 = C ... 11 = B;  lowMidi: MIDI note of the lowest C (e.g. 36 = C2);
//   octaves: 1..4;  detuneCents: per-string spread for shimmer (deterministic)
int buildSympatheticTuning (int key, SymTuning tuning, int lowMidi, int octaves, float detuneCents, float* midi);

} // namespace filament
