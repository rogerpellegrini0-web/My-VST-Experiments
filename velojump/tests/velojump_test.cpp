// Unit tests for the VeloJump core (no JUCE needed).

#include "VeloJumpCore.h"

#include <cstdio>
#include <string>

using namespace velojump;

static int failures = 0;

#define CHECK(cond) \
    do { if (! (cond)) { std::printf ("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond); ++failures; } } while (0)

#define CHECK_EQ(a, b) \
    do { const auto va = (a); const auto vb = (b); \
         if (! (va == vb)) { std::printf ("FAIL %s:%d  %s == %s  (got %s, want %s)\n", __FILE__, __LINE__, \
                                          #a, #b, std::to_string (va).c_str(), std::to_string (vb).c_str()); ++failures; } } while (0)

static void testDefaults()
{
    const auto w = defaultWindows();
    CHECK_EQ (w[0].jump, 12);
    CHECK_EQ (w[1].jump, 19);
    CHECK_EQ (w[2].jump, 24);
    CHECK_EQ (w[3].jump, 28);
    for (const auto& x : w)
        CHECK (x.enabled);

    // Default windows must not overlap, and must stay inside 1..127.
    for (int i = 0; i + 1 < kNumWindows; ++i)
        CHECK (w[(size_t) i].high() < w[(size_t) i + 1].low());
    CHECK_EQ (w[3].high(), 127);
}

static void testWindowEdges()
{
    Core c;
    c.setWindow (0, { true, 64, 5, 12 });
    c.setWindow (1, { false, 0, 0, 0 });
    c.setWindow (2, { false, 0, 0, 0 });
    c.setWindow (3, { false, 0, 0, 0 });

    CHECK_EQ (c.findWindow (58), -1);
    CHECK_EQ (c.findWindow (59), 0);   // 64 - 5, inclusive
    CHECK_EQ (c.findWindow (64), 0);
    CHECK_EQ (c.findWindow (69), 0);   // 64 + 5, inclusive
    CHECK_EQ (c.findWindow (70), -1);

    // Zero range: exactly the trigger velocity.
    c.setWindow (0, { true, 100, 0, 12 });
    CHECK_EQ (c.findWindow (99), -1);
    CHECK_EQ (c.findWindow (100), 0);
    CHECK_EQ (c.findWindow (101), -1);

    // Clipped at the ends of the velocity scale.
    c.setWindow (0, { true, 125, 10, 12 });
    CHECK_EQ (c.getWindow (0).high(), 127);
    CHECK_EQ (c.findWindow (127), 0);
    c.setWindow (0, { true, 3, 10, 12 });
    CHECK_EQ (c.getWindow (0).low(), 1);
    CHECK_EQ (c.findWindow (1), 0);
}

static void testPriorityAndEnable()
{
    Core c;
    c.setWindow (0, { true, 80, 10, 12 });   // 70..90
    c.setWindow (1, { true, 90, 10, 19 });   // 80..100, overlaps 80..90
    c.setWindow (2, { false, 0, 0, 0 });
    c.setWindow (3, { false, 0, 0, 0 });

    CHECK_EQ (c.findWindow (85), 0);   // overlap: the lower-numbered window wins
    CHECK_EQ (c.findWindow (95), 1);

    c.setWindow (0, { false, 80, 10, 12 });
    CHECK_EQ (c.findWindow (85), 1);   // window 1 off: window 2 takes over
}

static void testTransposeAndRelease()
{
    Core c;   // defaults
    auto on = c.noteOn (0, 60, 96);
    CHECK_EQ (on.window, 0);
    CHECK_EQ (on.outNote, 72);
    CHECK_EQ (on.releaseNote, -1);
    CHECK_EQ (c.heldInWindow (0), 1);

    on = c.noteOn (0, 62, 108);
    CHECK_EQ (on.window, 1);
    CHECK_EQ (on.outNote, 81);

    on = c.noteOn (0, 64, 115);
    CHECK_EQ (on.window, 2);
    CHECK_EQ (on.outNote, 88);

    on = c.noteOn (0, 65, 127);
    CHECK_EQ (on.window, 3);
    CHECK_EQ (on.outNote, 93);

    on = c.noteOn (0, 67, 50);   // soft: passes through
    CHECK_EQ (on.window, -1);
    CHECK_EQ (on.outNote, 67);

    // Change the settings while notes are held: note-offs still match the note-ons.
    c.setWindow (0, { true, 96, 4, 7 });
    auto off = c.noteOff (0, 60);
    CHECK_EQ (off.outNote, 72);
    CHECK (off.send);
    CHECK_EQ (off.window, 0);
    CHECK_EQ (c.heldInWindow (0), 0);

    CHECK_EQ (c.noteOff (0, 62).outNote, 81);
    CHECK_EQ (c.noteOff (0, 64).outNote, 88);
    CHECK_EQ (c.noteOff (0, 65).outNote, 93);
    CHECK_EQ (c.noteOff (0, 67).outNote, 67);
    for (int i = 0; i < kNumWindows; ++i)
        CHECK_EQ (c.heldInWindow (i), 0);

    // Unknown note-off (key held before the plugin loaded) passes through.
    off = c.noteOff (3, 40);
    CHECK_EQ (off.outNote, 40);
    CHECK (off.send);
}

static void testChannelsAreSeparate()
{
    Core c;
    CHECK_EQ (c.noteOn (0, 60, 96).outNote, 72);
    CHECK_EQ (c.noteOn (1, 60, 30).outNote, 60);
    CHECK_EQ (c.outputNoteFor (0, 60), 72);
    CHECK_EQ (c.outputNoteFor (1, 60), 60);
    CHECK_EQ (c.noteOff (1, 60).outNote, 60);
    CHECK_EQ (c.noteOff (0, 60).outNote, 72);
}

static void testSharedOutputNote()
{
    // C4 hit hard becomes C5; C5 played softly is also C5. Releasing one must not cut the other.
    Core c;
    CHECK_EQ (c.noteOn (0, 60, 96).outNote, 72);
    CHECK_EQ (c.noteOn (0, 72, 40).outNote, 72);

    auto off = c.noteOff (0, 60);
    CHECK_EQ (off.outNote, 72);
    CHECK (! off.send);
    off = c.noteOff (0, 72);
    CHECK_EQ (off.outNote, 72);
    CHECK (off.send);
}

static void testRetrigger()
{
    // The same key twice without a note-off (overlapping notes in a part).
    Core c;
    auto on = c.noteOn (0, 60, 96);   // -> 72
    CHECK_EQ (on.outNote, 72);
    on = c.noteOn (0, 60, 40);        // -> 60, and 72 must be released first
    CHECK_EQ (on.releaseNote, 72);
    CHECK_EQ (on.outNote, 60);
    CHECK_EQ (c.heldInWindow (0), 0);

    const auto off = c.noteOff (0, 60);
    CHECK_EQ (off.outNote, 60);
    CHECK (off.send);
    // The second (orphaned) note-off passes through harmlessly.
    CHECK_EQ (c.noteOff (0, 60).outNote, 60);
}

static void testOutOfRange()
{
    Core c;
    auto on = c.noteOn (0, 120, 127);   // +28 would be 148
    CHECK_EQ (on.window, -1);
    CHECK_EQ (on.outNote, 120);
    CHECK_EQ (c.noteOff (0, 120).outNote, 120);

    c.setWindow (0, { true, 96, 4, -24 });
    on = c.noteOn (0, 10, 96);   // -24 would be -14
    CHECK_EQ (on.outNote, 10);
    on = c.noteOn (0, 30, 96);
    CHECK_EQ (on.outNote, 6);
    CHECK_EQ (on.window, 0);
}

static void testReset()
{
    Core c;
    c.noteOn (0, 60, 96);
    c.noteOn (0, 61, 96);
    c.noteOn (2, 62, 127);
    CHECK_EQ (c.heldInWindow (0), 2);
    CHECK_EQ (c.heldInWindow (3), 1);

    c.resetChannel (0);
    CHECK_EQ (c.heldInWindow (0), 0);
    CHECK_EQ (c.heldInWindow (3), 1);
    CHECK_EQ (c.outputNoteFor (0, 60), 60);

    c.reset();
    CHECK_EQ (c.heldInWindow (3), 0);
    CHECK_EQ (c.outputNoteFor (2, 62), 62);
}

static void testNames()
{
    CHECK (intervalName (0) == "Unison");
    CHECK (intervalName (7) == "5th");
    CHECK (intervalName (12) == "Octave (H2)");
    CHECK (intervalName (19) == "Oct + 5th (H3)");
    CHECK (intervalName (24) == "2 Oct (H4)");
    CHECK (intervalName (28) == "2 Oct + M3 (H5)");
    CHECK (intervalName (31) == "2 Oct + 5th (H6)");
    CHECK (intervalName (34) == "2 Oct + m7 (H7)");
    CHECK (intervalName (36) == "3 Oct (H8)");
    CHECK (intervalName (13) == "Oct + m2");
    CHECK (intervalName (-12) == "Octave down");
    CHECK (intervalName (-5) == "4th down");
}

int main()
{
    testDefaults();
    testWindowEdges();
    testPriorityAndEnable();
    testTransposeAndRelease();
    testChannelsAreSeparate();
    testSharedOutputNote();
    testRetrigger();
    testOutOfRange();
    testReset();
    testNames();

    if (failures == 0)
        std::printf ("velojump: all tests passed\n");
    return failures == 0 ? 0 : 1;
}
