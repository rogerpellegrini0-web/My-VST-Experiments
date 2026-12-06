#pragma once

// VeloJump core: velocity-window note transposition, independent of any plugin framework.
//
// Four windows, each "trigger velocity +/- range". A note-on whose velocity falls inside an
// enabled window becomes a "harmonic note": it is transposed by the window's jump, its
// velocity is offset, it can go out on a different MIDI channel, and it can be framed by a
// controller (CC) message: the CC value is sent just before the harmonic note starts and
// the CC returns to 0 just after it ends. When windows overlap, the lowest-numbered window
// wins. Notes outside every window pass through unchanged. With "keep original" on, the
// played note sounds unchanged as well, and the harmonic note is layered on top.
//
// The core remembers what every held note was turned into, so its note-off (and polyphonic
// aftertouch) goes to the same output note and channel even if the settings change while
// it is held.

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace velojump
{
    constexpr int kNumWindows  = 4;
    constexpr int kNumChannels = 16;   // MIDI channels, 0-based in the core
    constexpr int kNumNotes    = 128;

    constexpr int kMinJump = -48;
    constexpr int kMaxJump = 48;
    constexpr int kMaxRange = 63;
    constexpr int kMaxVelocityOffset = 126;
    constexpr int kCcOff = -1;
    constexpr int kMaxCc = 119;        // 120..127 are channel mode messages (All Notes Off...)
    constexpr int kSameChannel = 0;    // Window::channel: 0 = the played note's channel, 1..16 = that channel

    struct Window
    {
        bool enabled = true;
        int  trigger = 64;   // velocity 1..127
        int  range   = 4;    // +/- velocity, 0..63
        int  jump    = 12;   // semitones
        int  velocityOffset = -20;   // added to the harmonic note's velocity (result kept within 1..127)
        int  cc      = kCcOff;       // controller number 0..119, or kCcOff
        int  ccValue = 127;          // value sent when the harmonic note starts (0 when it ends)
        int  channel = kSameChannel; // output channel 1..16, or kSameChannel
        bool keepOriginal = false;   // also play the original note, unchanged, under the harmonic note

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

    struct Event
    {
        enum class Type : uint8_t { noteOn, noteOff, controller };
        Type    type;
        uint8_t channel;   // 0..15
        uint8_t data1;     // note or controller number
        uint8_t data2;     // velocity or controller value

        bool operator== (const Event& o) const noexcept
        {
            return type == o.type && channel == o.channel && data1 == o.data1 && data2 == o.data2;
        }
    };
    using Events = std::vector<Event>;   // reserve capacity up front to stay allocation-free

    class Core
    {
    public:
        Core();

        void setWindow (int index, const Window& w) noexcept { windows[(size_t) index] = w; }
        const Window& getWindow (int index) const noexcept { return windows[(size_t) index]; }

        // Index of the window that the velocity falls into (lowest wins), or -1.
        int findWindow (int velocity) const noexcept;

        // channel 0..15, note 0..127, velocity 1..127. Appends the MIDI to send, in order,
        // and returns the window that fired, or -1 (passed through).
        int noteOn (int channel, int note, int velocity, Events& out);

        // Appends the MIDI to send and returns the window the note had fired, or -1.
        int noteOff (int channel, int note, int velocity, Events& out);

        struct Output { int channel; int note; bool alsoOriginal; };
        // Where a held input note currently sounds (for polyphonic aftertouch); the note
        // itself if it isn't held. alsoOriginal: the original note sounds too.
        Output outputFor (int channel, int note) const noexcept;

        // Number of held notes each window has turned into harmonic notes (drives the indicators).
        int heldInWindow (int window) const noexcept { return held[(size_t) window]; }

        // All Notes Off / All Sound Off on an input channel: ends every note held from it,
        // including harmonic notes sent to other channels, and returns their CCs to 0.
        void resetChannel (int channel, Events& out);

        // Forget everything without sending anything (the host restarted processing).
        void reset() noexcept;

    private:
        struct Held
        {
            int8_t out    = -1;   // output note, -1 = not held
            int8_t outCh  = 0;
            int8_t window = -1;
            int8_t cc     = kCcOff;
            bool   original = false;   // the unchanged original note sounds too
        };

        std::array<Window, kNumWindows> windows;
        std::array<std::array<Held, kNumNotes>, kNumChannels> inputs {};
        std::array<std::array<uint8_t, kNumNotes>, kNumChannels> noteCount {};   // held inputs per output channel/note
        std::array<std::array<uint8_t, kNumNotes>, kNumChannels> ccCount {};     // held harmonic notes per output channel/CC
        std::array<int, kNumWindows> held {};
    };
}
