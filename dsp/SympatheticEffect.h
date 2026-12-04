// Filament Sympathetic - a sympathetic-string resonator effect.
// Framework-independent: driven by the plugin wrapper or the offline tests.
#pragma once

#include "Engine.h"      // BodyResonator
#include "Sympathetic.h"

#include <vector>

namespace filament
{

struct SymFxParams
{
    int       key      = 0;                      // 0 = C ... 11 = B
    SymTuning tuning   = SymTuning::Drone;
    int       lowMidi  = 48;                     // lowest C of the bank (24 = C1 ... 72 = C5)
    int       octaves  = 2;                      // 1..4
    float     decay    = 6.0f;                   // seconds
    float     damping  = 0.5f;                   // 0..1
    float     clang    = 0.0f;                   // 0..1 inharmonicity
    float     detune   = 0.0f;                   // cents of shimmer spread
    float     exciteDb = 0.0f;                   // input drive into the strings
    float     width    = 1.0f;                   // 0..1 stereo spread of the strings
    bool      panByPitch = true;                 // low strings left, high strings right (else alternating)
    float     bodyMix  = 0.3f;                   // 0..1
    float     bodySize = 0.5f;                   // 0..1
    float     mix      = 0.35f;                  // 0 dry ... 1 wet
    float     outputDb = 0.0f;
};

class SympatheticEffect
{
public:
    void prepare (double sampleRate, int maxBlockSize);
    void reset();
    void setParams (const SymFxParams& p) noexcept { params = p; }
    // processes in place; for a mono bus pass the same buffer as left and right
    void process (float* left, float* right, int numSamples);

    int stringCount() const noexcept { return bank.count(); }

private:
    double fs = 48000.0;
    SymFxParams params;
    SympatheticBank bank;
    BodyResonator body;
    DCBlocker dcL, dcR;
    std::vector<float> mono, wetL, wetR, bodyL, bodyR;
    float midi[SympatheticBank::kMaxStrings] {};
    float exciteGain = 1.0f, mixGain = 0.35f, outGain = 1.0f;
    bool  firstBlock = true;
};

} // namespace filament
