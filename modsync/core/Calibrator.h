#pragma once

// ModSync calibration: sends test pulses, listens to what comes back from the modular,
// and works out how early the plugin has to send its clock so the modular lands on the
// grid, and whether the Q960's CV has settled before the voice gate opens.
//
// Return inputs (any may be missing):
//   kInRef   - a mult of the pulse output straight back into the interface (loopback).
//              Measures the interface's own round trip, so it can be taken out.
//   kInVoice - the voice audio (VCA / mixer out).
//   kInCv    - the Q960 row CV (needs a DC-coupled input).
//   kInGate  - the delayed voice gate (511AC out) (DC-coupled input preferred).
//
// Threads: start()/cancel()/analyse()/result() on the message thread, processBlock() on
// the audio thread. The capture buffer is allocated in prepare(), never on the audio thread.

#include "SyncEngine.h"

#include <atomic>
#include <cstdint>
#include <vector>

namespace modsync
{

enum Input : int { kInRef = 0, kInVoice, kInCv, kInGate, kNumInputs };

struct CalibrationConfig
{
    int    numPulses          = 24;     // covers most of a 32-step 568 pattern
    double intervalMs         = 250.0;  // must be longer than window + voice release
    double windowMs           = 120.0;  // how long after each pulse to look for a response
    double prerollMs          = 100.0;
    int    pulseOutput        = kClock; // kClock (568 path) or kLane1 (direct gate lane)
    double pulseMs            = 5.0;
    double reportedRoundTripMs = 0.0;   // host's input+output latency; 0 = unknown
    double targetMarginMs     = 1.0;    // wanted gap between "CV settled" and "gate opens"
    bool   cvInputAcCoupled   = false;  // undo the input's high-pass before judging the CV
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
    Stat ref, voice, cvSettle, cvStart, gate, margin;
    Stat cvSettle5, margin5;            // the same, for "within 5 %" instead of 2 %

    // Every Q960 transition seen, normalised (0 = old pitch, 1 = new pitch). Point j is
    // j * curveStepMs after the test pulse left the plugin, like the other timings.
    std::vector<std::vector<float>> cvCurves;
    double curveStepMs = 0.25;

    bool   advanceValid = false;
    double suggestedAdvanceMs = 0.0;    // set the plugin's Advance (or Lane Advance) to this
    double moduleDelayMs = 0.0;         // voice - ref: what the modular itself takes
    bool   driverErrorKnown = false;
    double driverErrorMs = 0.0;         // ref - reported: latency the driver did not report

    double inputHighpassHz1 = 0.0;      // what the CV input's high-pass was identified as (0 = none)
    double inputHighpassHz2 = 0.0;

    bool   marginValid = false;
    double suggestedExtraGateDelayMs = 0.0;   // add this to the 511AC delay (CV within 2 %)
    double suggestedExtraGateDelay5Ms = 0.0;  // the same for "within 5 %"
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
    // settled: within 2 % of the step; settled5 (optional): within 5 %.
    // curve (optional): the transition normalised to 0 = old value, 1 = new value,
    // from `at` to `at + window`, one point every curveStepSamples.
    static bool findSettle (const float* x, int64_t length, int64_t at, int pre, int window, double sampleRate,
                            double& changeStart, double& settled, double* settled5 = nullptr,
                            std::vector<float>* curve = nullptr, int curveStepSamples = 12);

    // AC-coupled inputs: find the CV steps, fit a one- or two-stage high-pass that explains
    // the whole capture, and invert it (see Calibrator.cpp).
    struct HighpassModel { double f1 = 0.0, f2 = 0.0, residual = 0.0; };   // corners in Hz, 0 = none
    static std::vector<int64_t> findSteps (const float* y, int64_t length, const std::vector<int64_t>& pulses,
                                           int pre, int window, double sampleRate);
    static HighpassModel identifyHighpass (const float* y, int64_t length, double sampleRate,
                                           const std::vector<int64_t>& steps);
    static void undoHighpass (const float* y, int64_t length, double sampleRate, const HighpassModel& m,
                              std::vector<float>& out);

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
