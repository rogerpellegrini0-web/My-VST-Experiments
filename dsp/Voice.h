// Filament - waveguide physical modeling synth
#pragma once

#include "Drift.h"
#include "DspUtils.h"
#include "ExciterSamples.h"
#include "Modal.h"
#include "Params.h"

#include <array>
#include <cstdint>

namespace filament
{

// Per-voice modulation computed by the engine each block.
struct VoiceMod
{
    float bendSemis  = 0.0f;
    float wheel      = 0.0f;   // 0..1
    float expression = 1.0f;   // drive multiplier from aftertouch / breath / wheel (0..1)
    float strangeAdd = 0.0f;   // extra Strange from aftertouch (0..1)
    const float* live = nullptr;   // Live Input for this block, levelled; null = none
};

// One voice: an Exciter driving a Resonator through a scattering junction.
// Exciter and resonator are latched at note-on.
class Voice
{
public:
    void prepare (double sampleRate, uint32_t noiseSeed, uint32_t driftSeed);
    void setSampleLibrary (const ExciterSampleLibrary* lib) noexcept { library = lib; }

    void start (int note, float velocity, const Params& p);
    void retrigger (float velocity, const Params& p);   // same note pressed again
    void retriggerTo (int note, float velocity, const Params& p);  // mono: re-articulate at a new pitch
    void legatoTo (int note);                           // mono: slur to a new pitch, no re-attack
    void release();                                     // note-off
    void steal (int note, float velocity);              // fade out quickly, then start note
    void reset();

    // Adds this voice's output to `out`.
    void render (float* out, int numSamples, const Params& p, const VoiceMod& mod);

    bool     isActive()   const noexcept { return active; }
    bool     isReleased() const noexcept { return !gate; }
    bool     isStealing() const noexcept { return stealing; }
    int      getNote()    const noexcept { return stealing ? pendingNote : note; }
    float    getLevel()   const noexcept { return level; }
    uint64_t getAge()     const noexcept { return startStamp; }
    void     setStamp (uint64_t s) noexcept { startStamp = s; }

private:
    friend class ModelView;   // the displays read a private voice's excitation and loop
    void prepareView (int note, float velocity, const Params& p);
    float* tap = nullptr;     // when set, receives the signal entering the resonator
    int    pluckComb = 0;     // plucked tubes: the pluck position as a delay in samples

    static constexpr int kControlBlock = 32;
    static constexpr int kNumAllpass   = 4;

    void updateControl (const Params& p, const VoiceMod& mod, int chunk);
    void setupExciter (const Params& p, float f, float period);
    float setupResonator (const Params& p, float f, float w, float period);   // returns loop gain
    void buildPluckExcitation (float velocity, const Params& p);
    float velocityToAmp (float velocity, const Params& p) const noexcept;
    float envTick() noexcept;
    float excite (float incoming) noexcept;
    void startSample (const Params& p);
    float sampleTick() noexcept;
    float liveTick() noexcept;
    void  updateLive (const Params& p, int chunk) noexcept;
    void varyNote (const Params& p) noexcept;
    void updateDrift (const Params& p, int chunk) noexcept;
    void renderSamples (float* out, int n) noexcept;
    void setupModal (const Params& p, float f, float t60) noexcept;
    void renderModal (float* out, int n) noexcept;

    double    fs = 48000.0;
    Exciter   exciter   = Exciter::Pluck;
    Resonator resonator = Resonator::String;
    bool      twoSegment = true, modal = false;
    int    note = 60;
    float  pitch = 60.0f;     // sounding pitch (MIDI note number), glides towards `note`
    bool   gliding = false;
    float  velocity = 0.8f, amp = 0.8f;
    bool   active = false, gate = false, firstControl = true;
    uint64_t startStamp = 0;
    int64_t  samplesSinceStart = 0;

    // voice stealing
    bool  stealing = false;
    int   pendingNote = 60;
    float pendingVelocity = 0.0f;
    float stealGain = 1.0f, stealStep = 0.0f;

    // resonator state
    DelayLine dlA;     // far segment (to bridge / bell) or the whole bore
    DelayLine dlB;     // near segment (to nut / mouthpiece), two-segment resonators only
    DelayLine dlJet;   // air-jet delay (Jet exciter)
    OnePoleLP loopLP;
    std::array<Allpass1, kNumAllpass> disp;
    DCBlocker loopDc, outDc;
    float reflSign = -1.0f;   // end reflection sign for single-segment tubes
    bool  useLoopDc = false;

    // Drum, Bell, Gong
    ModalBank bank;
    ModalBank::Settings bankSettings;             // what the bank is set to now
    int   bankAge = 0;                            // blocks since it was last retuned
    float bloom = 0.0f, bloomEnv = 0.0f;          // Gong: how much spills into the small modes
    float snare = 0.0f, snareEnv = 0.0f, snareCoef = 0.999f;   // Drum: Buzz is a set of snares
    DCBlocker snareHp;

    // smoothly-interpolated control values (per sample)
    float dA = 100.0f, dAStep = 0.0f;
    float dB = 100.0f, dBStep = 0.0f;
    float dJ = 10.0f,  dJStep = 0.0f;
    float loopGain = 0.99f, loopGainStep = 0.0f;

