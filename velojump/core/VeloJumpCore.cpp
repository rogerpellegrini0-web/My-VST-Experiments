#include "VeloJumpCore.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace velojump
{
    int Window::low() const noexcept  { return std::max (1, trigger - range); }
    int Window::high() const noexcept { return std::min (127, trigger + range); }

    bool Window::contains (int velocity) const noexcept
    {
        return enabled && velocity >= low() && velocity <= high();
    }

    std::array<Window, kNumWindows> defaultWindows()
    {
        // Harder playing reaches higher harmonics. The windows don't overlap and leave
        // velocities below 92 untouched.
        // Harmonic notes are a little softer than the played note; no CC; same channel.
        auto w = [] (int trigger, int range, int jump)
        {
            Window x;
            x.trigger = trigger;
            x.range   = range;
            x.jump    = jump;
            return x;
        };
        return {{
            w ( 96, 4, 12),   //  92..100  octave
            w (106, 4, 19),   // 102..110  octave + 5th
            w (115, 3, 24),   // 112..118  two octaves
            w (123, 4, 28),   // 119..127  two octaves + major 3rd
        }};
    }

    std::string intervalName (int semitones)
    {
        static const char* const names[12] = { "", "m2", "M2", "m3", "M3", "4th", "Tritone",
                                                "5th", "m6", "M6", "m7", "M7" };
        if (semitones == 0)
            return "Unison";

        const int n = std::abs (semitones);
        const int octaves = n / 12, rest = n % 12;

        std::string s;
        if (octaves == 1)      s = "Oct";
        else if (octaves > 1)  s = std::to_string (octaves) + " Oct";
        if (rest != 0)
            s += (s.empty() ? "" : " + ") + std::string (names[rest]);
        if (octaves == 1 && rest == 0)
            s = "Octave";

        if (semitones < 0)
            return s + " down";

        // Harmonic of the played note this jump lands on (equal-tempered, within ~1/3 semitone).
        for (int h = 2; h <= 16; ++h)
        {
            const double exact = 12.0 * std::log2 ((double) h);
            if (std::abs (exact - semitones) < 0.32)
                return s + " (H" + std::to_string (h) + ")";
        }
        return s;
    }

    Core::Core() : windows (defaultWindows()) {}

    int Core::findWindow (int velocity) const noexcept
    {
        for (int i = 0; i < kNumWindows; ++i)
            if (windows[(size_t) i].contains (velocity))
                return i;
        return -1;
    }

    int Core::noteOn (int channel, int note, int velocity, Events& out)
    {
        auto& slot = inputs[(size_t) channel][(size_t) note];

        if (slot.out >= 0)   // same key pressed again without a note-off in between: end the old note first
            noteOff (channel, note, 0, out);

        int window  = findWindow (velocity);
        int outNote = note;
        int outCh   = channel;
        int outVel  = velocity;
        int cc      = kCcOff;
        bool keep   = false;

        if (window >= 0)
        {
            const auto& w = windows[(size_t) window];
            const int shifted = note + w.jump;

            if (shifted >= 0 && shifted < kNumNotes)
            {
                outNote = shifted;
                outVel  = std::clamp (velocity + w.velocityOffset, 1, 127);
                if (w.channel >= 1 && w.channel <= kNumChannels)
                    outCh = w.channel - 1;
                if (w.cc >= 0 && w.cc <= kMaxCc)
                    cc = w.cc;
                keep = w.keepOriginal;
            }
            else
            {
                window = -1;   // would leave the MIDI note range: play the note as it is
            }
        }

        if (keep)   // the original first, then the harmonic note on top
        {
            out.push_back ({ Event::Type::noteOn, (uint8_t) channel, (uint8_t) note, (uint8_t) velocity });
            ++noteCount[(size_t) channel][(size_t) note];
        }

        if (cc >= 0)   // the CC is in place before the harmonic note starts
        {
            out.push_back ({ Event::Type::controller, (uint8_t) outCh, (uint8_t) cc,
                             (uint8_t) std::clamp (windows[(size_t) window].ccValue, 0, 127) });
            ++ccCount[(size_t) outCh][(size_t) cc];
        }

        out.push_back ({ Event::Type::noteOn, (uint8_t) outCh, (uint8_t) outNote, (uint8_t) outVel });

        slot.out    = (int8_t) outNote;
        slot.outCh  = (int8_t) outCh;
        slot.window = (int8_t) window;
        slot.cc     = (int8_t) cc;
        slot.original = keep;
        ++noteCount[(size_t) outCh][(size_t) outNote];
        if (window >= 0)
            ++held[(size_t) window];

        return window;
    }

    int Core::noteOff (int channel, int note, int velocity, Events& out)
    {
        auto& slot = inputs[(size_t) channel][(size_t) note];
        const auto vel = (uint8_t) std::clamp (velocity, 0, 127);

        if (slot.out < 0)   // not held (e.g. pressed before the plugin was loaded): pass through
        {
            out.push_back ({ Event::Type::noteOff, (uint8_t) channel, (uint8_t) note, vel });
            return -1;
        }

        const int window = slot.window;
        const auto outCh = (size_t) slot.outCh;

        // Another held key may sound on the same output note: only the last one ends it.
        auto& count = noteCount[outCh][(size_t) slot.out];
        if (count > 0)
            --count;
        if (count == 0)
            out.push_back ({ Event::Type::noteOff, (uint8_t) outCh, (uint8_t) slot.out, vel });

        // The CC returns to 0 when the last harmonic note using it on that channel ends.
        if (slot.cc >= 0)
        {
            auto& c = ccCount[outCh][(size_t) slot.cc];
            if (c > 0)
                --c;
            if (c == 0)
                out.push_back ({ Event::Type::controller, (uint8_t) outCh, (uint8_t) slot.cc, 0 });
        }

        if (slot.original)
        {
            auto& c = noteCount[(size_t) channel][(size_t) note];
            if (c > 0)
                --c;
            if (c == 0)
                out.push_back ({ Event::Type::noteOff, (uint8_t) channel, (uint8_t) note, vel });
        }

        if (window >= 0 && held[(size_t) window] > 0)
            --held[(size_t) window];

        slot = {};
        return window;
    }

    Core::Output Core::outputFor (int channel, int note) const noexcept
    {
        const auto& slot = inputs[(size_t) channel][(size_t) note];
        return slot.out >= 0 ? Output { slot.outCh, slot.out, slot.original } : Output { channel, note, false };
    }

    void Core::resetChannel (int channel, Events& out)
    {
        for (int note = 0; note < kNumNotes; ++note)
            if (inputs[(size_t) channel][(size_t) note].out >= 0)
                noteOff (channel, note, 0, out);
    }

    void Core::reset() noexcept
    {
        for (auto& ch : inputs)
            ch.fill ({});
        for (auto& ch : noteCount)
            ch.fill (0);
        for (auto& ch : ccCount)
            ch.fill (0);
        held.fill (0);
    }
}
