#pragma once

// Measures how late a MIDI-driven gate (e.g. an Encore Expressionist output) lands
// compared with the Cubase grid, so its MIDI track delay can be set.
//
// The user plays a MIDI part with one short note on every beat to the converter, and
// patches one of its gate outputs into a return input. While the transport runs, every
// rising gate edge is placed on the timeline as Cubase would record it, and compared
// with the nearest beat:
//
//     recorded position = song position at (input time - plugin latency - host round trip)
//
// Measuring against beats (not steps) leaves +/- half a beat of range, enough even if
// Cubase does not delay MIDI to external hardware for plugin latency.
//
// Threads: arm()/cancel()/finish()/result() on the message thread, process() on the
// audio thread. Nothing is allocated on the audio thread.

#include "Calibrator.h"
#include "SyncEngine.h"

#include <array>
#include <atomic>
#include <cstdint>

namespace modsync
{

struct MidiMeasureResult
{
    Stat   lateness;                    // ms after the beat (negative = early)
    double roundTripMs = 0.0;           // host round trip used to place the edges
    bool   valid = false;
    double suggestedTrackDelayMs = 0.0; // set the Cubase MIDI track's Delay to this
    double jitterMs = 0.0;              // spread (max - min)
    double stdDevMs = 0.0;
};

class MidiLatencyMeter
{
public:
    enum class State : int { Idle, Armed, Measuring, Captured, Done, Aborted };
    static constexpr int kMaxNotes = 128;

    void prepare (double sampleRate);

    // roundTripMs: the host's input + output latency (or the loopback a calibration
    // measured). The meter waits for the transport to start.
    bool arm (int notesToMeasure, double roundTripMs);
    void cancel();

    // Audio thread. blockStart = the engine's absolute time for this block's first sample.
    void process (const float* in, int numSamples, int64_t blockStart, const Transport& t, int latencySamples);

    State state() const noexcept { return (State) st.load (std::memory_order_acquire); }
    int   notesMeasured() const noexcept { return count.load(); }
    int   notesWanted() const noexcept { return wanted; }

    // Message thread: once Captured (or to end early while Measuring), compute the result.
    void finish();
    const MidiMeasureResult& result() const noexcept { return res; }

private:
    void set (State s) { st.store ((int) s, std::memory_order_release); }

    double sr = 48000.0;
    std::atomic<int> st { (int) State::Idle };
    std::atomic<int> count { 0 };
    int    wanted = 32;
    double roundTrip = 0.0;
    std::array<double, kMaxNotes> late {};
    MidiMeasureResult res;

    // edge detector
    static constexpr int kRing = 64;
    std::array<float, kRing> ring {};
    int    ringPos = 0;
    int    span = 12;
    int    holdoff = 0;
    int    holdoffSamples = 960;
    float  jumpThreshold = 0.05f;

    // transport tracking
    bool   wasPlaying = false;
    double expectedPpq = 0.0;
    double validFromPpq = 0.0;
};

} // namespace modsync
