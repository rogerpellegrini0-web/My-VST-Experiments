// Filament - waveguide physical modeling synth
#pragma once

#include "Drift.h"
#include "Sympathetic.h"
#include "Voice.h"

#include <array>
#include <vector>

namespace filament
{

// Stereo body resonator: a bank of resonant band-passes (instrument body modes),
// slightly detuned between left and right for natural width.
class BodyResonator
{
public:
    void prepare (double sampleRate);
    // driftL / driftR: small offsets of the modes on each side, in octaves
    void setSize (float size01, float driftL = 0.0f, float driftR = 0.0f);
    void reset();
    void process (const float* in, float* outL, float* outR, int n, float mix);

private:
    static constexpr int kModes = 9;
    double fs = 48000.0;
    float  currentSize = -1.0f, currentL = 0.0f, currentR = 0.0f;
    std::array<BandPass, kModes> left, right;
    std::array<float, kModes> gains {};
};

// A bank of undriven strings shared by all voices (sitar taraf strings, the open strings
// of a harp or a piano with the pedal down). They are excited by everything played and
// ring on wherever their tuning matches a partial of the music.
class SympatheticStrings
{
public:
    static constexpr int kStrings = 12;
    static constexpr int kNumTunings = 5;

    void prepare (double sampleRate);
    void reset();
    void configure (int key, int tuning, float decaySeconds);
    // in: mono signal of all voices; writes the strings' stereo output (scaled by mix)
    void process (const float* in, float* outL, float* outR, int n, float mix);

private:
    SympatheticBank bank;
    bool silent = true;
};

// Polyphonic voice manager + output stage. Has no framework dependencies, so it can
// be driven by the plugin wrapper or by the offline test renderer.
class Engine
{
public:
    static constexpr int kMaxVoices = 64;   // Poly uses params.polyVoices of these

    // Seed of Drift; takes effect at the next prepare(). Give every plugin instance its own,
    // so copies playing the same part never move in step. With Drift at 0 it has no effect:
    // the engine is then fully repeatable.
    void setDriftSeed (uint32_t s) noexcept { driftSeed = s; }
    void prepare (double sampleRate, int maxBlockSize);
    void reset();
    void setParams (const Params& p) noexcept;

    void noteOn (int note, float velocity);
    void noteOff (int note);
    void allNotesOff();
    void setPitchBend (float normalised) noexcept { bend = clampf (normalised, -1.0f, 1.0f); }   // -1..1
    void setModWheel (float v) noexcept { modWheel = clampf (v, 0.0f, 1.0f); }
    void setSustain (bool down);
    void setChannelPressure (float v) noexcept { channelPressure = clampf (v, 0.0f, 1.0f); }   // 0..1
    void setPolyPressure (int note, float v) noexcept { if (note >= 0 && note < 128) polyPressure[(size_t) note] = clampf (v, 0.0f, 1.0f); }
    void setBreath (float v) noexcept { breath = clampf (v, 0.0f, 1.0f); }                      // CC2

    void render (float* left, float* right, int numSamples);

    // Another track as the exciter (ExSample::Live): mono input for the next render() call only.
    // Null = none. The data must stay valid during that call.
    void setLiveInput (const float* data) noexcept { liveSource = data; }

    int activeVoiceCount() const noexcept;

    // The loaded user sample for the sampled exciter (mono, at the engine's sample rate).
    // The data is owned by the caller and must stay valid until replaced; pass nullptr to clear.
    void setUserSample (const float* data, int length) noexcept { samples.setUser (data, length); }
    const ExciterSampleLibrary& sampleLibrary() const noexcept { return samples; }

private:
    double fs = 48000.0;
    Params params;
    std::array<Voice, kMaxVoices> voices;
    std::array<bool, 128> sustained {};
    bool     sustainDown = false;
    float    bend = 0.0f, modWheel = 0.0f;
    float    channelPressure = 0.0f, breath = 0.0f;
    std::array<float, 128> polyPressure {};

    // mono / legato: held notes, most recent last
    void monoNoteOn (int note, float velocity);
    void monoNoteOff (int note);
    void monoRemove (int note);
    std::array<int, 32> held {};
    int  numHeld = 0;
    bool monoReleasePending = false;   // keys up, sustain pedal still down
    float expressionFor (int note) const noexcept;
    int   polyLimit() const noexcept;
    float pressureFor (int note) const noexcept;   // aftertouch-like sources, curved
    float strangeFor (int note) const noexcept;
    uint64_t stamp = 0;

    // Live Input
    const float* levelLiveInput (int numSamples) noexcept;
    bool latching() const noexcept;                // "Always": released notes stay open ...
    void releaseLatched (int except = -1) noexcept;   // ... until the next note
    const float* liveSource = nullptr;
    std::vector<float> live;
    DCBlocker liveDc;
    float livePeak = 0.0f, liveTrim = 1.0f;
    std::array<bool, 128> keyDown {};
    bool wasLatching = false;

    ExciterSampleLibrary samples;
    std::vector<float> mono, symL, symR;
    SympatheticStrings sympathetic;
    BodyResonator body;
    DCBlocker dcL, dcR;
    float gain = 0.5f;
    uint32_t driftSeed = 12345u;
    DriftSource bodyDriftL, bodyDriftR;
};

} // namespace filament
