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
    {
        CHECK (x.enabled);
        CHECK (x.velocityOffset < 0);
        CHECK_EQ (x.cc, kCcOff);
        CHECK_EQ (x.channel, kSameChannel);
        CHECK (! x.keepOriginal);
    }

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

// Helpers: run one call and return what the core sent.
static Event on  (int ch, int n, int v) { return { Event::Type::noteOn,  (uint8_t) ch, (uint8_t) n, (uint8_t) v }; }
static Event off (int ch, int n, int v = 0) { return { Event::Type::noteOff, (uint8_t) ch, (uint8_t) n, (uint8_t) v }; }
static Event cc  (int ch, int c, int v) { return { Event::Type::controller, (uint8_t) ch, (uint8_t) c, (uint8_t) v }; }

static Events press (Core& c, int ch, int n, int v, int* window = nullptr)
{
    Events e;
    const int w = c.noteOn (ch, n, v, e);
    if (window != nullptr)
        *window = w;
    return e;
}

static Events release (Core& c, int ch, int n, int v = 0)
{
    Events e;
    c.noteOff (ch, n, v, e);
    return e;
}

static bool same (const Events& a, const Events& b)
{
    if (a == b)
        return true;
    auto dump = [] (const Events& x)
    {
        for (const auto& e : x)
            std::printf ("      %s ch%d %d %d\n", e.type == Event::Type::noteOn ? "on " : e.type == Event::Type::noteOff ? "off" : "cc ",
                         e.channel + 1, e.data1, e.data2);
    };
    std::printf ("    got:\n"); dump (a);
    std::printf ("    want:\n"); dump (b);
    return false;
}

// Defaults with no velocity offset, to test transposition on its own.
static Core plainCore()
{
    Core c;
    for (int i = 0; i < kNumWindows; ++i)
    {
        auto w = c.getWindow (i);
        w.velocityOffset = 0;
        c.setWindow (i, w);
    }
    return c;
}

static void testTransposeAndRelease()
{
    Core c = plainCore();
    int w = -2;
    CHECK (same (press (c, 0, 60, 96, &w), { on (0, 72, 96) }));
    CHECK_EQ (w, 0);
    CHECK_EQ (c.heldInWindow (0), 1);

    CHECK (same (press (c, 0, 62, 108, &w), { on (0, 81, 108) }));
    CHECK_EQ (w, 1);
    CHECK (same (press (c, 0, 64, 115, &w), { on (0, 88, 115) }));
    CHECK_EQ (w, 2);
    CHECK (same (press (c, 0, 65, 127, &w), { on (0, 93, 127) }));
    CHECK_EQ (w, 3);
    CHECK (same (press (c, 0, 67, 50, &w), { on (0, 67, 50) }));   // soft: passes through
    CHECK_EQ (w, -1);

    // Change the settings while notes are held: note-offs still match the note-ons.
    auto x = c.getWindow (0);
    x.jump = 7;
    x.channel = 5;
    x.cc = 1;
    c.setWindow (0, x);
    CHECK (same (release (c, 0, 60, 33), { off (0, 72, 33) }));
    CHECK_EQ (c.heldInWindow (0), 0);

    CHECK (same (release (c, 0, 62), { off (0, 81) }));
    CHECK (same (release (c, 0, 64), { off (0, 88) }));
    CHECK (same (release (c, 0, 65), { off (0, 93) }));
    CHECK (same (release (c, 0, 67), { off (0, 67) }));
    for (int i = 0; i < kNumWindows; ++i)
        CHECK_EQ (c.heldInWindow (i), 0);

    // Unknown note-off (key held before the plugin loaded) passes through.
    CHECK (same (release (c, 3, 40, 10), { off (3, 40, 10) }));
}

static void testVelocityOffset()
{
    Core c;   // defaults: -20
    CHECK_EQ (c.getWindow (0).velocityOffset, -20);
    CHECK (same (press (c, 0, 60, 96), { on (0, 72, 76) }));
    CHECK (same (press (c, 0, 61, 50), { on (0, 61, 50) }));   // pass-through notes keep their velocity

    auto w = c.getWindow (1);
    w.velocityOffset = 30;   // louder, clipped at 127
    c.setWindow (1, w);
    CHECK (same (press (c, 0, 62, 108), { on (0, 81, 127) }));

    w.velocityOffset = -126;  // never below 1 (velocity 0 would be a note-off)
    c.setWindow (1, w);
    CHECK (same (press (c, 0, 63, 108), { on (0, 82, 1) }));
}