    // exciter state
    std::vector<float> excitation, scratch;   // preallocated: no allocation on the audio thread
    int   exLen = 0, exPos = 0;
    float env = 0.0f, attackInc = 0.001f, releaseCoef = 0.999f;
    float maxDrive  = 0.0f;   // bow velocity / breath pressure target
    float drive = 0.0f, driveStep = 0.0f;       // smoothed drive incl. expression
    float expr = 1.0f;                          // smoothed expression
    float exprAmp = 1.0f;                       // level fade-in at very light pressure
    float growl = 0.0f, growlStep = 0.0f, growlPhase = 0.0f, growlWalk = 0.0f;
    float noiseGain = 0.0f;
    float shapeA = 0.0f;      // bow slope | reed slope | jet reflection
    float shapeB = 0.0f;      // bow stick threshold | reed offset
    Noise noise;

    // lip (mass-spring, 2-pole resonant lowpass), Lips exciter
    float lipB = 0.0f, lipA1 = 0.0f, lipA2 = 0.0f, lipRest = 0.05f;
    float lipY1 = 0.0f, lipY2 = 0.0f;
    float lipPitchOct = -0.3f;    // lip resonance relative to the sounding mode
    float boreScale = 1.0f;       // pitch compensation for exciters that pull the resonance

    float outGain = 1.0f;

    // sampled exciter
    const ExciterSampleLibrary* library = nullptr;
    ExSample  smpId = ExSample::Off;
    SampleRef smp;                                // refreshed every block (the user sample can change)
    bool  smpOn = false;
    float smpPos = 0.0f, smpRate = 1.0f, smpEnd = 0.0f, smpFadeStart = 0.0f, smpLevel = 0.0f;
    OnePoleLP smpLp;                              // velocity brightness

    // Live Input: another track drives the resonator while the key is down
    const float* liveIn = nullptr;                // next sample of the block; null = none
    float liveGain = 0.0f, liveTarget = 0.0f, liveCoef = 0.01f;
    float liveLevel = 0.0f;                       // how loud the input has just been (RMS)
    float liveEase = 1.0f;                        // eases off once the resonator is well under way

    // Bite: onset transient of sustained exciters
    float onset = 1.0f;                           // 1 at note start, decays over ~35 ms
    float biteEff = 0.0f;                         // Bite after velocity scaling
    bool  kickPending = true;                     // a fresh articulation still to kick
    int   kickPos = 0, kickLen = 0;               // a short pulse that starts the oscillation
    int64_t onsetStart = 0;                       // sample position of the last articulation
    float kickAmp = 0.0f;

    // Brass: breath-pressure-dependent brightness of the horn's radiated sound
    DCBlocker brassHp;                            // 1-pole high-pass feeding the brass shelf
    float brassShelf = 0.0f, brassGain = 0.0f;

    // Strange: per-voice state (see updateControl)
    static constexpr int kNumScramblers = 3;
    float strange = 0.0f;                         // smoothed effective amount
    float scramble = 0.0f, scramblePhase = 0.0f;  // stage 2: lossless partial scrambler
    std::array<Allpass2, kNumScramblers> scramblers;
    DCBlocker chaosHp;                            // note-tracking high-pass in the chaos stage
    float guardRms = 0.016f, guardGain = 1.0f;    // level guard
    float buzzLevel = 1e9f;                       // bridge contact threshold (huge = off)
    float buzzDepth = 0.0f, buzzMaxShift = 0.0f, buzzWave = 0.0f, buzzSmooth = 1.0f, buzzAvg = 0.0f, buzzAvgCoef = 0.01f, buzzComp = 1.0f;
    bool memAbsolute = false;
    float membrane = 0.0f, memThreshold = 1.0f, memMakeup = 1.0f, memGain = 4.0f, memRms = 0.0f, memCoef = 0.001f;   // buzzing membrane (blown)
    DCBlocker memHp;
    float satDrive = 1.0f, satBoost = 1.0f;       // in-loop saturation and gain
    float tension = 0.0f, energy = 0.0f, energyCoef = 0.004f;   // amplitude-dependent pitch
    float strangePush = 1.0f;                     // exciter overdrive

    // modulation
    float vibPhase = 0.0f;

    // Drift (see updateDrift): every value is 0 when Drift is 0
    enum { kDriftPitch, kDriftTone, kDriftForce, kDriftPosition, kDriftLevel, kDriftVibrato, kNumDrifts };
    std::array<DriftSource, kNumDrifts> driftSources;
    float driftAmt = 0.0f;                                         // smoothed knob
    float notePitch = 0.0f, noteTone = 0.0f, notePos = 0.0f;       // this note's own offsets (-1..1)
    float noteLevel = 0.0f;
    float notePitchS = 0.0f, noteToneS = 0.0f, notePosS = 0.0f, noteLevelS = 0.0f;   // smoothed
    float driftCents = 0.0f, driftDamping = 0.0f, driftForce = 0.0f, driftPos = 0.0f, driftVib = 0.0f;
    float driftGain = 1.0f, driftGainTarget = 1.0f;

    // envelope follower for voice-end detection / stealing
    float level = 0.0f;
};

} // namespace filament
