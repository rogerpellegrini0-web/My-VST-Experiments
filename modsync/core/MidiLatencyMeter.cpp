#include "MidiLatencyMeter.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace modsync
{

void MidiLatencyMeter::prepare (double sampleRate)
{
    if (state() == State::Armed || state() == State::Measuring)
        set (State::Aborted);
    sr = sampleRate > 0 ? sampleRate : 48000.0;
    span = std::clamp ((int) std::lround (0.25e-3 * sr), 2, kRing - 1);   // edge must rise within 0.25 ms
    holdoffSamples = (int) std::lround (0.02 * sr);                         // one edge per 20 ms at most
}

bool MidiLatencyMeter::arm (int notesToMeasure, double roundTripMs)
{
    if (state() == State::Armed || state() == State::Measuring || roundTripMs <= 0.0)
        return false;
    wanted = std::clamp (notesToMeasure, 4, kMaxNotes);
    roundTrip = roundTripMs;
    count.store (0);
    res = {};
    ring.fill (0.0f);
    ringPos = 0;
    holdoff = 0;
    wasPlaying = false;
    set (State::Armed);
    return true;
}

void MidiLatencyMeter::cancel()
{
    if (state() == State::Armed || state() == State::Measuring)
        set (State::Aborted);
}

void MidiLatencyMeter::process (const float* in, int numSamples, int64_t /*blockStart*/, const Transport& t, int latencySamples)
{
    const auto s = state();
    if (s != State::Armed && s != State::Measuring)
        return;

    if (! t.playing)
    {
        if (s == State::Measuring)
            set (count.load() >= 4 ? State::Captured : State::Aborted);   // stopped early
        wasPlaying = false;
        return;
    }

    const double bpm = t.bpm > 1.0 ? t.bpm : 120.0;
    const double dpps = bpm / 60.0 / sr;
    // Edges are placed where Cubase would record them: (latency + round trip) earlier.
    const double lookBack = (latencySamples + roundTrip * sr / 1000.0) * dpps;

    if (! wasPlaying || std::abs (t.ppq - expectedPpq) > 1e-3)
        validFromPpq = t.ppq + lookBack;      // after a start or a jump, wait until it is all after the jump
    wasPlaying = true;
    expectedPpq = t.ppq + numSamples * dpps;
    if (s == State::Armed)
        set (State::Measuring);

    for (int i = 0; i < numSamples; ++i)
    {
        const float x = in != nullptr ? in[i] : 0.0f;
        const float old = ring[(size_t) ((ringPos - span + kRing) % kRing)];
        ring[(size_t) ringPos] = x;

        if (holdoff > 0)
            --holdoff;
        else if (x - old > jumpThreshold)
        {
            // locate the halfway point of the rise inside the last `span` samples
            const float mid = old + 0.5f * (x - old);
            double edge = (double) i;
            for (int k = span - 1; k >= 0; --k)
            {
                const float a = ring[(size_t) ((ringPos - k - 1 + kRing) % kRing)];
                const float b = ring[(size_t) ((ringPos - k + kRing) % kRing)];
                if (a < mid && b >= mid)
                {
                    edge = (double) (i - k - 1) + (mid - a) / std::max (1e-9f, b - a);
                    break;
                }
            }
            holdoff = holdoffSamples;

            const double ppqAtEdge = t.ppq + edge * dpps;
            if (ppqAtEdge >= validFromPpq)
            {
                const double recorded = ppqAtEdge - lookBack;
                const double beat = std::round (recorded);
                const int n = count.load();
                if (n < wanted)
                {
                    late[(size_t) n] = (recorded - beat) * 60000.0 / bpm;
                    count.store (n + 1);
                }
                if (n + 1 >= wanted)
                {
                    set (State::Captured);
                    ringPos = (ringPos + 1) % kRing;
                    return;
                }
            }
        }
        ringPos = (ringPos + 1) % kRing;
    }
}

void MidiLatencyMeter::finish()
{
    if (state() == State::Measuring && count.load() >= 4)
        set (State::Captured);
    if (state() != State::Captured)
        return;

    const int n = count.load();
    std::vector<double> v (late.begin(), late.begin() + n);
    MidiMeasureResult r;
    r.lateness = makeStat (v);
    r.roundTripMs = roundTrip;
    r.valid = n >= 4;
    r.suggestedTrackDelayMs = -r.lateness.median;
    r.jitterMs = r.lateness.max - r.lateness.min;
    double mean = 0.0, var = 0.0;
    for (double x : v) mean += x;
    mean /= n;
    for (double x : v) var += (x - mean) * (x - mean);
    r.stdDevMs = std::sqrt (var / n);
    res = r;
    set (State::Done);
}

} // namespace modsync