static void testCcFramesHarmonicNote()
{
    Core c = plainCore();
    auto w = c.getWindow (0);
    w.cc = 74;
    w.ccValue = 90;
    c.setWindow (0, w);

    // CC before the note starts, back to 0 after it ends.
    CHECK (same (press (c, 0, 60, 96), { cc (0, 74, 90), on (0, 72, 96) }));
    CHECK (same (release (c, 0, 60), { off (0, 72), cc (0, 74, 0) }));

    // Pass-through notes send no CC.
    CHECK (same (press (c, 0, 60, 40), { on (0, 60, 40) }));
    CHECK (same (release (c, 0, 60), { off (0, 60) }));

    // Two harmonic notes share the CC: it returns to 0 only when the last one ends.
    CHECK (same (press (c, 0, 60, 96), { cc (0, 74, 90), on (0, 72, 96) }));
    CHECK (same (press (c, 0, 64, 97), { cc (0, 74, 90), on (0, 76, 97) }));
    CHECK (same (release (c, 0, 60), { off (0, 72) }));
    CHECK (same (release (c, 0, 64), { off (0, 76), cc (0, 74, 0) }));

    // Changing the CC while a note is held: the note's own CC is the one reset.
    CHECK (same (press (c, 0, 60, 96), { cc (0, 74, 90), on (0, 72, 96) }));
    w.cc = kCcOff;
    c.setWindow (0, w);
    CHECK (same (release (c, 0, 60), { off (0, 72), cc (0, 74, 0) }));
}

static void testOutputChannel()
{
    Core c = plainCore();
    auto w = c.getWindow (1);
    w.channel = 10;   // MIDI channel 10 = index 9
    w.cc = 1;
    w.ccValue = 127;
    c.setWindow (1, w);

    CHECK (same (press (c, 0, 62, 108), { cc (9, 1, 127), on (9, 81, 108) }));
    CHECK_EQ (c.outputFor (0, 62).channel, 9);
    CHECK_EQ (c.outputFor (0, 62).note, 81);
    CHECK (same (press (c, 0, 63, 60), { on (0, 63, 60) }));   // pass-through stays on its channel

    // Settings change mid-note: the note-off and CC reset follow the note to channel 10.
    w.channel = kSameChannel;
    c.setWindow (1, w);
    CHECK (same (release (c, 0, 62), { off (9, 81), cc (9, 1, 0) }));
    CHECK (same (release (c, 0, 63), { off (0, 63) }));
}

static void testKeepOriginal()
{
    Core c;   // defaults: -20 velocity offset
    auto w = c.getWindow (0);
    w.keepOriginal = true;
    c.setWindow (0, w);

    // The original plays unchanged, the harmonic note is layered on top; both end together.
    int win = -2;
    CHECK (same (press (c, 0, 60, 96, &win), { on (0, 60, 96), on (0, 72, 76) }));
    CHECK_EQ (win, 0);
    CHECK_EQ (c.heldInWindow (0), 1);
    CHECK (c.outputFor (0, 60).alsoOriginal);
    CHECK (same (release (c, 0, 60, 12), { off (0, 72, 12), off (0, 60, 12) }));
    CHECK_EQ (c.heldInWindow (0), 0);

    // Other windows still replace the note; notes outside every window play once.
    CHECK (same (press (c, 0, 62, 108), { on (0, 81, 88) }));
    CHECK (! c.outputFor (0, 62).alsoOriginal);
    CHECK (same (press (c, 0, 64, 40), { on (0, 64, 40) }));

    // With a CC and another channel: the original stays on its own channel with no CC.
    w.cc = 74;
    w.ccValue = 100;
    w.channel = 5;
    c.setWindow (0, w);
    CHECK (same (press (c, 1, 50, 97), { on (1, 50, 97), cc (4, 74, 100), on (4, 62, 77) }));
    CHECK (same (release (c, 1, 50), { off (4, 62), cc (4, 74, 0), off (1, 50) }));

    // Switching it off while a note is held: that note still ends both of its notes.
    w.channel = kSameChannel;
    w.cc = kCcOff;
    c.setWindow (0, w);
    press (c, 2, 60, 96);
    w.keepOriginal = false;
    c.setWindow (0, w);
    CHECK (same (release (c, 2, 60), { off (2, 72), off (2, 60) }));

    // Jump 0 on the same channel: two note-ons on one key, a single note-off at the end.
    w.keepOriginal = true;
    w.jump = 0;
    c.setWindow (0, w);
    CHECK (same (press (c, 3, 60, 96), { on (3, 60, 96), on (3, 60, 76) }));
    CHECK (same (release (c, 3, 60), { off (3, 60) }));

    // All Notes Off ends the original too.
    w.jump = 12;
    c.setWindow (0, w);
    press (c, 4, 60, 96);
    Events e;
    c.resetChannel (4, e);
    CHECK (same (e, { off (4, 72), off (4, 60) }));
}

