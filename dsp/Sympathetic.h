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

private:
    struct String
    {
        DelayLine delay;
        OnePoleLP loss;
        std::array<Allpass1, 2> disp;   // stretched partials
        std::array<Allpass2, 2> scram;  // scrambled (bell / plate) partials
        bool  useDisp = false, useScram = false;
        float length = 100.0f, gain = 0.99f, pan = 0.0f;
    };

    double fs = 48000.0;
    std::array<String, kMaxStrings> strings;
    std::array<float, kMaxStrings> tuned {};
    int   numStrings = 0;
    float lastDecay = -1.0f, lastDamping = -1.0f, lastClang = -1.0f;
    int   lastLayout = -1;
    bool  silent = true;
};

// Tunings for a multi-octave string bank (the Filament Sympathetic effect).
enum class SymTuning : int { Chromatic = 0, Drone, Major, Minor, Pentatonic, HarmonicSeries, Count };

// Fills `midi` (capacity SympatheticBank::kMaxStrings) and returns the number of strings.
//   key: 0 = C ... 11 = B;  lowMidi: MIDI note of the lowest C (e.g. 36 = C2);
//   octaves: 1..4;  detuneCents: per-string spread for shimmer (deterministic)
int buildSympatheticTuning (int key, SymTuning tuning, int lowMidi, int octaves, float detuneCents, float* midi);

} // namespace filament
