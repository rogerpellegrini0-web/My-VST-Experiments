#pragma once

// A behavioural model of the rig, for the tests:
//   host (Cubase-style delay compensation) -> interface out (latency O)
//   -> 568 (4 trigger rows) -> row 1 shifts the Q960, rows 2..4 -> 511AC -> voices
//   -> interface in (latency I) -> back to the plugin's return inputs.
// It models the problem the plugin has to solve: the Q960's CV takes a few ms to settle
// after a shift, while the 568's gates are instant.

#include <array>
#include <cmath>
#include <deque>
#include <vector>

namespace sim
{

struct DelayLine
{
    std::vector<float> buf;
    size_t pos = 0;
    explicit DelayLine (int n = 0) : buf ((size_t) std::max (1, n), 0.0f) {}
    float process (float x)
    {
        const float y = buf[pos];
        buf[pos] = x;
        pos = (pos + 1) % buf.size();
        return y;
    }
};

struct Rig
{
    // ---- configuration ----
    double sr = 48000.0;
    int    outLatency = 300;          // samples, interface output (DAC + driver)
    int    inLatency  = 260;          // samples, interface input
    bool   resetIsFirstStep = false;  // 568 start behaviour
    bool   extraClockAfterReset = false;  // first clock after a reset is silent
    bool   resetParksOnStep1 = false;     // the real Moon 568: reset puts it ON step 1, silently,
                                          // and the next clock goes to step 2
    double minClockIntervalMs = 0.0;      // clocks closer than this to the last one are missed
                                          // (the real 568 misses 2 ms chase clocks, follows 5 ms)
    int    respond568 = 20;           // samples from clock edge to row gates
    int    patternLen = 16;
    double gateMs = 40.0;             // 568 row gate length
    std::array<std::array<bool, 32>, 4> rows {};   // row 0 = Q960 shift row
    int    q960Stages = 8;
    double q960ShiftDelayMs = 0.3;
    double q960SlewMs = 1.5;          // CV time constant: settles (2 %) in about 4 x this
    std::array<float, 8> stageCv { 0.10f, 0.30f, 0.15f, 0.45f, 0.25f, 0.05f, 0.35f, 0.20f };
    double gateDelayMs = 1.0;         // 511AC
    double attackMs = 1.0;            // voice envelope attack
    double inputHighpassHz = 0.0;     // > 0: the interface inputs are AC-coupled
    double inputHighpass2Hz = 0.0;    // > 0: a second high-pass stage (e.g. the ADC's DC filter)
    // Pitch return: an oscillator that follows Q960 row 1, tuned high, straight to the input.
    double vcoBaseHz = 1600.0;        // pitch at cv = 0.25
    double vcoOctavesPerUnit = 4.0;   // cv units -> octaves (1200 cents * 4 per unit)
    bool   vcoSaw = false;            // sine (default) or rising sawtooth
    double vcoLevel = 0.5;
    double inputNoise = 0.0;          // RMS noise added at the inputs
    double outputHighpassHz = 0.0;    // > 0: the interface outputs are AC-coupled
    float  triggerThreshold = 0.3f;   // 568 / Q960 input threshold (full scale = 1)

    // ---- observable history (hardware time = sample index at the modular) ----
    struct Clocked { long long hw; int index; };
    std::vector<Clocked> clocks;      // every step the 568 played
    std::vector<long long> resets;
    std::vector<long long> voiceGateOn[3];
    std::vector<int> stageAtGate[3];  // Q960 stage when the delayed gate opened

    // ---- state ----
    long long hw = 0;
    long long lastAcceptedClock = -1000000;
    int index = -1;
    bool lastClock = false, lastReset = false, lastShift = false;
    bool resetHigh = false;
    std::array<long long, 4> rowGateEnd {};
    std::deque<std::pair<long long, int>> pendingSteps;    // (time, index) after 568 response
    std::deque<long long> pendingShifts;
    static constexpr int kStop = 8;   // Q960 stage 9
    int stage = 0;
    double cv = 0.1;
    std::array<std::deque<std::pair<long long, bool>>, 3> gateQueue;
    std::array<bool, 3> lastRowGate {}, voiceGate {};
    std::array<double, 3> env {};
    double phase = 0.0, vcoPhase = 0.0;
    DelayLine outD[4], inD[4];
    std::array<double, 4> hpX {}, hpY {}, ohX {}, ohY {}, h2X {}, h2Y {};
    unsigned noiseSeed = 12345;
    double noise()
    {
        // cheap Gaussian-ish noise: sum of 4 uniforms
        double acc = 0.0;
        for (int k = 0; k < 4; ++k) { noiseSeed = noiseSeed * 1664525u + 1013904223u; acc += (noiseSeed >> 8) / 16777216.0 - 0.5; }
        return acc * 1.732;
    }

    float outputCoupling (int i, float x)
    {
        if (outputHighpassHz <= 0.0) return x;
        const double a = 1.0 / (1.0 + 2.0 * 3.14159265358979 * outputHighpassHz / sr);
        ohY[(size_t) i] = a * (ohY[(size_t) i] + x - ohX[(size_t) i]);
        ohX[(size_t) i] = x;
        return (float) ohY[(size_t) i];
    }

    void init()
    {
        for (auto& d : outD) d = DelayLine (outLatency);
        for (auto& d : inD)  d = DelayLine (inLatency);
        cv = stageCv[(size_t) stage];
    }

    int ms (double m) const { return (int) std::lround (m * sr / 1000.0); }

