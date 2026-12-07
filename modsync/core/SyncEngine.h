#pragma once

// ModSync sync engine: framework-independent, real-time safe after prepare().
//
// Turns the host transport (play/stop, song position, tempo, cycle loop) and MIDI notes
// into sample-accurate pulses and gates on audio outputs, which a DC-coupled (or, for
// short triggers, any) audio interface sends to the modular.
//
// Timing model
// ------------
// The plugin reports a fixed latency L (the "latency budget") to the host. The host
// delays every other track by L, so anything we write with an internal delay of exactly
// L lines up with the rest of the project. We write the sequencer outputs with a delay
// of L - A instead, so they leave A milliseconds *early* ("advance"). A is what the
// calibration measures: the time the modular needs from a clock edge to sound
// (568 response + gate delay + envelope attack, plus any interface latency the driver
// does not report).
//
// The rest of the budget (L - A) is "look-back" room: on start or on a cycle jump we
// can still place a reset, and if needed a burst of chase clocks, *before* the first
// clock, even though the host only told us about the start in this very block.

#include <array>
#include <cstdint>
#include <vector>

namespace modsync
{

enum Output : int
{
    kClock = 0,   // one pulse per step                -> 568 clock in
    kReset,       // reset before the first clock        -> 568A row resets + Q960 stage 9 trigger
    kRun,         // high while the transport runs       -> optional (start/stop inputs, VCA mute)
    kBar,         // pulse on every pattern start        -> optional (re-sync, scope, other sequencers)
    kLane1,       // MIDI channel 1..4 -> gate/trigger lanes played straight from the DAW
    kLane2,
    kLane3,
    kLane4,
    kRhythm,      // rhythm pattern (or a copy of the clock) -> 568 SHIFT IN 3 (voice 2's row)
    kNumOutputs
};

constexpr int kNumLanes = 4;

enum class StartMode
{
    ResetThenClock,     // reset arms step 1; the first clock plays step 1 (most sequencers)
    ResetIsFirstStep,   // reset jumps onto step 1 itself; the next clock goes to step 2
    ResetThenExtraClock // after a reset the first clock is silent and the second plays step 1
                        // (seen on a Moon 568 via Reset All): one extra clock is sent just
                        // before the downbeat
};

enum class ChaseMode
{
    WaitForPattern,     // started mid-pattern: hold the clock until the next pattern start
    Burst               // started mid-pattern: reset, then fast clocks up to the right step
};

enum class LaneMode { Gate, Trigger };

enum class RhythmPhase
{
    RestartEachPattern,   // the rhythm starts again on every pattern start (bar 1 of the pattern)
    Free                  // the rhythm runs from bar 1 of the song on (polymeters keep phasing)
};

enum class SwingUnit { Sixteenth, Eighth };   // the note value that is swung

struct Settings
{
    double latencyBudgetMs   = 100.0;   // reported to the host; change only while stopped
    double advanceMs         = 0.0;     // sequencer group (clock/reset/run/bar): + = earlier
    double laneAdvanceMs     = 0.0;     // MIDI lanes: + = earlier
    std::array<double, kNumOutputs> trimMs {};   // extra per-output advance (reset follows clock)

    int    stepsPerBeat      = 4;       // 4 = 1/16 notes
    int    patternSteps      = 16;      // pattern length, counted from bar 1
    double pulseMs           = 5.0;     // clock / reset / bar / trigger width
    float  level             = 1.0f;    // output level of a high pulse or gate (full scale = 1)

    StartMode startMode      = StartMode::ResetThenClock;
    double resetLeadMs       = 10.0;    // reset precedes the first clock by this much (a Moon 568 needs ~10 ms)
    ChaseMode chase          = ChaseMode::Burst;
    double chaseIntervalMs   = 10.0;    // spacing of burst clocks (a Moon 568 misses some at 5 ms)
    bool   resetOnStop       = false;

