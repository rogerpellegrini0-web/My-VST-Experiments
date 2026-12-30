// Filament - waveguide physical modeling synth
// What the plugin's displays show: the signal the exciter feeds into the resonator, and the
// resonator's partials (tuning, strength, ringing time) with the spectrum of the note.
//
// Nothing here is drawn "by hand": a private voice is started with the current settings, its
// real excitation and output are recorded, and the partials are computed from the loop
// filters and delays that voice is using. Drift and vibrato are left out to keep the picture still.
#pragma once

#include "Voice.h"

#include <vector>

namespace filament
{

struct Partial
{
    float ratio  = 1.0f;     // frequency / the note's frequency
    float level  = 0.0f;     // dB, relative to the strongest partial shown (how strongly it resonates)
    float ring   = 0.0f;     // seconds to decay by 60 dB; kEndless if it sustains itself
    static constexpr float kEndless = 1000.0f;
};

struct ModelViewData
{
    static constexpr float kMaxRatio = 24.5f;       // the frequency axis: 0 .. this x the note
    static constexpr int   kSpectrumPoints = 294;   // 12 per harmonic
    static constexpr float kFloorDb = -60.0f;

    double sampleRate = 48000.0;
    float  noteHz = 220.0f;

    std::vector<float> excitation;   // the signal entering the resonator, from the note's start
    float windowSeconds = 0.01f;     // a round length of time that shows all of it
    bool  sustained = false;         // bow / breath: also has a steady state ...
    int   steadyStart = 0, steadyLength = 0;   // ... this stretch of `excitation` (a few periods)

    std::vector<Partial> partials;
    std::vector<float>   spectrum;   // dB, kSpectrumPoints; peak 0
};

class ModelView
{
public:
    explicit ModelView (double sampleRate = 48000.0);   // allocates
    void setUserSample (std::vector<float> samples);    // at this view's sample rate
    double sampleRate() const noexcept { return fs; }

    // Takes a few milliseconds: call from the message thread.
    const ModelViewData& analyse (Params p, int note, float velocity);

private:
    void findPartials();
    void findSpectrum (int start);

    double fs;
    Voice voice;
    ExciterSampleLibrary library;
    std::vector<float> user, output;
    std::vector<std::complex<float>> fft;
    ModelViewData data;
    int combDelay = 0;   // plucked tubes: the pluck position is a comb on the burst
};

} // namespace filament
