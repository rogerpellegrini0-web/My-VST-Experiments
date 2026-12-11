// Filament Sympathetic - a sympathetic-string resonator effect.
// Framework-independent: driven by the plugin wrapper or the offline tests.
#pragma once

#include "Engine.h"      // BodyResonator
#include "Sympathetic.h"

#include <array>
#include <vector>

namespace filament
{

// Where the strings' tuning comes from
enum class SymSource : int { KeyScale = 0, Midi };
// Extra strings added for every held note in the MIDI-played mode
enum class SymNoteStack : int { Unison = 0, Octave, OctaveFifth, OctaveBelowAbove, Count };

struct SymFxParams
{
    SymSource source   = SymSource::KeyScale;
    SymNoteStack stack = SymNoteStack::Octave;   // MIDI mode: strings per held note
    float     release  = 0.4f;                   // MIDI mode: seconds the strings ring on after note-off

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

    // MIDI-played mode: the held notes tune the strings (call between process() calls,
    // splitting the block at each event's position)
    void noteOn (int note, float velocity);
    void noteOff (int note);
    void setSustain (bool down);
    void setPitchBend (float semitones);
    void allNotesOff();

    int stringCount() const noexcept { return bank.count(); }
    int heldStringCount() const noexcept;

    static constexpr int kMaxStack = 3;

private:
    struct Slot                         // one string of the bank, in the MIDI-played mode
    {
        int    note = -1;               // MIDI note it belongs to (-1: free)
        float  offset = 0.0f;           // semitones above / below that note
        float  input = 1.0f;            // velocity / stack-position input gain
        bool   held = false;            // key (or sustain pedal) still down
        bool   keyDown = false;
        double stamp = -1e12;           // note-on time while held, release time after
    };

    void retuneSlot (int i);
    void releaseSlot (int i);
    void enterMidiMode();
    void trimActive();

    std::array<Slot, SympatheticBank::kMaxStrings> slots {};
    int    active = 0;                  // strings [0, active) are processed
    double clock = 0.0;                 // samples processed
    bool   sustain = false;
    float  bend = 0.0f;
    SymSource lastSource = SymSource::KeyScale;
    float  lastDecay = -1.0f, lastRelease = -1.0f, lastDetune = -1.0f, lastBend = 0.0f;
    int    lastLayout = -1;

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