    // Swing / shuffle: in each pair of swing units (e.g. two 16ths), the first unit is
    // stretched to swingPercent of the pair and the second squeezed into the rest.
    // 50 % = straight, 66.7 % = triplet feel, 75 % = dotted. Downbeats, every pair start
    // and pattern starts stay on the grid; only the clocks in between move. If the clock
    // resolution can't express the unit (e.g. 1/8 clock with 1/16 swing, triplet clocks),
    // swing has no effect.
    double    swingPercent   = 50.0;
    SwingUnit swingOn        = SwingUnit::Sixteenth;
    bool   resyncEachPattern = false;   // send a reset before every pattern start too

    // Groove template (timing feel): 0 = none, i > 0 = grooveLibrary()[i - 1]. Applied on
    // top of swing; Amount scales its offsets (0 = straight, 1 = as written, up to 1.5).
    int    groove            = 0;
    double grooveAmount      = 1.0;

    // Rhythm output: 0 = off (a copy of the clock, chase clocks included), i > 0 = pattern
    // rhythmLibrary()[i - 1]. Hits follow the clock's timing; ratchets never come closer
    // together than chaseIntervalMs (the 568's minimum clock spacing).
    int         rhythm      = 0;
    RhythmPhase rhythmPhase = RhythmPhase::RestartEachPattern;

    std::array<LaneMode, kNumLanes> laneMode { LaneMode::Gate, LaneMode::Gate, LaneMode::Gate, LaneMode::Gate };
    double retriggerGapMs    = 1.0;     // gate drops this long for an overlapping note-on

    // AC-coupled interface outputs (e.g. the original silver Apollo) pass short pulses
    // but cannot hold a level. Run becomes a start trigger, gate lanes become triggers,
    // and chase bursts use a low duty cycle so the coupling cannot pull them under the
    // modules' trigger threshold.
    bool   acCoupledOutputs  = false;
};

struct Transport
{
    bool   playing      = false;
    double ppq          = 0.0;      // song position of the first sample in the block, in beats
    double bpm          = 120.0;
    bool   looping      = false;
    double loopStartPpq = 0.0;
    double loopEndPpq   = 0.0;
};

struct NoteEvent
{
    int  sampleOffset = 0;
    int  lane         = 0;      // 0..kNumLanes-1
    bool on           = true;
    bool allOff       = false;  // all-notes-off / panic: drop the gate whatever is held
};

class SyncEngine
{
public:
    void prepare (double sampleRate, int maxBlockSize);
    void reset();                               // clears all state and pending events

    void setSettings (const Settings& s);       // call before process(), on the audio thread
    const Settings& settings() const noexcept { return cfg; }

    int latencySamples() const noexcept { return latency; }
    static int latencySamplesFor (double latencyBudgetMs, double sampleRate);

    // out[ch] may be nullptr for outputs the host did not enable.
    void process (const Transport& t, const NoteEvent* notes, int numNotes,
                  float* const* out, int numOutputs, int numSamples);

    // Absolute output sample index of the first sample of the next/current block. The
    // calibrator uses this to relate pulses it emits to what comes back on the inputs.
    int64_t outputTime() const noexcept { return outBase; }

    // Calibration: put a pulse on `output` at `sampleOffset` inside the coming block,
    // with no delay at all. Returns its absolute output time. Call before process().
    int64_t emitTestPulse (int output, int sampleOffset, double widthMs);

    // Status for the UI (approximate, any thread).
    bool    isWaitingForPattern() const noexcept { return pendingStart && waitingForPattern; }
    int64_t lastClockedStep() const noexcept { return lastStep; }

    // Song position (beats) of step k's clock, with swing applied.
    double stepPpq (int64_t k) const noexcept;
    // Swing applied to any song position (identity when swing is off).
    double swingPpq (double ppq) const noexcept;
    // How far the groove template moves a song position, in beats (+ = later).
    double grooveOffset (double ppq) const noexcept;
    bool   swingActive() const noexcept;
    int     droppedEvents() const noexcept { return dropped; }

    // Where the last start (or jump) landed, for the UI: how far past a step boundary the
    // host's song position was, and how many chase clocks that took.
    struct StartInfo
    {
        int     count = 0;          // increments on every start / jump
        double  msAfterStep = 0.0;  // 0 = exactly on a step boundary
        int64_t step = 0;           // the step the sequence (re)starts on
        int     chaseClocks = 0;
        bool    waiting = false;    // waiting for the next pattern start instead
    };
    StartInfo lastStart() const noexcept { return startInfo; }

