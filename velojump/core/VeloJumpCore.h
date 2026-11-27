#pragma once

// VeloJump core: velocity-window note transposition, independent of any plugin framework.
//
// Four windows, each "trigger velocity +/- range". A note-on whose velocity falls inside an
// enabled window is transposed by that window's jump (in semitones). When windows overlap,
// the lowest-numbered window wins. Notes outside every window pass through unchanged.
//
// The core remembers what every held note was turned into, so its note-off (and polyphonic
// aftertouch) goes to the same output note even if the settings change while it is held.

#include <array>
#include <cstdint>
#include <string>

namespace velojump
{
    constexpr int kNumWindows  = 4;
    constexpr int kNumChannels = 16;   // MIDI channels, 0-based here
    constexpr int kNumNotes    = 128;

    constexpr int kMinJump = -48;
    constexpr int kMaxJump = 48;
    constexpr int kMaxRange = 63;

    struct Window
    {
        bool enabled = true;
        int  trigger = 64;   // velocity 1..127
        int  range   = 4;    // +/- velocity, 0..63
        int  jump    = 12;   // semitones

        int  low()  const noexcept;   // lowest velocity inside the window (>= 1)
        int  high() const noexcept;   // highest velocity inside the window (<= 127)
        bool contains (int velocity) const noexcept;
    };

    // Default jumps: octave, octave + 5th, two octaves, two octaves + major 3rd
    // (the 2nd, 3rd, 4th and 5th harmonics).
    std::array<Window, kNumWindows> defaultWindows();

    // "Oct + 5th", "2 Oct + M3", "Unison", "5th down"... plus " (H3)" when the jump lands on
    // a harmonic of the played note (within a few cents).
    std::string intervalName (int semitones);

    class Core
    {
    public:
        Core();

        void setWindow (int index, const Window& w) noexcept { windows[(size_t) index] = w; }
        const Window& getWindow (int index) const noexcept { return windows[(size_t) index]; }

        // Index of the window that the velocity falls into (lowest wins), or -1.
        int findWindow (int velocity) const noexcept;

        struct NoteOnResult
        {
            int releaseNote = -1;   // send a note-off for this output note first (input note was retriggered), or -1
            int outNote     = 0;    // output note number for the note-on
            int window      = -1;   // window that fired, or -1 (passed through)
        };
        // channel 0..15, note 0..127, velocity 1..127
        NoteOnResult noteOn (int channel, int note, int velocity) noexcept;

        struct NoteOffResult
        {
            int  outNote = 0;       // output note number for the note-off
            bool send    = true;    // false while another held input note still sounds on that output note
            int  window  = -1;
        };
        NoteOffResult noteOff (int channel, int note) noexcept;

        // Where a held input note currently sounds (for polyphonic aftertouch); the note
        // itself if it isn't held.
        int outputNoteFor (int channel, int note) const noexcept;

        // Number of held notes each window has transposed (drives the indicators).
        int heldInWindow (int window) const noexcept { return held[(size_t) window]; }

        // Forget all held notes on one channel (All Notes Off / All Sound Off) or everywhere.
        void resetChannel (int channel) noexcept;
        void reset() noexcept;

    private:
        struct Held
        {
            int8_t out    = -1;   // output note, -1 = not held
            int8_t window = -1;
        };

        std::array<Window, kNumWindows> windows;
        std::array<std::array<Held, kNumNotes>, kNumChannels> inputs {};
        std::array<std::array<uint8_t, kNumNotes>, kNumChannels> outCount {};   // held inputs per output note
        std::array<int, kNumWindows> held {};
    };
}
