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
        return {{
            { true,  96, 4, 12 },   //  92..100  octave
            { true, 106, 4, 19 },   // 102..110  octave + 5th
            { true, 115, 3, 24 },   // 112..118  two octaves
            { true, 123, 4, 28 },   // 119..127  two octaves + major 3rd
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

    Core::NoteOnResult Core::noteOn (int channel, int note, int velocity) noexcept
    {
        NoteOnResult r;
        auto& slot = inputs[(size_t) channel][(size_t) note];

        if (slot.out >= 0)   // same key pressed again without a note-off in between: retrigger
        {
            const auto off = noteOff (channel, note);
            if (off.send)
                r.releaseNote = off.outNote;
        }

        r.window  = findWindow (velocity);
        r.outNote = note;

        if (r.window >= 0)
        {
            const int shifted = note + windows[(size_t) r.window].jump;
            if (shifted >= 0 && shifted < kNumNotes)
                r.outNote = shifted;
            else
                r.window = -1;   // would leave the MIDI note range: play the note as it is
        }

        slot.out    = (int8_t) r.outNote;
        slot.window = (int8_t) r.window;
        ++outCount[(size_t) channel][(size_t) r.outNote];
        if (r.window >= 0)
            ++held[(size_t) r.window];

        return r;
    }

    Core::NoteOffResult Core::noteOff (int channel, int note) noexcept
    {
        NoteOffResult r;
        auto& slot = inputs[(size_t) channel][(size_t) note];

        if (slot.out < 0)   // not held (e.g. pressed before the plugin was loaded): pass through
        {
            r.outNote = note;
            return r;
        }

        r.outNote = slot.out;
        r.window  = slot.window;

        auto& count = outCount[(size_t) channel][(size_t) r.outNote];
        if (count > 0)
            --count;
        r.send = count == 0;

        if (r.window >= 0 && held[(size_t) r.window] > 0)
            --held[(size_t) r.window];

        slot = {};
        return r;
    }

    int Core::outputNoteFor (int channel, int note) const noexcept
    {
        const auto out = inputs[(size_t) channel][(size_t) note].out;
        return out >= 0 ? out : note;
    }

    void Core::resetChannel (int channel) noexcept
    {
        for (auto& slot : inputs[(size_t) channel])
        {
            if (slot.window >= 0 && held[(size_t) slot.window] > 0)
                --held[(size_t) slot.window];
            slot = {};
        }
        outCount[(size_t) channel].fill (0);
    }

    void Core::reset() noexcept
    {
        for (int ch = 0; ch < kNumChannels; ++ch)
            resetChannel (ch);
        held.fill (0);
    }
}
