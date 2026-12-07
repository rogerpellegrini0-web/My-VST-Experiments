// ModSync tests: the sync engine and calibrator driven by a simulated host, interface and
// modular rig (568 + Q960 + 511AC + voices). Exits non-zero on failure.

#include "Calibrator.h"
#include "MidiLatencyMeter.h"
#include "RhythmLibrary.h"
#include "ModularSim.h"
#include "SyncEngine.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <random>
#include <string>
#include <vector>

using namespace modsync;

static int failures = 0;
static int checks = 0;

#define CHECK(cond, ...)                                                        \
    do {                                                                        \
        ++checks;                                                               \
        if (! (cond)) {                                                         \
            ++failures;                                                         \
            std::printf ("  FAIL %s:%d: %s -- ", __FILE__, __LINE__, #cond);    \
            std::printf (__VA_ARGS__);                                          \
            std::printf ("\n");                                                 \
        }                                                                       \
    } while (0)

// ---------------------------------------------------------------------------------------
struct Harness
{
    double sr = 48000.0;
    int maxBlock = 1024;
    int block = 256;
    SyncEngine eng;
    Calibrator cal;
    sim::Rig rig;
    Settings s;

    long long tau = 0;          // process-domain sample index of the next block
    bool playing = false;
    double ppq = 0.0, bpm = 120.0;
    bool looping = false;
    double loopStart = 0.0, loopEnd = 0.0;
    long long tauAtPlay = 0;
    double ppqAtPlay = 0.0;

    std::vector<float> out[kNumOutputs], in[kNumInputs], nextIn[kNumInputs];
    std::vector<NoteEvent> notes;
    std::vector<float> laneTrace;   // lane 1 output, every sample
    std::vector<long long> clockEdges, rhythmEdges;   // rising edges, process-domain samples
    float lastClock = 0.0f, lastRhythm = 0.0f;

    Harness()
    {
        // A pattern: row 0 shifts the Q960 on every step, the voices play sparser rhythms.
        for (int i = 0; i < 32; ++i)
        {
            rig.rows[0][(size_t) i] = true;
            rig.rows[1][(size_t) i] = i % 2 == 0;
            rig.rows[2][(size_t) i] = i % 4 == 0;
            rig.rows[3][(size_t) i] = i % 4 == 3;
        }
    }

    void init()
    {
        rig.sr = sr;
        rig.init();
        eng.prepare (sr, maxBlock);
        eng.setSettings (s);
        cal.prepare (sr);
        for (auto& o : out) o.assign ((size_t) maxBlock, 0.0f);
        for (auto& i : in) i.assign ((size_t) maxBlock, 0.0f);
        for (auto& i : nextIn) i.assign ((size_t) maxBlock, 0.0f);
    }

    double sps() const { return sr * 60.0 / bpm / s.stepsPerBeat; }   // samples per step

    void play (double fromPpq)
    {
        playing = true;
        ppq = fromPpq;
        tauAtPlay = tau;
        ppqAtPlay = fromPpq;
    }

    void runBlock (int n)
    {
        Transport t { playing, ppq, bpm, looping, loopStart, loopEnd };
        const float* ins[kNumInputs];
        for (int c = 0; c < kNumInputs; ++c) ins[c] = in[c].data();
        cal.processBlock (eng, ins, kNumInputs, n, playing);

        float* outs[kNumOutputs];
        for (int c = 0; c < kNumOutputs; ++c) outs[c] = out[c].data();
        eng.process (t, notes.data(), (int) notes.size(), outs, kNumOutputs, n);
        notes.clear();

        for (int i = 0; i < n; ++i)
        {
            const float o[4] = { out[kClock][(size_t) i], out[kReset][(size_t) i], out[kRun][(size_t) i], out[kBar][(size_t) i] };
            float r[4];
            rig.tick (o, r);
            for (int c = 0; c < kNumInputs; ++c) nextIn[c][(size_t) i] = r[c];
            laneTrace.push_back (out[kLane1][(size_t) i]);
            const float c = out[kClock][(size_t) i], rh = out[kRhythm][(size_t) i];
            if (c > 0.5f && lastClock <= 0.5f) clockEdges.push_back (tau + i);
            if (rh > 0.5f && lastRhythm <= 0.5f) rhythmEdges.push_back (tau + i);
            lastClock = c; lastRhythm = rh;
        }
        // What came back during this period is the next block's input (one buffer of delay,
        // as with a real driver).
        for (int c = 0; c < kNumInputs; ++c) std::swap (in[c], nextIn[c]);

        if (playing)
        {
            ppq += n * bpm / 60.0 / sr;
            if (looping && ppq >= loopEnd)
                ppq = loopStart + (ppq - loopEnd);
        }
        tau += n;
    }

    void runSamples (long long total, std::function<int()> blockSize = {})
    {
        long long done = 0;
        while (done < total)
        {
            int n = blockSize ? blockSize() : block;
            n = (int) std::min<long long> (n, total - done);
            runBlock (n);
            done += n;
        }
    }

    // Where the 568 should play a clock at song position `ppq` (hardware time).
    double expectedHwAt (double ppq) const
    {
        const double tauStep = tauAtPlay + (ppq - ppqAtPlay) * 60.0 / bpm * sr;
        return tauStep + eng.latencySamples() - s.advanceMs * sr / 1000.0 + rig.outLatency + rig.respond568;
    }

    // Where the plugin's output should rise for song position `ppq` (process domain, no
    // interface): the latency budget minus the advance after the song position.
    double expectedOutAt (double ppq) const
    {
        return tauAtPlay + (ppq - ppqAtPlay) * 60.0 / bpm * sr + eng.latencySamples() - s.advanceMs * sr / 1000.0;
    }

    // Song positions (beats) of the rhythm output's rising edges.
    std::vector<double> rhythmPpqs() const
    {
        std::vector<double> v;
        for (auto e : rhythmEdges)
            v.push_back (ppqAtPlay + ((double) e - eng.latencySamples() + s.advanceMs * sr / 1000.0 - tauAtPlay) * bpm / 60.0 / sr);
        return v;
    }

    // Where the 568 should play step k (hardware time), for a run started with play().
    double expectedHw (long long step) const
    {
        const double stepPpq = (double) step / s.stepsPerBeat;
        const double tauStep = tauAtPlay + (stepPpq - ppqAtPlay) * 60.0 / bpm * sr;
        return tauStep + eng.latencySamples() - s.advanceMs * sr / 1000.0 + rig.outLatency + rig.respond568;
    }

    // Where a gate opened at hardware time `hw` ends up in a Cubase recording, in samples
    // from the song start, given the round trip the driver reports.
    double recorded (long long hw, double reportedRoundTrip) const
    {
        const double tauIn = (double) hw + rig.inLatency + block;
        const double songZeroTau = tauAtPlay - ppqAtPlay * 60.0 / bpm * sr;
        return tauIn - songZeroTau - eng.latencySamples() - reportedRoundTrip;
    }

    // Stop the transport and let everything already scheduled reach the rig.
    void stopAndFlush()
    {
        playing = false;
        runSamples ((long long) (eng.latencySamples() + rig.outLatency + sr * 0.05));
    }

    bool calibrate (CalibrationConfig c)
    {
        if (! cal.start (c))
            return false;
        for (int i = 0; i < 2000 && cal.state() == Calibrator::State::Running; ++i)
            runBlock (block);
        if (cal.state() != Calibrator::State::Captured)
            return false;
        cal.analyse();
        return cal.state() == Calibrator::State::Done;
    }
};

static const char* name = "";
static void section (const char* n) { name = n; std::printf ("%s\n", n); }

// ---------------------------------------------------------------------------------------
static void testCalibrateAndStartOnGrid()
{
    section ("calibration -> start at bar 1 lands on the grid, step 1 first");
    Harness h;
    h.rig.gateDelayMs = 8.0;
    h.init();

    const double reported = h.rig.outLatency + h.rig.inLatency + h.block;   // honest driver
    CalibrationConfig c;
    c.reportedRoundTripMs = reported * 1000.0 / h.sr;
    CHECK (h.calibrate (c), "calibration did not complete");
    const auto& r = h.cal.result();
    std::printf ("  ref %.3f ms, voice %.3f ms (n=%d), module %.3f ms, advance %.3f ms, driver error %.3f ms\n",
                 r.ref.median, r.voice.median, r.voice.count, r.moduleDelayMs, r.suggestedAdvanceMs, r.driverErrorMs);
    CHECK (r.advanceValid, "no advance");
    CHECK (std::abs (r.ref.median - reported * 1000.0 / h.sr) < 0.05, "loopback %.3f", r.ref.median);
    CHECK (std::abs (r.driverErrorMs) < 0.05, "driver error %.3f", r.driverErrorMs);
    // 568 response (20 samples) + 511AC 8 ms + a bit of envelope attack
    const double modular = (h.rig.respond568 * 1000.0 / h.sr) + h.rig.gateDelayMs;
    CHECK (r.moduleDelayMs > modular - 0.05 && r.moduleDelayMs < modular + 0.4, "module %.3f vs %.3f", r.moduleDelayMs, modular);

    // Apply and play from bar 1.
    h.s.advanceMs = r.suggestedAdvanceMs;
    h.eng.setSettings (h.s);
    h.rig.clocks.clear();
    h.rig.voiceGateOn[0].clear();
    h.rig.stageAtGate[0].clear();
    h.runSamples (4800);
    h.play (0.0);
    h.runSamples ((long long) (h.sps() * 20));

    CHECK (! h.rig.clocks.empty() && h.rig.clocks[0].index == 0, "first step played was %d",
           h.rig.clocks.empty() ? -99 : h.rig.clocks[0].index);
    CHECK (h.rig.clocks.size() >= 16, "clocks %zu", h.rig.clocks.size());
    for (size_t i = 0; i < 16 && i < h.rig.clocks.size(); ++i)
        CHECK (h.rig.clocks[i].index == (int) i, "step %zu played index %d", i, h.rig.clocks[i].index);

    // Voice 1 plays even steps: each gate must land on the grid in the recording.
    const auto& g = h.rig.voiceGateOn[0];
    CHECK (g.size() >= 8, "voice gates %zu", g.size());
    double worst = 0.0;
    for (size_t i = 0; i < g.size() && i < 8; ++i)
    {
        const double rec = h.recorded (g[i], reported);
        const double grid = (double) (2 * i) * h.sps();
        worst = std::max (worst, std::abs (rec - grid) * 1000.0 / h.sr);
    }
    std::printf ("  worst recorded gate error %.3f ms\n", worst);
    CHECK (worst < 0.3, "recorded gates off the grid by %.3f ms", worst);

    // Q960 was reset to its last stage, so the first shift lands on stage 1 together
    // with the first gate.
    CHECK (! h.rig.stageAtGate[0].empty() && h.rig.stageAtGate[0][0] == 0, "first gate on stage %d",
           h.rig.stageAtGate[0].empty() ? -1 : h.rig.stageAtGate[0][0] + 1);
}

static void testDriverErrorIsFound()
{
    section ("calibration finds latency the driver does not report");
    Harness h;
    h.init();
    const double honest = h.rig.outLatency + h.rig.inLatency + h.block;
    const double reported = honest - 96;    // driver under-reports by 2 ms
    CalibrationConfig c;
    c.reportedRoundTripMs = reported * 1000.0 / h.sr;
    CHECK (h.calibrate (c), "calibration did not complete");
    const auto& r = h.cal.result();
    CHECK (r.driverErrorKnown && std::abs (r.driverErrorMs - 2.0) < 0.05, "driver error %.3f", r.driverErrorMs);
    CHECK (std::abs (r.suggestedAdvanceMs - (r.moduleDelayMs + 2.0)) < 0.05, "advance %.3f", r.suggestedAdvanceMs);

    h.s.advanceMs = r.suggestedAdvanceMs;
    h.eng.setSettings (h.s);
    h.rig.voiceGateOn[0].clear();
    h.runSamples (4800);
    h.play (0.0);
    h.runSamples ((long long) (h.sps() * 10));
    const auto& g = h.rig.voiceGateOn[0];
    CHECK (! g.empty(), "no gates");
    if (! g.empty())
    {
        const double err = std::abs (h.recorded (g[0], reported)) * 1000.0 / h.sr;
        CHECK (err < 0.3, "first gate %.3f ms off", err);
    }
}

// Expected pitch settling of the simulated Q960 + VCO, worked out from the rig itself:
// the CV starts to move (568 response + Q960 shift delay) after the clock arrives, then
// slews exponentially (time constant q960SlewMs); the VCO follows it exactly, so the
// distance from the new pitch is |step| * exp(-t / tau) cents.
struct PitchTruth { double coarse, fine; };
static PitchTruth expectedPitchSettle (const sim::Rig& rig, double coarseCents, double fineCents)
{
    const double startMs = rig.respond568 * 1000.0 / rig.sr + rig.q960ShiftDelayMs;
    std::vector<double> c, f;
    for (int k = 0; k < 24; ++k)   // calibration steps stage k -> k + 1 (row A fires on every step)
    {
        const double d = rig.stageCv[(size_t) ((k + 1) % 8)] - rig.stageCv[(size_t) (k % 8)];
        const double cents = std::abs (d) * rig.vcoOctavesPerUnit * 1200.0;
        c.push_back (startMs + rig.q960SlewMs * std::log (cents / coarseCents));
        f.push_back (startMs + rig.q960SlewMs * std::log (cents / fineCents));
    }
    return { makeStat (c).median, makeStat (f).median };
}

static void testPitchSettle()
{
    section ("Q960 pitch settling (VCO audio on Return B left), DC- and AC-coupled inputs");
    struct Case { double hp1, hp2, noise; bool saw; double baseHz; };
    for (Case cs : { Case { 0.0, 0.0, 0.0, false, 1600.0 }, Case { 3.0, 0.5, 0.0, false, 1600.0 }, Case { 6.4, 6.3, 1e-3, false, 1600.0 },
                     Case { 2.0, 1.0, 1e-3, true, 1600.0 }, Case { 3.0, 0.0, 0.0, false, 800.0 } })
    {
        Harness h;
        h.rig.gateDelayMs = 3.0;
        h.rig.inputHighpassHz = cs.hp1;
        h.rig.inputHighpass2Hz = cs.hp2;
        h.rig.inputNoise = cs.noise;
        h.rig.vcoSaw = cs.saw;
        h.rig.vcoBaseHz = cs.baseHz;
        h.init();
        CalibrationConfig c;
        CHECK (h.calibrate (c), "calibration did not complete");
        const auto& r = h.cal.result();
        const auto truth = expectedPitchSettle (h.rig, c.coarseCents, c.fineCents);
        const double coarse = r.pitchCoarse.median - r.ref.median, fine = r.pitchFine.median - r.ref.median;
        // with exact arithmetic the gate opens 0.42 + 3 ms after the clock
        std::printf ("  hp %.1f+%.1f Hz, noise %.0e, %s %.0f Hz: within 20c %.2f ms (expect %.2f), within 5c %.2f ms (expect %.2f), "
                     "gate %.2f ms, error at gate %.0f c, n=%d\n",
                     cs.hp1, cs.hp2, cs.noise, cs.saw ? "saw" : "sine", cs.baseHz, coarse, truth.coarse, fine, truth.fine,
                     r.gate.median - r.ref.median, r.errorAtGate.median, r.pitchFine.count);
        CHECK (r.pitchSignal, "no oscillator found");
        CHECK (r.pitchStepsMeasured == r.pitchFine.count, "steps measured");
        CHECK (r.pitchLowHz > 0.5 * cs.baseHz && r.pitchHighHz < 2.5 * cs.baseHz, "VCO range %.0f-%.0f Hz", r.pitchLowHz, r.pitchHighHz);
        CHECK (r.pitchFine.count >= 20, "steps measured %d", r.pitchFine.count);
        // one cycle of the oscillator is 0.4 - 1.1 ms here: that is the resolution
        CHECK (std::abs (coarse - truth.coarse) < 0.8, "coarse %.2f vs %.2f", coarse, truth.coarse);
        CHECK (std::abs (fine - truth.fine) < 0.8, "fine %.2f vs %.2f", fine, truth.fine);
        CHECK (r.marginValid && r.marginFine.min < 0.0, "a 3 ms gate delay is too short here (margin %.2f)", r.marginFine.min);
        CHECK (r.errorAtGate.median > 30.0, "pitch error at the gate %.1f cents", r.errorAtGate.median);
        CHECK ((int) r.pitchCurves.size() == r.pitchFine.count, "curves %zu", r.pitchCurves.size());
        if (! r.pitchCurves.empty())
        {
            // the curve ends at the new pitch (0 cents) and starts at least 400 cents below it
            const auto& cv = r.pitchCurves.front();
            const size_t settleIdx = (size_t) (r.pitchFine.median / r.curveStepMs);
            const size_t startIdx  = (size_t) (r.pitchStart.median / r.curveStepMs);
            CHECK (startIdx > 4 && cv[startIdx - 4] < -400.0f, "curve before the step %.1f", startIdx > 4 ? cv[startIdx - 4] : 0.0f);
            CHECK (settleIdx + 8 < cv.size() && std::abs (cv[settleIdx + 8]) < 5.0f, "curve after settling %.2f",
                   settleIdx + 8 < cv.size() ? cv[settleIdx + 8] : 99.0f);
        }
    }
}

static void testPitchMarginAdvice()
{
    section ("pitch margin: a short gate delay is flagged, a long one is fine");
    for (double delay : { 1.0, 12.0 })
    {
        Harness h;
        h.rig.gateDelayMs = delay;
        h.rig.inputHighpassHz = 3.0;
        h.init();
        CalibrationConfig c;
        CHECK (h.calibrate (c), "calibration did not complete");
        const auto& r = h.cal.result();
        std::printf ("  511AC %.0f ms: margin to 20c %.2f ms, to 5c %.2f ms, error at gate %.1f c, add %.2f..%.2f ms\n",
                     delay, r.marginCoarse.min, r.marginFine.min, r.errorAtGate.max,
                     r.suggestedExtraGateDelayCoarseMs, r.suggestedExtraGateDelayFineMs);
        CHECK (r.marginValid, "no margin");
        if (delay < 2.0)
        {
            CHECK (r.marginFine.min < 0.0 && r.errorAtGate.max > 100.0, "1 ms should be far too early");
            CHECK (r.suggestedExtraGateDelayCoarseMs < r.suggestedExtraGateDelayFineMs, "coarse advice should be smaller");
            const double fixed = r.marginFine.min + r.suggestedExtraGateDelayFineMs;
            CHECK (std::abs (fixed - c.targetMarginMs) < 0.05, "after the fix %.2f", fixed);
        }
        else
        {
            CHECK (r.marginFine.min > c.targetMarginMs && r.errorAtGate.max < 5.0, "12 ms should be fine (error %.1f c)", r.errorAtGate.max);
            CHECK (r.suggestedExtraGateDelayFineMs == 0.0, "no advice expected");
            CHECK (r.inTuneAtGate, "should report in tune at the gate");
        }
    }
}

static void testAcCoupledOutputs()
{
    section ("AC-coupled outputs (original silver Apollo): clock, reset and chase still land");
    for (double hz : { 2.0, 10.0 })
    {
        Harness h;
        h.s.acCoupledOutputs = true;
        h.s.chaseIntervalMs = 2.0;     // a long chase (13 steps) must fit in the 100 ms budget
        h.s.resetLeadMs = 4.0;
        h.rig.outputHighpassHz = hz;
        h.rig.outLatency = 300;
        h.looping = true; h.loopStart = 3.25; h.loopEnd = 4.0;   // steps 13..15: long chase every pass
        h.init();
        h.runSamples (4800);
        h.play (3.25);
        h.runSamples ((long long) (h.sps() * 3 * 6 + h.sps() * 0.5));
        h.stopAndFlush();
        int passes = 0;
        for (size_t i = 0; i < h.rig.clocks.size(); ++i)
            if (h.rig.clocks[i].index == 13)
            {
                ++passes;
                CHECK (i >= 13 && h.rig.clocks[i - 13].index == 0, "%.0f Hz: chase did not start from step 1", hz);
                for (int k = 0; k < 3 && i + (size_t) k < h.rig.clocks.size(); ++k)
                    CHECK (h.rig.clocks[i + (size_t) k].index == 13 + k, "%.0f Hz pass %d step %d = %d", hz, passes, k,
                           h.rig.clocks[i + (size_t) k].index);
            }
        std::printf ("  high-pass %.0f Hz: %d loop passes, %zu clocks, %zu resets\n", hz, passes, h.rig.clocks.size(), h.rig.resets.size());
        CHECK (passes == 7, "%.0f Hz: passes %d", hz, passes);   // the start + 6 loop wraps
        CHECK (h.rig.resets.size() == 7, "%.0f Hz: resets %zu", hz, h.rig.resets.size());
    }

    // Lanes and Run turn into triggers
    Harness h;
    h.s.acCoupledOutputs = true;
    h.init();
    h.runSamples (h.block * 4);
    const long long t0 = h.tau;
    h.notes.push_back ({ 0, 0, true });
    h.runBlock (h.block);
    h.runSamples (h.block * 60);
    const long long on = t0 + h.eng.latencySamples();
    const auto& tr = h.laneTrace;
    CHECK (tr[(size_t) on] == 1.0f && tr[(size_t) (on + 239)] == 1.0f && tr[(size_t) (on + 240)] == 0.0f,
           "lane gate should be a 5 ms trigger");
}


// A MIDI-to-CV converter (e.g. Encore Expressionist) played from a Cubase MIDI track: one
// short note per beat. Its gate comes back into a return input.
static MidiMeasureResult measureMidi (double midiLatencyMs, double jitterMs, bool hostDelaysMidiForPdc,
                                      double inputHighpassHz, double startPpq, double bpm, int notes)
{
    const double sr = 48000.0;
    const int block = 256, O = 300, I = 260;
    const int L = SyncEngine::latencySamplesFor (100.0, sr);
    const double roundTripMs = (O + I + block) * 1000.0 / sr;      // honest driver
    const long long tau0 = 4800;                                     // process time of play start
    const double spBeat = sr * 60.0 / bpm;
    const long long total = tau0 + (long long) ((notes + 4) * spBeat) + 20000;

    // Build what arrives at the plugin input, sample by sample.
    std::vector<float> x ((size_t) total, 0.0f);
    std::mt19937 rng (11);
    std::uniform_real_distribution<double> jit (-jitterMs, jitterMs);
    const long long firstBeat = (long long) std::ceil (startPpq);
    for (long long g = firstBeat; g < firstBeat + notes + 3; ++g)
    {
        const double tauBeat = tau0 + (g - startPpq) * spBeat;        // timeline g processed here
        const double hw = tauBeat + (hostDelaysMidiForPdc ? L : 0) + O + (midiLatencyMs + jit (rng)) * sr / 1000.0;
        const long long in0 = (long long) std::ceil (hw + I + block);
        for (long long k = in0; k < in0 + (long long) (0.05 * sr) && k < total; ++k)
            x[(size_t) k] = 0.8f;
    }
    if (inputHighpassHz > 0.0)
    {
        const double a = 1.0 / (1.0 + 2.0 * 3.14159265358979 * inputHighpassHz / sr);
        double px = 0.0, py = 0.0;
        for (auto& v : x) { py = a * (py + v - px); px = v; v = (float) py; }
    }

    MidiLatencyMeter m;
    m.prepare (sr);
    m.arm (notes, roundTripMs);
    for (long long tau = 0; tau + block <= total && m.state() != MidiLatencyMeter::State::Captured; tau += block)
    {
        Transport t;
        t.playing = tau >= tau0;
        t.bpm = bpm;
        t.ppq = startPpq + (tau - tau0) / spBeat;
        m.process (x.data() + tau, block, tau, t, L);
    }
    m.finish();
    return m.result();
}

static void testMidiLatencyMeter()
{
    section ("MIDI latency meter (Expressionist gates)");
    {
        auto r = measureMidi (2.5, 0.8, true, 0.0, 0.0, 120.0, 32);
        std::printf ("  2.5 ms +/- 0.8: median %.2f ms, spread %.2f ms, sd %.2f, n=%d, delay %.2f ms\n",
                     r.lateness.median, r.jitterMs, r.stdDevMs, r.lateness.count, r.suggestedTrackDelayMs);
        CHECK (r.valid && r.lateness.count == 32, "n=%d", r.lateness.count);
        CHECK (std::abs (r.lateness.median - 2.5) < 0.35, "median %.2f", r.lateness.median);
        CHECK (r.jitterMs <= 1.65 && r.jitterMs > 0.8, "spread %.2f", r.jitterMs);
        CHECK (std::abs (r.suggestedTrackDelayMs + r.lateness.median) < 1e-9, "suggestion");
    }
    {
        auto r = measureMidi (3.0, 0.0, false, 0.0, 0.0, 120.0, 16);   // MIDI not delayed for the 100 ms latency
        std::printf ("  no MIDI delay compensation: median %.2f ms, delay %.2f ms\n", r.lateness.median, r.suggestedTrackDelayMs);
        CHECK (std::abs (r.lateness.median - (3.0 - 100.0)) < 0.1, "median %.2f", r.lateness.median);
    }
    {
        auto r = measureMidi (1.7, 0.3, true, 3.0, 7.3, 97.0, 24);     // AC-coupled input, mid-bar start, 97 bpm
        std::printf ("  AC input, start at beat 7.3, 97 bpm: median %.2f ms, n=%d\n", r.lateness.median, r.lateness.count);
        CHECK (r.valid && r.lateness.count == 24, "n=%d", r.lateness.count);
        CHECK (std::abs (r.lateness.median - 1.7) < 0.2, "median %.2f", r.lateness.median);
    }
}

static void testMidSongStart (ChaseMode mode)
{
    section (mode == ChaseMode::Burst ? "start mid-pattern, burst chase" : "start mid-pattern, wait for pattern");
    Harness h;
    h.s.chase = mode;
    h.init();
    h.runSamples (4800);
    h.play (1.25);                      // step 5 of 16
    h.runSamples ((long long) (h.sps() * 14));

    if (mode == ChaseMode::Burst)
    {
        // reset, chase 0..4, then step 5 exactly on time
        CHECK (h.rig.clocks.size() >= 6, "clocks %zu", h.rig.clocks.size());
        bool found = false;
        for (const auto& c : h.rig.clocks)
            if (std::abs (c.hw - h.expectedHw (5)) <= 1)
            {
                found = true;
                CHECK (c.index == 5, "on-time clock played %d", c.index);
            }
        CHECK (found, "no clock at step 5");
        for (int k = 6; k <= 15; ++k)
            for (const auto& c : h.rig.clocks)
                if (std::abs (c.hw - h.expectedHw (k)) <= 1)
                    CHECK (c.index == k, "step %d played %d", k, c.index);
    }
    else
    {
        CHECK (! h.rig.clocks.empty(), "nothing played");
        if (! h.rig.clocks.empty())
        {
            CHECK (h.rig.clocks[0].index == 0, "first played %d", h.rig.clocks[0].index);
            CHECK (std::abs (h.rig.clocks[0].hw - h.expectedHw (16)) <= 1, "first clock at %.1f, want %.1f",
                   (double) h.rig.clocks[0].hw, h.expectedHw (16));
        }
    }
}

static void testCycleLoop()
{
    section ("cycle loop: every pass starts on the right step, nothing doubled or lost");
    {
        Harness h;                     // loop bar 1 (one 16-step pattern)
        h.looping = true; h.loopStart = 0.0; h.loopEnd = 4.0;
        h.init();
        h.runSamples (4800);
        h.play (0.0);
        h.runSamples ((long long) (h.sps() * 16 * 5 + h.sps() * 0.5));
        h.stopAndFlush();
        CHECK (h.rig.clocks.size() == 16 * 5 + 1, "clocks %zu", h.rig.clocks.size());
        for (size_t i = 0; i < h.rig.clocks.size(); ++i)
            CHECK (h.rig.clocks[i].index == (int) (i % 16), "clock %zu index %d", i, h.rig.clocks[i].index);
        for (size_t i = 1; i < h.rig.clocks.size(); ++i)
        {
            const double d = (double) (h.rig.clocks[i].hw - h.rig.clocks[i - 1].hw);
            CHECK (std::abs (d - h.sps()) <= 1.0, "interval %zu = %.1f", i, d);
        }
        CHECK (h.rig.resets.size() == 6, "resets %zu", h.rig.resets.size());
    }
    {
        Harness h;                     // loop beats 2-3: steps 4..11, mid-pattern
        h.looping = true; h.loopStart = 1.0; h.loopEnd = 3.0;
        h.init();
        h.runSamples (4800);
        h.play (1.0);
        h.runSamples ((long long) (h.sps() * 8 * 4 + h.sps() * 0.5));
        h.stopAndFlush();
        // after every reset: chase 0..3, then 4..11
        int passes = 0;
        for (size_t i = 0; i < h.rig.clocks.size(); ++i)
            if (h.rig.clocks[i].index == 4)
            {
                ++passes;
                for (int k = 0; k < 8 && i + (size_t) k < h.rig.clocks.size(); ++k)
                    CHECK (h.rig.clocks[i + (size_t) k].index == 4 + k, "pass %d step %d = %d", passes, k,
                           h.rig.clocks[i + (size_t) k].index);
                if (i + 1 < h.rig.clocks.size())
                {
                    const double d = (double) (h.rig.clocks[i + 1].hw - h.rig.clocks[i].hw);
                    CHECK (std::abs (d - h.sps()) <= 1.0, "pass %d interval %.1f", passes, d);
                }
            }
        CHECK (passes == 5, "passes %d", passes);
    }
}

static void testResetIsFirstStep()
{
    section ("sequencer whose reset plays step 1");
    Harness h;
    h.rig.resetIsFirstStep = true;
    h.s.startMode = StartMode::ResetIsFirstStep;
    h.init();
    h.runSamples (4800);
    h.play (0.0);
    h.runSamples ((long long) (h.sps() * 17.5));
    h.stopAndFlush();
    CHECK (h.rig.clocks.size() == 18, "clocks %zu", h.rig.clocks.size());
    for (size_t i = 0; i < h.rig.clocks.size(); ++i)
    {
        CHECK (h.rig.clocks[i].index == (int) (i % 16), "step %zu played %d", i, h.rig.clocks[i].index);
        CHECK (std::abs (h.rig.clocks[i].hw - h.expectedHw ((long long) i)) <= 1, "step %zu late by %.1f", i,
               h.rig.clocks[i].hw - h.expectedHw ((long long) i));
    }
}

// Swung position of step k, worked out independently: with swing s on a unit of u steps,
// within each pair of units the first unit lasts 2*s*u steps and the second the rest.
static double swungPpq (long long k, double s, int u, int spb)
{
    const long long group = 2LL * u;
    const long long x = ((k % group) + group) % group;
    const double y = x < u ? 2.0 * s * (double) x : 2.0 * s * u + (2.0 - 2.0 * s) * (double) (x - u);
    return ((double) (k - x) + y) / spb;
}

static void testSwing()
{
    section ("swing / shuffle on the clock");
    struct Case { double swing; SwingUnit unit; int u; };
    for (Case c : { Case { 60.0, SwingUnit::Sixteenth, 1 }, Case { 66.7, SwingUnit::Sixteenth, 1 },
                    Case { 75.0, SwingUnit::Sixteenth, 1 }, Case { 66.7, SwingUnit::Eighth, 2 } })
    {
        Harness h;
        h.s.swingPercent = c.swing;
        h.s.swingOn = c.unit;
        h.init();
        h.runSamples (4800);
        h.play (0.0);
        h.runSamples ((long long) (h.sps() * 32.5));
        h.stopAndFlush();
        double worst = 0.0; int wrongIndex = 0, minGapMs = 100000;
        for (size_t i = 0; i < h.rig.clocks.size(); ++i)
        {
            const double want = h.expectedHwAt (swungPpq ((long long) i, c.swing / 100.0, c.u, 4));
            worst = std::max (worst, std::abs (h.rig.clocks[i].hw - want));
            if (h.rig.clocks[i].index != (int) (i % 16)) ++wrongIndex;
            if (i > 0) minGapMs = std::min (minGapMs, (int) ((h.rig.clocks[i].hw - h.rig.clocks[i - 1].hw) * 1000 / h.sr));
        }
        std::printf ("  swing %.1f %% on %s: %zu clocks, worst %.1f samples off, shortest gap %d ms\n",
                     c.swing, c.u == 1 ? "1/16" : "1/8", h.rig.clocks.size(), worst, minGapMs);
        CHECK (h.rig.clocks.size() == 33, "clocks %zu", h.rig.clocks.size());
        CHECK (worst <= 1.0, "clock off its swung position by %.1f samples", worst);
        CHECK (wrongIndex == 0, "%d wrong steps", wrongIndex);
        // the downbeat of every beat stays on the grid
        for (size_t i = 0; i < h.rig.clocks.size(); i += 4)
            CHECK (std::abs (h.rig.clocks[i].hw - h.expectedHw ((long long) i)) <= 1, "beat at step %zu moved", i);
    }

    // a mid-pattern start on a swung step, a cycle loop and per-pattern resets with swing
    {
        Harness h;
        h.s.swingPercent = 62.0;
        h.init();
        h.runSamples (4800);
        h.play (1.25);                        // step 5, a swung (odd) step
        h.runSamples ((long long) (h.sps() * 10));
        h.stopAndFlush();
        bool found = false;
        for (const auto& c : h.rig.clocks)
            if (std::abs (c.hw - h.expectedHwAt (swungPpq (5, 0.62, 1, 4))) <= 1) { found = true; CHECK (c.index == 5, "played %d", c.index); }
        CHECK (found, "no clock on swung step 5 after a chased start");
    }
    {
        Harness h;
        h.s.swingPercent = 70.0;
        h.s.resyncEachPattern = true;
        h.looping = true; h.loopStart = 0.0; h.loopEnd = 4.0;
        h.init();
        h.runSamples (4800);
        h.play (0.0);
        h.runSamples ((long long) (h.sps() * 16 * 3 + h.sps() * 0.5));
        h.stopAndFlush();
        CHECK (h.rig.clocks.size() == 49, "loop clocks %zu", h.rig.clocks.size());
        for (size_t i = 0; i < h.rig.clocks.size(); ++i)
        {
            CHECK (h.rig.clocks[i].index == (int) (i % 16), "loop clock %zu index %d", i, h.rig.clocks[i].index);
            if (i % 16 != 0)
            {
                const double d = (double) (h.rig.clocks[i].hw - h.rig.clocks[i - 1].hw) / h.sps();
                const double want = (i % 2 == 1) ? 1.4 : 0.6;
                CHECK (std::abs (d - want) < 0.002, "loop gap %zu = %.3f steps (want %.1f)", i, d, want);
            }
        }
    }
    {
        // swing has no effect when the clock can't express it (1/8 clock, 1/16 swing)
        SyncEngine e;
        Settings s;
        s.stepsPerBeat = 2;
        s.swingPercent = 66.0;
        e.prepare (48000.0, 512);
        e.setSettings (s);
        CHECK (! e.swingActive() && std::abs (e.stepPpq (1) - 0.5) < 1e-12, "1/16 swing on a 1/8 clock should be ignored");
    }
}

static void testMoon568HomeStep()
{
    // The real 568: a reset parks it on step 1 silently. With the music programmed from
    // 568 step 2 (step 1 = home step, holding musical step 32), the default start behaviour
    // and Reset Every Pattern, musical step 1 lands on every downbeat, including the first,
    // and musical step 32 on the last 16th.
    section ("Moon 568 home-step layout (reset parks on step 1)");
    Harness h;
    h.rig.resetParksOnStep1 = true;
    h.rig.patternLen = 32;
    h.rig.rows = {};
    h.rig.rows[1][1] = true;     // musical step 1  -> 568 step 2 (index 1)
    h.rig.rows[1][0] = true;     // musical step 32 -> 568 step 1 (index 0)
    h.s.patternSteps = 32;
    h.s.resyncEachPattern = true;
    h.s.resetLeadMs = 10.0;
    h.s.chaseIntervalMs = 10.0;
    h.init();
    h.runSamples (4800);
    h.play (0.0);
    h.runSamples ((long long) (h.sps() * 32 * 3 + h.sps() * 0.5));
    h.stopAndFlush();

    // voice 1 gate opens (511AC delay after the 568 step) at musical steps 1 and 32 of each pattern
    const double gateDelay = h.rig.ms (h.rig.gateDelayMs);
    int downbeats = 0, lastSteps = 0, other = 0;
    for (const auto g : h.rig.voiceGateOn[0])
    {
        bool matched = false;
        for (int p = 0; p < 4 && ! matched; ++p)
        {
            if (std::abs ((double) g - (h.expectedHw (32 * p) + gateDelay)) <= 2) { ++downbeats; matched = true; }
            else if (std::abs ((double) g - (h.expectedHw (32 * p + 31) + gateDelay)) <= 2) { ++lastSteps; matched = true; }
        }
        if (! matched) ++other;
    }
    std::printf ("  %d notes on downbeats, %d on the last 16th, %d elsewhere\n", downbeats, lastSteps, other);
    CHECK (downbeats == 4, "downbeats %d (want 4: patterns 1-3 and the start of 4, the first included)", downbeats);
    CHECK (lastSteps == 3, "last-step notes %d", lastSteps);
    CHECK (other == 0, "%d notes in the wrong place", other);
}

static void testChaseIntervalVsSlowClockInput()
{
    // As on the real rig: playback started a little past a step boundary, so ModSync
    // chased. A 568 that can't follow clocks 2 ms apart then ends up one step behind;
    // with the default 5 ms spacing every step is right.
    section ("chase clocks and a sequencer that misses clocks under 3 ms apart");
    for (double chaseMs : { 2.0, 5.0 })
    {
        Harness h;
        h.rig.minClockIntervalMs = 3.0;
        h.s.chaseIntervalMs = chaseMs;
        h.init();
        h.runSamples (4800);
        h.play (0.02);                        // just after bar 1: the next step is step 2
        h.runSamples ((long long) (h.sps() * 8.5));
        h.stopAndFlush();
        const auto si = h.eng.lastStart();
        int wrong = 0;
        for (const auto& c : h.rig.clocks)
            for (long long k = 1; k < 9; ++k)
                if (std::abs (c.hw - h.expectedHw (k)) <= 1 && c.index != (int) k) ++wrong;
        std::printf ("  chase %.0f ms: start %.1f ms after a step, %d chase clock(s), %d steps wrong\n", chaseMs, si.msAfterStep, si.chaseClocks, wrong);
        CHECK (si.count == 1 && si.chaseClocks == 1 && std::abs (si.msAfterStep - 10.0) < 0.1, "start info");
        if (chaseMs < 3.0)
            CHECK (wrong > 0, "expected the bug to reproduce with 2 ms chase clocks");
        else
            CHECK (wrong == 0, "%d steps wrong with 5 ms chase clocks", wrong);
    }
}

static void testResetNeedsExtraClock()
{
    section ("sequencer that needs one silent clock after reset (Moon 568 via Reset All)");
    {
        // The bug as seen on the real rig: with the default start mode, everything is one step late.
        Harness h;
        h.rig.extraClockAfterReset = true;
        h.init();
        h.runSamples (4800);
        h.play (0.0);
        h.runSamples ((long long) (h.sps() * 4.5));
        h.stopAndFlush();
        CHECK (! h.rig.clocks.empty() && h.rig.clocks[0].index == 0 && std::abs (h.rig.clocks[0].hw - h.expectedHw (1)) <= 1,
               "expected the default mode to play step 1 one step late on this sequencer");
    }
    for (int scenario = 0; scenario < 4; ++scenario)
    {
        Harness h;
        h.rig.extraClockAfterReset = true;
        h.s.startMode = StartMode::ResetThenExtraClock;
        if (scenario == 2) { h.looping = true; h.loopStart = 0.0; h.loopEnd = 4.0; }
        if (scenario == 3) h.s.resyncEachPattern = true;
        h.init();
        h.runSamples (4800);
        const double from = scenario == 1 ? 1.25 : 0.0;    // 1: start mid-pattern (step 6), chase
        h.play (from);
        h.runSamples ((long long) (h.sps() * (scenario >= 2 ? 16 * 3 + 0.5 : 14.5)));
        h.stopAndFlush();
        const long long firstStep = scenario == 1 ? 5 : 0;
        int onTime = 0, wrong = 0;
        for (const auto& c : h.rig.clocks)
            for (long long k = firstStep; k < firstStep + 60; ++k)
                if (std::abs (c.hw - h.expectedHw (k % (scenario == 2 ? 16 : 1000))) <= 1 || (scenario != 2 && std::abs (c.hw - h.expectedHw (k)) <= 1))
                {
                    ++onTime;
                    if (c.index != (int) (k % 16)) ++wrong;
                    break;
                }
        std::printf ("  scenario %d: %zu clocks played, %d on the grid, %d on the wrong step\n", scenario, h.rig.clocks.size(), onTime, wrong);
        CHECK (! h.rig.clocks.empty(), "nothing played");
        if (! h.rig.clocks.empty())
        {
            const auto& c0 = h.rig.clocks[0];
            if (scenario == 1)
                CHECK (c0.index == 0, "chase starts from step 1, got %d", c0.index);
            else
                CHECK (c0.index == 0 && std::abs (c0.hw - h.expectedHw (0)) <= 1, "step 1 must play on the downbeat (index %d, %.1f samples off)",
                       c0.index, c0.hw - h.expectedHw (0));
        }
        CHECK (wrong == 0, "%d steps played on the wrong grid position", wrong);
        CHECK (onTime >= 14, "only %d steps on the grid", onTime);
        if (scenario >= 2)
        {
            // every pass and every pattern: steps 1..16 in order, evenly spaced, across the
            // loop jumps / resets (the silent clock must never show up as a played step)
            CHECK (h.rig.clocks.size() == 49, "clocks %zu", h.rig.clocks.size());
            for (size_t i = 0; i < h.rig.clocks.size(); ++i)
            {
                CHECK (h.rig.clocks[i].index == (int) (i % 16), "scenario %d clock %zu index %d", scenario, i, h.rig.clocks[i].index);
                if (i > 0)
                    CHECK (std::abs ((double) (h.rig.clocks[i].hw - h.rig.clocks[i - 1].hw) - h.sps()) <= 1.0,
                           "scenario %d interval %zu", scenario, i);
            }
        }
    }
}

static void testJitterFreeWithOddBlocksAndTempoChange()
{
    section ("random block sizes and a tempo change: every clock sample-accurate");
    Harness h;
    h.init();
    std::mt19937 rng (7);
    std::uniform_int_distribution<int> dist (17, 1024);
    h.runSamples (4800);
    h.play (0.0);
    h.runSamples ((long long) (h.sps() * 32), [&] { return dist (rng); });
    CHECK (h.rig.clocks.size() >= 31, "clocks %zu", h.rig.clocks.size());
    double worst = 0.0;
    for (size_t i = 0; i < h.rig.clocks.size(); ++i)
        worst = std::max (worst, std::abs (h.rig.clocks[i].hw - h.expectedHw ((long long) i)));
    CHECK (worst <= 1.0, "worst clock error %.1f samples", worst);

    // tempo change: 120 -> 97 bpm; clocks keep following the song position
    const size_t before = h.rig.clocks.size();
    const double ppqNow = h.ppq;
    h.bpm = 97.0;
    h.tauAtPlay = h.tau;
    h.ppqAtPlay = ppqNow;
    h.runSamples ((long long) (h.sps() * 16), [&] { return dist (rng); });
    const long long firstStep = (long long) std::ceil (ppqNow * 4 - 1e-6);
    double worst2 = 0.0;
    for (size_t i = before; i < h.rig.clocks.size(); ++i)
    {
        const long long k = firstStep + (long long) (i - before);
        worst2 = std::max (worst2, std::abs (h.rig.clocks[i].hw - h.expectedHw (k)));
        CHECK (h.rig.clocks[i].index == (int) (k % 16), "index %d at step %lld", h.rig.clocks[i].index, k);
    }
    // the clocks in flight at the change were scheduled at the old tempo: allow those
    CHECK (worst2 <= 2.0, "worst clock error after tempo change %.1f samples", worst2);
}

static void testLanes()
{
    section ("MIDI lanes: advance, gate length, retrigger");
    Harness h;
    h.s.laneAdvanceMs = 3.0;
    h.init();
    h.runSamples (h.block * 4);
    const long long t0 = h.tau;
    h.notes.push_back ({ 100, 0, true });
    h.runBlock (h.block);
    h.runSamples (h.block * 10);
    h.notes.push_back ({ 10, 0, true });        // overlapping note: retrigger
    h.runBlock (h.block);
    const long long t1 = h.tau - h.block;
    h.runSamples (h.block * 10);
    h.notes.push_back ({ 0, 0, false });
    h.notes.push_back ({ 0, 0, false });
    h.runBlock (h.block);
    const long long t2 = h.tau - h.block;
    h.runSamples (h.block * 40);

    const long long d = h.eng.latencySamples() - 144;   // 3 ms early
    const auto& tr = h.laneTrace;
    auto at = [&] (long long i) { return i >= 0 && i < (long long) tr.size() ? tr[(size_t) i] : -1.0f; };
    CHECK (at (t0 + 100 + d - 1) == 0.0f && at (t0 + 100 + d) == 1.0f, "gate on edge");
    CHECK (at (t1 + 10 + d) == 0.0f && at (t1 + 10 + d + 47) == 0.0f && at (t1 + 10 + d + 48) == 1.0f, "retrigger gap");
    CHECK (at (t2 + d - 1) == 1.0f && at (t2 + d) == 0.0f, "gate off edge");
}

static void testOnsetDetector()
{
    section ("onset detector: sub-sample accurate on a noisy ramp");
    std::vector<float> x (4000, 0.0f);
    std::mt19937 rng (3);
    std::normal_distribution<float> n (0.0f, 0.002f);
    for (auto& v : x) v = n (rng);
    for (int i = 1500; i < 4000; ++i) x[(size_t) i] += std::min (1.0f, (i - 1500) / 48.0f) * 0.5f;
    double onset = 0.0;
    CHECK (Calibrator::findOnset (x.data(), (long long) x.size(), 1000, 960, 2000, onset), "not found");
    // 10 % of the 0.5 peak is reached 4.8 samples into the ramp
    CHECK (std::abs (onset - 504.8) < 1.0, "onset %.2f", onset);
    std::vector<float> quiet (4000, 0.0f);
    CHECK (! Calibrator::findOnset (quiet.data(), 4000, 1000, 960, 2000, onset), "found silence");
}

static int rhythmIndex (const char* name)
{
    const auto& lib = rhythmLibrary();
    for (size_t i = 0; i < lib.size(); ++i)
        if (lib[i].name == name)
            return (int) i + 1;
    std::printf ("  no rhythm called %s\n", name);
    return 0;
}

// The song positions (beats) a pattern should hit, from `from` to `to`, unswung, no ratchets.
static std::vector<double> expectedHits (const char* hits, int grid, double from, double to, double restartBeats = 0.0)
{
    std::vector<double> v;
    const int len = (int) std::string (hits).size();
    if (restartBeats <= 0.0)
    {
        for (long long r = 0; r < (long long) (to * grid) + 1; ++r)
        {
            const double p = (double) r / grid;
            if (p >= from - 1e-9 && p < to - 1e-9 && hits[r % len] != '.') v.push_back (p);
        }
        return v;
    }
    for (double m = 0.0; m < to; m += restartBeats)
        for (int j = 0; j < (int) std::ceil (restartBeats * grid - 1e-9); ++j)
        {
            const double p = m + (double) j / grid;
            if (p >= from - 1e-9 && p < to - 1e-9 && hits[j % len] != '.') v.push_back (p);
        }
    return v;
}

static bool sameHits (const std::vector<double>& got, const std::vector<double>& want, double tolBeats, const char* what, bool quiet = false)
{
    bool ok = got.size() == want.size();
    for (size_t i = 0; ok && i < got.size(); ++i)
        ok = std::abs (got[i] - want[i]) <= tolBeats;
    if (! ok && ! quiet)
    {
        std::printf ("  %s: got %zu hits, want %zu\n    got :", what, got.size(), want.size());
        for (size_t i = 0; i < std::min<size_t> (got.size(), 24); ++i) std::printf (" %.3f", got[i]);
        std::printf ("\n    want:");
        for (size_t i = 0; i < std::min<size_t> (want.size(), 24); ++i) std::printf (" %.3f", want[i]);
        std::printf ("\n");
    }
    return ok;
}

static void testRhythmOutput()
{
    section ("rhythm output (568 SHIFT IN 3)");
    const double tol = 1.5 / 24000.0;   // 1.5 samples at 120 bpm, in beats

    // Off: an exact copy of the clock, chase clocks and resyncs included.
    for (double from : { 0.0, 1.25 })
    {
        Harness h;
        h.s.resyncEachPattern = true;
        h.s.patternSteps = 16;
        h.init();
        h.runSamples (4800);
        h.play (from);
        h.runSamples ((long long) (h.sps() * 40));
        h.stopAndFlush();
        std::printf ("  off, start at beat %.2f: %zu clocks, %zu rhythm pulses\n", from, h.clockEdges.size(), h.rhythmEdges.size());
        CHECK (h.clockEdges.size() > 30 && h.clockEdges == h.rhythmEdges, "rhythm off is not a copy of the clock");
    }

    // A clave lands on the clock's 16ths, bar after bar.
    {
        Harness h;
        h.s.rhythm = rhythmIndex ("Son clave 3-2");
        h.init();
        h.runSamples (4800);
        h.play (0.0);
        h.runSamples ((long long) (h.sps() * 32 - 10));
        h.stopAndFlush();
        CHECK (sameHits (h.rhythmPpqs(), expectedHits ("x..x..x...x.x...", 4, 0.0, 8.0), tol, "son clave"), "son clave hits");
        for (auto e : h.rhythmEdges)
            CHECK (std::find (h.clockEdges.begin(), h.clockEdges.end(), e) != h.clockEdges.end(), "clave hit at %lld is not on a clock", e);
    }

    // A waltz in 3/4 (12 steps of 1/16), restarting each pattern: beats 2 and 3 of each bar.
    {
        Harness h;
        h.s.patternSteps = 12;
        h.s.rhythm = rhythmIndex ("Waltz (pah-pah)");
        h.init();
        h.runSamples (4800);
        h.play (0.0);
        h.runSamples ((long long) (h.sps() * 36 - 10));
        h.stopAndFlush();
        CHECK (sameHits (h.rhythmPpqs(), { 1, 2, 4, 5, 7, 8 }, tol, "waltz"), "waltz hits");
    }

    // A 13-step phase figure: restarted on every 16-step pattern, or left free-running.
    for (RhythmPhase ph : { RhythmPhase::RestartEachPattern, RhythmPhase::Free })
    {
        Harness h;
        h.s.patternSteps = 16;
        h.s.rhythm = rhythmIndex ("Phase 13");
        h.s.rhythmPhase = ph;
        h.init();
        h.runSamples (4800);
        h.play (0.0);
        h.runSamples ((long long) (h.sps() * 48 - 10));
        h.stopAndFlush();
        const bool restart = ph == RhythmPhase::RestartEachPattern;
        CHECK (sameHits (h.rhythmPpqs(), expectedHits ("xx.xxx.xx.xxx", 4, 0.0, 12.0, restart ? 4.0 : 0.0), tol,
                         restart ? "phase 13 restart" : "phase 13 free"), "phase 13 hits");
    }

    // Mid-pattern start: chased (hits from the start position) or waiting (hits from the
    // next pattern start); the rhythm never runs ahead of the sequence.
    for (ChaseMode cm : { ChaseMode::Burst, ChaseMode::WaitForPattern })
    {
        Harness h;
        h.s.chase = cm;
        h.s.rhythm = rhythmIndex ("8ths");
        h.init();
        h.runSamples (4800);
        h.play (1.25);
        h.runSamples ((long long) (h.sps() * 30));
        h.stopAndFlush();
        const double first = cm == ChaseMode::Burst ? 1.5 : 4.0;
        const auto got = h.rhythmPpqs();
        CHECK (! got.empty() && std::abs (got.front() - first) <= tol, "%s: first rhythm hit at %.3f, want %.3f",
               cm == ChaseMode::Burst ? "chase" : "wait", got.empty() ? -1.0 : got.front(), first);
    }

    // Ratchets: evenly spaced inside the cell, never closer than the chase interval.
    {
        Harness h;
        h.s.rhythm = rhythmIndex ("Ratchet on each beat");   // "2xxx"
        h.init();
        h.runSamples (4800);
        h.play (0.0);
        h.runSamples ((long long) (h.sps() * 16 - 10));
        h.stopAndFlush();
        const auto got = h.rhythmPpqs();
        std::vector<double> want;
        for (int b = 0; b < 4; ++b)
            for (double x : { 0.0, 0.125, 0.25, 0.5, 0.75 }) want.push_back (b + x);
        CHECK (sameHits (got, want, tol, "ratchet"), "ratchet hits");
    }
    {
        Harness h;
        h.bpm = 400.0;                                        // a 16th = 37.5 ms
        h.s.rhythm = rhythmIndex ("Ratchet turnaround");      // ends "2x34"
        h.init();
        h.runSamples (4800);
        h.play (0.0);
        h.runSamples ((long long) (h.sps() * 32));
        h.stopAndFlush();
        long long minGap = 1 << 30;
        for (size_t i = 1; i < h.rhythmEdges.size(); ++i) minGap = std::min (minGap, h.rhythmEdges[i] - h.rhythmEdges[i - 1]);
        std::printf ("  fast ratchets at 400 bpm: %zu pulses, closest %.1f ms\n", h.rhythmEdges.size(), minGap * 1000.0 / h.sr);
        CHECK (minGap >= (long long) (h.s.chaseIntervalMs * h.sr / 1000.0) - 1, "ratchets %lld samples apart", minGap);
        // per bar: 12 + 2 + 1 + 3 + (4 thinned to 3) = 21
        CHECK (h.rhythmEdges.size() == 42, "fast ratchet pulses %zu", h.rhythmEdges.size());
    }

    // Swing: the hits that land on clock steps move with the clock.
    {
        Harness h;
        h.s.swingPercent = 66.7;
        h.s.rhythm = rhythmIndex ("16ths");
        h.init();
        h.runSamples (4800);
        h.play (0.0);
        h.runSamples ((long long) (h.sps() * 16 - 10));
        h.stopAndFlush();
        CHECK (h.clockEdges.size() == 16 && h.clockEdges == h.rhythmEdges, "swung rhythm doesn't follow the swung clock");
    }

    // Mutation depends only on the song position: the same bars sound the same whether the
    // song is played from bar 1 or from bar 5, and the figure does change.
    {
        auto run = [] (double from, double to)
        {
            Harness h;
            h.s.rhythm = rhythmIndex ("Mutating 16ths");
            h.s.rhythmPhase = RhythmPhase::Free;
            h.init();
            h.runSamples (4800);
            h.play (from);
            h.runSamples ((long long) ((to - from) * 4 * h.sps() - 10));
            h.stopAndFlush();
            return h.rhythmPpqs();
        };
        const auto all = run (0.0, 32.0), late = run (16.0, 32.0);
        std::vector<double> tail;
        for (double p : all) if (p >= 16.0 - 1e-6) tail.push_back (p);
        CHECK (sameHits (late, tail, tol, "mutation from bar 5"), "mutation not deterministic");
        const auto base = expectedHits ("xx.xxx.xx.xxx.x.", 4, 0.0, 32.0);
        CHECK (! sameHits (all, base, tol, "", true), "mutating pattern never changed");
        std::vector<double> firstTwoBars;
        for (double p : all) if (p < 8.0 - 1e-6) firstTwoBars.push_back (p);
        CHECK (sameHits (firstTwoBars, expectedHits ("xx.xxx.xx.xxx.x.", 4, 0.0, 8.0), tol, "mutation bars 1-2"), "first two bars not the base figure");
    }

    // The library itself: every pattern has a sensible grid and only known symbols.
    for (const auto& p : rhythmLibrary())
    {
        bool ok = p.grid >= 1 && ! p.hits.empty() && ! p.name.empty() && ! p.group.empty();
        for (char ch : p.hits) ok = ok && (ch == 'x' || ch == '.' || (ch >= '2' && ch <= '4'));
        CHECK (ok, "bad pattern %s", p.name.c_str());
    }
    CHECK (euclid (3, 8) == "x..x..x." && euclid (5, 8) == "x.xx.xx." && euclid (7, 16) == "x..x.x.x..x.x.x."
           && euclid (4, 4) == "xxxx" && euclid (0, 5) == ".....",
           "euclid %s %s %s", euclid (3, 8).c_str(), euclid (5, 8).c_str(), euclid (7, 16).c_str());
    std::printf ("  library: %zu patterns\n", rhythmLibrary().size());
}

// Changing the rhythm, its phase or the clock resolution while playing picks up at the
// current song position: no silence, no burst of "missed" hits or clocks.
static void testChangesWhilePlaying()
{
    section ("rhythm and resolution changes while playing");
    const double tol = 1.5 / 24000.0;
    auto minGapMs = [] (const std::vector<long long>& e, double sr)
    {
        long long g = 1LL << 40;
        for (size_t i = 1; i < e.size(); ++i) g = std::min (g, e[i] - e[i - 1]);
        return g * 1000.0 / sr;
    };
    {
        Harness h;
        h.s.rhythm = rhythmIndex ("16ths");
        h.init();
        h.runSamples (4800);
        h.play (0.0);
        h.runSamples ((long long) (h.sps() * 16 * 2));                 // 2 bars of 16ths
        h.s.rhythm = rhythmIndex ("Quarters");
        h.eng.setSettings (h.s);
        h.runSamples ((long long) (h.sps() * 16 * 2));                 // 2 bars of quarters
        h.s.rhythm = rhythmIndex ("16ths");
        h.eng.setSettings (h.s);
        h.runSamples ((long long) (h.sps() * 16 * 2 - 10));            // 2 bars of 16ths again
        h.stopAndFlush();
        std::vector<double> quarters;
        for (double p : h.rhythmPpqs()) if (p >= 8.5 && p < 16.0 - 0.01) quarters.push_back (p);
        CHECK (sameHits (quarters, { 9, 10, 11, 12, 13, 14, 15 }, tol, "quarters after a switch"), "quarters after switching from 16ths");
        std::vector<double> back;
        for (double p : h.rhythmPpqs()) if (p >= 16.5 - 0.01) back.push_back (p);
        CHECK (back.size() == 30, "16ths after switching back: %zu hits (want 30), first %.3f last %.3f", back.size(),
               back.empty() ? -1.0 : back.front(), back.empty() ? -1.0 : back.back());
        const double g = minGapMs (h.rhythmEdges, h.sr);
        std::printf ("  16ths -> quarters -> 16ths: %zu hits, closest %.1f ms\n", h.rhythmEdges.size(), g);
        CHECK (g > 100.0, "burst of rhythm hits after a switch (closest %.1f ms)", g);
    }
    {
        Harness h;
        h.s.rhythm = rhythmIndex ("Phase 13");
        h.init();
        h.runSamples (4800);
        h.play (0.0);
        h.runSamples ((long long) (h.sps() * 20));
        h.s.rhythmPhase = RhythmPhase::Free;
        h.eng.setSettings (h.s);
        h.runSamples ((long long) (h.sps() * 20));
        h.stopAndFlush();
        CHECK (minGapMs (h.rhythmEdges, h.sr) > 100.0, "burst after a Rhythm Phase change");
    }
    {
        Harness h;
        h.init();
        h.runSamples (4800);
        h.play (0.0);
        h.runSamples ((long long) (h.sps() * 16));                     // 1 bar at 1/16
        h.s.stepsPerBeat = 2;                                          // -> 1/8
        h.eng.setSettings (h.s);
        h.runSamples ((long long) (h.sps() * 8));                      // 1 bar of 8ths (sps() is now an 8th)
        h.s.stepsPerBeat = 4;                                          // -> 1/16 again
        h.eng.setSettings (h.s);
        h.runSamples ((long long) (h.sps() * 16 - 10));
        h.stopAndFlush();
        const double g = minGapMs (h.clockEdges, h.sr);
        std::printf ("  1/16 -> 1/8 -> 1/16: %zu clocks, closest %.1f ms\n", h.clockEdges.size(), g);
        std::vector<double> got, want;
        for (auto e : h.clockEdges)
            got.push_back (((double) e - h.eng.latencySamples() - h.tauAtPlay) * h.bpm / 60.0 / h.sr);
        for (int i = 0; i < 16; ++i) want.push_back (i * 0.25);
        for (int i = 0; i < 8; ++i)  want.push_back (4.0 + i * 0.5);
        for (int i = 0; i < 16; ++i) want.push_back (8.0 + i * 0.25);
        CHECK (sameHits (got, want, tol, "clocks across resolution changes"), "clocks across resolution changes");
        CHECK (g > 100.0, "burst of clocks after a resolution change (closest %.1f ms)", g);
    }
}

static int grooveIndex (const char* name)
{
    const auto& lib = grooveLibrary();
    for (size_t i = 0; i < lib.size(); ++i)
        if (lib[i].name == name)
            return (int) i + 1;
    std::printf ("  no groove called %s\n", name);
    return 0;
}

static void testGrooveTemplates()
{
    section ("groove templates on the clock");
    const double tol = 1.5 / 24000.0;
    auto clockPpqs = [] (const Harness& h)
    {
        std::vector<double> v;
        for (auto e : h.clockEdges)
            v.push_back (h.ppqAtPlay + ((double) e - h.eng.latencySamples() - h.tauAtPlay) * h.bpm / 60.0 / h.sr);
        return v;
    };

    // Samba at 100 % and 50 %: each 16th moves by its offset; every beat stays put.
    for (double amount : { 1.0, 0.5 })
    {
        Harness h;
        h.s.groove = grooveIndex ("Samba");
        h.s.grooveAmount = amount;
        h.init();
        h.runSamples (4800);
        h.play (0.0);
        h.runSamples ((long long) (h.sps() * 32 - 10));
        h.stopAndFlush();
        const double off[] = { 0.0, 0.10, 0.06, -0.10 };
        std::vector<double> want;
        for (int k = 0; k < 32; ++k) want.push_back (k * 0.25 + amount * off[k % 4] * 0.25);
        CHECK (sameHits (clockPpqs (h), want, tol, "samba"), "samba clocks at amount %.1f", amount);
        CHECK (h.rig.clocks.size() == 32, "samba: the 568 got %zu clocks", h.rig.clocks.size());
        int wrong = 0;
        for (size_t i = 0; i < h.rig.clocks.size(); ++i) if (h.rig.clocks[i].index != (int) (i % 16)) ++wrong;
        CHECK (wrong == 0, "samba: %d steps out of order", wrong);
    }

    // Viennese waltz: quarter clock in 3/4 (3-step pattern), beat 2 early and beat 3 late.
    {
        Harness h;
        h.s.stepsPerBeat = 1;
        h.s.patternSteps = 3;
        h.s.groove = grooveIndex ("Viennese waltz");
        h.init();
        h.runSamples (4800);
        h.play (0.0);
        h.runSamples ((long long) (h.sps() * 6 - 10));
        h.stopAndFlush();
        CHECK (sameHits (clockPpqs (h), { 0.0, 0.90, 2.04, 3.0, 3.90, 5.04 }, tol, "viennese waltz"), "waltz clocks");
    }

    // Between grid positions the offset is interpolated: Notes inegales (8th grid) on a 1/16 clock.
    {
        Harness h;
        h.s.groove = grooveIndex ("Notes inegales");
        h.init();
        h.runSamples (4800);
        h.play (0.0);
        h.runSamples ((long long) (h.sps() * 8 - 10));
        h.stopAndFlush();
        std::vector<double> want;
        for (int k = 0; k < 8; ++k)
        {
            const double x = k * 0.5, f = x - std::floor (x);      // position on the 8th grid
            const int i = (int) std::floor (x);
            const double o0 = i % 2 ? 0.16 : 0.0, o1 = (i + 1) % 2 ? 0.16 : 0.0;
            want.push_back (k * 0.25 + (o0 + (o1 - o0) * f) * 0.5);
        }
        CHECK (sameHits (clockPpqs (h), want, tol, "inegales on 16ths"), "interpolated groove");
    }

    // The Rhythm output follows the groove; a chased start lands on the grooved step;
    // groove on top of heavy swing keeps every clock in order and over 10 ms apart.
    {
        Harness h;
        h.s.groove = grooveIndex ("MPC funk");
        h.s.rhythm = rhythmIndex ("16ths");
        h.init();
        h.runSamples (4800);
        h.play (0.0);
        h.runSamples ((long long) (h.sps() * 16 - 10));
        h.stopAndFlush();
        CHECK (h.clockEdges.size() == 16 && h.clockEdges == h.rhythmEdges, "rhythm doesn't follow the groove");
    }
    {
        Harness h;
        h.s.groove = grooveIndex ("Samba");
        h.init();
        h.runSamples (4800);
        h.play (1.30);                                   // after step 5's grid position
        h.runSamples ((long long) (h.sps() * 8));
        h.stopAndFlush();
        bool found = false;
        for (const auto& c : h.rig.clocks)
            if (std::abs (c.hw - h.expectedHwAt (1.5 + 0.06 * 0.25)) <= 1) { found = true; CHECK (c.index == 6, "played %d", c.index); }
        CHECK (found, "no clock on grooved step 6 after a chased start");
    }
    {
        Harness h;
        h.s.groove = grooveIndex ("MPC funk");
        h.s.grooveAmount = 1.5;
        h.s.swingPercent = 75.0;
        h.bpm = 140.0;
        h.init();
        h.runSamples (4800);
        h.play (0.0);
        h.runSamples ((long long) (h.sps() * 32));
        h.stopAndFlush();
        long long g = 1LL << 40;
        for (size_t i = 1; i < h.clockEdges.size(); ++i) g = std::min (g, h.clockEdges[i] - h.clockEdges[i - 1]);
        std::printf ("  MPC funk 150 %% + 75 %% swing at 140 bpm: closest clocks %.1f ms\n", g * 1000.0 / h.sr);
        CHECK (h.clockEdges.size() >= 32 && g > (long long) (0.010 * h.sr), "clocks %lld samples apart", g);
    }
    for (const auto& g : grooveLibrary())
        CHECK (! g.offsets.empty() && g.offsets[0] == 0.0 && g.grid >= 1, "groove %s must keep position 0", g.name.c_str());
    std::printf ("  library: %zu grooves\n", grooveLibrary().size());
}

int main()
{
    testOnsetDetector();
    testCalibrateAndStartOnGrid();
    testDriverErrorIsFound();
    testPitchSettle();
    testPitchMarginAdvice();
    testMidSongStart (ChaseMode::Burst);
    testMidSongStart (ChaseMode::WaitForPattern);
    testCycleLoop();
    testAcCoupledOutputs();
    testResetIsFirstStep();
    testResetNeedsExtraClock();
    testChaseIntervalVsSlowClockInput();
    testMoon568HomeStep();
    testSwing();
    testJitterFreeWithOddBlocksAndTempoChange();
    testLanes();
    testRhythmOutput();
    testChangesWhilePlaying();
    testGrooveTemplates();
    testMidiLatencyMeter();

    std::printf ("\n%d checks, %d failed\n", checks, failures);
    return failures == 0 ? 0 : 1;
}