    // One sample. outs: the plugin's outputs [clock, reset, run, bar]. returns: [ref, voice, cv, gate].
    void tick (const float* outs, float* returns)
    {
        const float clockIn = outputCoupling (0, outD[0].process (outs[0]));
        const float resetIn = outputCoupling (1, outD[1].process (outs[1]));

        // 568 ------------------------------------------------------------------------
        const bool c = clockIn > triggerThreshold, r = resetIn > triggerThreshold;
        if (r && ! lastReset)
        {
            resets.push_back (hw);
            if (resetIsFirstStep)
            {
                index = 0;
                pendingSteps.push_back ({ hw + respond568, 0 });
            }
            else
                index = resetParksOnStep1 ? 0 : extraClockAfterReset ? -2 : -1;
            // Reset is multed to the Q960's stage 9 (Stop) trigger input: rows at 0 V,
            // and the next shift goes to stage 1.
            stage = kStop;
        }
        resetHigh = r;
        if (c && ! lastClock && ! resetHigh && hw - lastAcceptedClock >= ms (minClockIntervalMs))
        {
            lastAcceptedClock = hw;
            index = index < 0 ? index + 1 : (index + 1) % patternLen;
            if (index >= 0)
                pendingSteps.push_back ({ hw + respond568, index });
        }
        lastClock = c;
        lastReset = r;

        while (! pendingSteps.empty() && pendingSteps.front().first <= hw)
        {
            const int idx = pendingSteps.front().second;
            pendingSteps.pop_front();
            clocks.push_back ({ hw, idx });
            for (int row = 0; row < 4; ++row)
                if (rows[(size_t) row][(size_t) idx])
                    rowGateEnd[(size_t) row] = hw + ms (gateMs);
        }
        std::array<bool, 4> rowGate {};
        for (int row = 0; row < 4; ++row)
            rowGate[(size_t) row] = hw < rowGateEnd[(size_t) row];

        // Q960 -----------------------------------------------------------------------
        if (rowGate[0] && ! lastShift)
            pendingShifts.push_back (hw + ms (q960ShiftDelayMs));
        lastShift = rowGate[0];
        while (! pendingShifts.empty() && pendingShifts.front() <= hw)
        {
            pendingShifts.pop_front();
            stage = stage == kStop ? 0 : (stage + 1) % q960Stages;
        }
        const double a = 1.0 - std::exp (-1.0 / (q960SlewMs * sr / 1000.0));
        const double target = stage == kStop ? 0.0 : stageCv[(size_t) stage];
        cv += a * (target - cv);

        // 511AC + voices -------------------------------------------------------------
        float voice = 0.0f;
        const double atk = 1.0 / std::max (1.0, attackMs * sr / 1000.0);
        for (int v = 0; v < 3; ++v)
        {
            const bool g = rowGate[(size_t) v + 1];
            if (g != lastRowGate[(size_t) v])
                gateQueue[(size_t) v].push_back ({ hw + ms (gateDelayMs), g });
            lastRowGate[(size_t) v] = g;
            while (! gateQueue[(size_t) v].empty() && gateQueue[(size_t) v].front().first <= hw)
            {
                const bool on = gateQueue[(size_t) v].front().second;
                gateQueue[(size_t) v].pop_front();
                if (on && ! voiceGate[(size_t) v])
                {
                    voiceGateOn[v].push_back (hw);
                    stageAtGate[v].push_back (stage);
                }
                voiceGate[(size_t) v] = on;
            }
            env[(size_t) v] = voiceGate[(size_t) v] ? std::min (1.0, env[(size_t) v] + atk)
                                                    : env[(size_t) v] * 0.995;
            voice += (float) env[(size_t) v];
        }
        const double f = 110.0 * std::pow (2.0, cv * 10.0);   // 1 V/oct, cv in tens of volts
        phase += f / sr;
        phase -= std::floor (phase);
        voice *= (float) (0.3 * std::sin (2.0 * 3.14159265358979 * phase));

        const double vf = vcoBaseHz * std::pow (2.0, (cv - 0.25) * vcoOctavesPerUnit);
        vcoPhase += vf / sr;
        vcoPhase -= std::floor (vcoPhase);
        const double vco = vcoLevel * (vcoSaw ? 2.0 * vcoPhase - 1.0 : std::sin (2.0 * 3.14159265358979 * vcoPhase));
        const float back[4] = { clockIn, voice, (float) vco, voiceGate[0] ? 1.0f : 0.0f };
        for (int i = 0; i < 4; ++i)
        {
            double v = back[i];
            if (inputHighpassHz > 0.0)
            {
                const double a = 1.0 / (1.0 + 2.0 * 3.14159265358979 * inputHighpassHz / sr);
                hpY[(size_t) i] = a * (hpY[(size_t) i] + v - hpX[(size_t) i]);
                hpX[(size_t) i] = v;
                v = hpY[(size_t) i];
            }
            if (inputHighpass2Hz > 0.0)
            {
                const double a = 1.0 / (1.0 + 2.0 * 3.14159265358979 * inputHighpass2Hz / sr);
                h2Y[(size_t) i] = a * (h2Y[(size_t) i] + v - h2X[(size_t) i]);
                h2X[(size_t) i] = v;
                v = h2Y[(size_t) i];
            }
            if (inputNoise > 0.0)
                v += inputNoise * noise();
            returns[i] = inD[i].process ((float) v);
        }
        ++hw;
    }
};

} // namespace sim