    // Activity, for indicator lights: how many pulses / gate-ons each output has sent
    // (counted when they actually go out), whether the sequence is running, and which
    // pattern step (0-based) was last clocked.
    uint32_t outputActivity (int out) const noexcept { return activity[(size_t) out]; }
    bool     isRunning() const noexcept { return running; }
    int      currentPatternStep() const noexcept { return running && lastStep >= 0 ? phaseOf (lastStep) : -1; }
    // Which cell of the rhythm pattern was last reached (0-based), -1 = not running / off.
    int      currentRhythmCell() const noexcept { return running && cfg.rhythm > 0 ? rhythmIndexShown : -1; }

private:
    enum class EvType : uint8_t { Pulse, GateOn, GateOff };
    struct Event
    {
        int64_t time;
        int32_t width;      // pulses only
        uint8_t out;
        EvType  type;
    };

    void push (int out, EvType type, int64_t time, int width = 0);
    void render (float* const* out, int numOutputs, int numSamples);

    int  ms (double milliseconds) const;
    int  delayFor (int out) const;
    int  pulseWidth() const { return ms (cfg.pulseMs) > 0 ? ms (cfg.pulseMs) : 1; }

    void startAt (int sampleOffset, double ppq);
    void stopAt (int sampleOffset);
    void runSegment (int start, int end, double ppqAtStart, double ppqPerSample);
    void onStep (int64_t step, int sampleOffset);
    int  phaseOf (int64_t step) const;

    // Rhythm cells are numbered from bar 1; with RestartEachPattern the numbering skips to
    // the next pattern at each pattern start.
    struct Cell { double ppq; double lengthPpq; char symbol; int index; };
    Cell rhythmCell (int64_t r) const;
    int64_t firstRhythmCellAt (double ppq) const;
    void runRhythm (int start, int end, double ppqAtStart, double ppqPerSample);

    Settings cfg;
    double   sr = 48000.0;
    int      latency = 4800;
    int      maxBlock = 512;

    std::vector<Event> events;      // sorted by time; capacity fixed in prepare()
    size_t   eventCapacity = 0;
    int      dropped = 0;

    int64_t  outBase = 0;           // absolute output sample of the current block start

    // per-output render state
    std::array<bool, kNumOutputs>    gateHigh {};
    std::array<int64_t, kNumOutputs> pulseEnd {};

    // transport state
    bool     wasPlaying = false;
    double   expectedPpq = 0.0;
    bool     pendingStart = false;
    bool     waitingForPattern = false;
    int64_t  startStep = 0;
    int      chaseCount = 0;
    bool     suppressStartClock = false;
    bool     running = false;       // sequence started (clocks flowing)
    int64_t  lastStep = -1;
    int64_t  lastRhythmCell = -1;
    double   runStartPpq = 0.0;     // rhythm hits are sent from here on
    int      rhythmIndexShown = -1;

    // What the step and rhythm-cell numbering was computed with. Changing the clock
    // resolution or the rhythm while playing renumbers from the current song position.
    int      stepsPerBeatSeen = 0;
    struct RhythmKey
    {
        int rhythm = -1, phase = -1, patternSteps = -1, stepsPerBeat = -1;
        bool operator!= (const RhythmKey& o) const
        { return rhythm != o.rhythm || phase != o.phase || patternSteps != o.patternSteps || stepsPerBeat != o.stepsPerBeat; }
    };
    RhythmKey rhythmKeySeen;
    RhythmKey currentRhythmKey() const
    { return { cfg.rhythm, (int) cfg.rhythmPhase, cfg.patternSteps, cfg.stepsPerBeat }; }

    // lanes
    std::array<int, kNumLanes> held {};

    StartInfo startInfo;
    std::array<uint32_t, kNumOutputs> activity {};
    double    currentBpm = 120.0;
};

} // namespace modsync
