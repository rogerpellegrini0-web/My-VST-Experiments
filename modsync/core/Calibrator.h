#pragma once

// ModSync calibration: sends test pulses, listens to what comes back from the modular,
// and works out how early the plugin has to send its clock so the modular lands on the
// grid, and whether the Q960's note has reached its new pitch before the voice gate opens.
//
// Return inputs (any may be missing):
//   kInRef   - a mult of the pulse output straight back into the interface (loopback).
//              Measures the interface's own round trip, so it can be taken out.
//   kInVoice - the voice audio (VCA / mixer out).
//   kInPitch - audio of an oscillator that follows the Q960 row, tuned high (about
//              1-2 kHz) and not through a VCA. Its pitch is tracked cycle by cycle, so
//              the settling is measured in cents and AC coupling doesn't matter.
//   kInGate  - the delayed voice gate (511AC out).
//
// Threads: start()/cancel()/analyse()/result() on the message thread, processBlock() on
// the audio thread. The capture buffer is allocated in prepare(), never on the audio thread.

#include "SyncEngine.h"

#include <atomic>
#include <cstdint>
#include <vector>

namespace modsync
{

enum Input : int { kInRef = 0, kInVoice, kInPitch, kInGate, kNumInputs };

struct CalibrationConfig
{
    int    numPulses          = 24;     // covers most of a 32-step 568 pattern
    double intervalMs         = 250.0;  // must be longer than window + voice release
    double windowMs           = 120.0;  // how long after each pulse to look for a response
    double prerollMs          = 100.0;
    int    pulseOutput        = kClock; // kClock (568 path) or kLane1 (direct gate lane)
    double pulseMs            = 5.0;
    double reportedRoundTripMs = 0.0;   // host's input+output latency; 0 = unknown
    double targetMarginMs     = 1.0;    // wanted gap between "pitch settled (fine)" and "gate opens"
    double coarseCents        = 20.0;   // "nearly there": a slide is still faintly audible
    double fineCents          = 5.0;    // "there": below what anyone hears
};

struct Stat
{
    int    count  = 0;
    double median = 0.0, min = 0.0, max = 0.0;   // milliseconds after the pulse left
    double p10 = 0.0, p90 = 0.0;                 // typical range, ignoring the odd outlier
    double spread() const { return p90 - p10; }
};

struct CalibrationResult
{
    int  pulsesSent = 0;
    Stat ref, voice, gate;               // ms after the pulse left
    Stat pitchStart;                     // ms: the oscillator starts to move
    Stat pitchCoarse, pitchFine;         // ms: within coarseCents / fineCents of the new pitch
    Stat marginCoarse, marginFine;       // ms: gate opens - pitch settled (negative = too early)
    Stat errorAtGate;                    // cents still to go when the gate opens
    double coarseCents = 20.0, fineCents = 5.0;
    bool   pitchSignal = false;          // an oscillator was found on the pitch input
    double pitchLowHz = 0.0, pitchHighHz = 0.0;   // range of the oscillator seen (5th-95th percentile)
    int    pitchStepsMeasured = 0;       // how many test steps gave a usable pitch step

    // Every Q960 step seen, as cents from its new pitch, approaching from below (the old
    // pitch is at -|step|). Point j is j * curveStepMs after the test pulse left.
    std::vector<std::vector<float>> pitchCurves;
    double curveStepMs = 0.25;

    bool   advanceValid = false;
    double suggestedAdvanceMs = 0.0;    // set the plugin's Advance (or Lane Advance) to this
    double moduleDelayMs = 0.0;         // voice - ref: what the modular itself takes
    bool   driverErrorKnown = false;
    double driverErrorMs = 0.0;         // ref - reported: latency the driver did not report

    bool   marginValid = false;
    double suggestedExtraGateDelayCoarseMs = 0.0;   // add this to the 511AC delay (coarse tolerance)
    double suggestedExtraGateDelayFineMs   = 0.0;   // the same for the fine tolerance
    bool   inTuneAtGate = false;    // every note is within ~1.5 x fineCents when its gate opens
};

class Calibrator
{
public:
    enum class State : int { Idle, Running, Captured, Done, Aborted };

    // maxSeconds bounds numPulses * interval + preroll + window.
    void prepare (double sampleRate, double maxSeconds = 16.0);

    bool start (const CalibrationConfig& c);    // false if busy or too long for the buffer
    void cancel();

    // Audio thread, *before* SyncEngine::process() for the same block.
    void processBlock (SyncEngine& engine, const float* const* in, int numInputs,
                       int numSamples, bool transportPlaying);

    State state() const noexcept { return (State) st.load (std::memory_order_acquire); }
    double progress() const noexcept;   // 0..1 while running

    // Message thread, once state() == Captured. Fills result() and moves to Done.
    void analyse();
    const CalibrationResult& result() const noexcept { return res; }
    const CalibrationConfig& config() const noexcept { return cfg; }

    // Offline helpers (also used by the tests). Times are in samples after `at`.
    static bool findOnset (const float* x, int64_t length, int64_t at, int pre, int window, double& onset);
    // Rising edge of a gate. Works through AC coupling: it looks at the jump over
    // `span` samples rather than the level, so the slow undershoot after an earlier gate
    // is not mistaken for a new one.
    static bool findEdge (const float* x, int64_t length, int64_t at, int pre, int window, int span, double& edge);
    // Pitch of an oscillator, once per cycle: time (samples, cycle midpoint) and cents.
    struct PitchPoint { double t; double cents; };
    static void trackPitch (const float* x, int64_t length, double sampleRate, std::vector<PitchPoint>& out);

    // One Q960 step seen in the pitch track. Times in samples after `at`.
    struct PitchStep
    {
        double start = 0.0, coarse = 0.0, fine = 0.0;
        double stepCents = 0.0, noiseCents = 0.0;
        double errorAtGate = -1.0;      // cents from the new pitch when the gate opened
        std::vector<float> curve;       // cents from the new pitch, approaching from below
    };
    static bool analysePitchStep (const std::vector<PitchPoint>& track, int64_t at, int pre, int window,
                                  double sampleRate, double coarseCents, double fineCents, double gateAt,
                                  int curveStepSamples, PitchStep& out);

private:
    void set (State s) { st.store ((int) s, std::memory_order_release); }

    double sr = 48000.0;
    CalibrationConfig cfg;
    CalibrationResult res;
    std::atomic<int>  st { (int) State::Idle };

    std::vector<float>   capture[kNumInputs];
    std::vector<int64_t> emitted;           // absolute output time of each pulse
    int64_t capacity = 0;

    // audio-thread state for the run in progress
    bool    begun = false;
    int64_t recStart = 0;
    int64_t recorded = 0;
    int64_t total = 0;
    int     nextPulse = 0;
    std::atomic<int> sent { 0 };
};

Stat makeStat (std::vector<double> values);

} // namespace modsync