static void testChannelsAreSeparate()
{
    Core c = plainCore();
    CHECK (same (press (c, 0, 60, 96), { on (0, 72, 96) }));
    CHECK (same (press (c, 1, 60, 30), { on (1, 60, 30) }));
    CHECK_EQ (c.outputFor (0, 60).note, 72);
    CHECK_EQ (c.outputFor (1, 60).note, 60);
    CHECK (same (release (c, 1, 60), { off (1, 60) }));
    CHECK (same (release (c, 0, 60), { off (0, 72) }));
}

static void testSharedOutputNote()
{
    // C4 hit hard becomes C5; C5 played softly is also C5. Releasing one must not cut the other.
    Core c = plainCore();
    CHECK (same (press (c, 0, 60, 96), { on (0, 72, 96) }));
    CHECK (same (press (c, 0, 72, 40), { on (0, 72, 40) }));
    CHECK (same (release (c, 0, 60), {}));
    CHECK (same (release (c, 0, 72), { off (0, 72) }));
}

static void testRetrigger()
{
    // The same key twice without a note-off (overlapping notes in a part).
    Core c = plainCore();
    auto w = c.getWindow (0);
    w.cc = 11;
    c.setWindow (0, w);

    CHECK (same (press (c, 0, 60, 96), { cc (0, 11, 127), on (0, 72, 96) }));
    CHECK (same (press (c, 0, 60, 40), { off (0, 72), cc (0, 11, 0), on (0, 60, 40) }));
    CHECK_EQ (c.heldInWindow (0), 0);
    CHECK (same (release (c, 0, 60), { off (0, 60) }));
    CHECK (same (release (c, 0, 60), { off (0, 60) }));   // the orphaned note-off passes through
}

static void testOutOfRange()
{
    Core c = plainCore();
    CHECK (same (press (c, 0, 120, 127), { on (0, 120, 127) }));   // +28 would be 148
    CHECK (same (release (c, 0, 120), { off (0, 120) }));

    auto w = c.getWindow (0);
    w.jump = -24;
    c.setWindow (0, w);
    CHECK (same (press (c, 0, 10, 96), { on (0, 10, 96) }));   // -24 would be -14
    int win = -2;
    CHECK (same (press (c, 0, 30, 96, &win), { on (0, 6, 96) }));
    CHECK_EQ (win, 0);
}

static void testReset()
{
    Core c = plainCore();
    auto w = c.getWindow (3);
    w.channel = 3;
    w.cc = 20;
    c.setWindow (3, w);

    press (c, 0, 60, 96);
    press (c, 0, 61, 40);
    press (c, 0, 62, 127);   // -> channel 3 with CC 20
    press (c, 2, 50, 96);
    CHECK_EQ (c.heldInWindow (0), 2);
    CHECK_EQ (c.heldInWindow (3), 1);

    // All Notes Off on channel 1 ends its notes everywhere, including on channel 3.
    Events e;
    c.resetChannel (0, e);
    CHECK (same (e, { off (0, 72), off (0, 61), off (2, 90), cc (2, 20, 0) }));
    CHECK_EQ (c.heldInWindow (0), 1);
    CHECK_EQ (c.heldInWindow (3), 0);
    CHECK_EQ (c.outputFor (0, 60).note, 60);
    CHECK_EQ (c.outputFor (2, 50).note, 62);

    c.reset();
    CHECK_EQ (c.heldInWindow (0), 0);
    CHECK_EQ (c.outputFor (2, 50).note, 50);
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
    testVelocityOffset();
    testCcFramesHarmonicNote();
    testOutputChannel();
    testKeepOriginal();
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
