#include "Calibrator.h"

#include <algorithm>
#include <cmath>

namespace modsync
{

Stat makeStat (std::vector<double> v)
{
    Stat s;
    s.count = (int) v.size();
    if (v.empty())
        return s;
    std::sort (v.begin(), v.end());
    const size_t n = v.size();
    s.median = n % 2 ? v[n / 2] : 0.5 * (v[n / 2 - 1] + v[n / 2]);
    s.min = v.front();
    s.max = v.back();
    return s;
}

void Calibrator::prepare (double sampleRate, double maxSeconds)
{
    if (state() == State::Running)
        set (State::Aborted);
    sr = sampleRate > 0 ? sampleRate : 48000.0;
    capacity = (int64_t) std::ceil (maxSeconds * sr);
    for (auto& c : capture)
        c.assign ((size_t) capacity, 0.0f);
    emitted.assign (256, 0);
}

bool Calibrator::start (const CalibrationConfig& c)
{
    if (state() == State::Running || capacity == 0)
        return false;
    cfg = c;
    cfg.numPulses = std::clamp (cfg.numPulses, 1, (int) emitted.size());
    const double seconds = (cfg.prerollMs + cfg.numPulses * cfg.intervalMs + cfg.windowMs) / 1000.0;
    total = (int64_t) std::ceil (seconds * sr);
    if (total > capacity)
        return false;
    res = {};
    begun = false;
    recorded = 0;
    nextPulse = 0;
    sent.store (0);
    for (auto& ch : capture)
        std::fill (ch.begin(), ch.end(), 0.0f);
    set (State::Running);
    return true;
}

void Calibrator::cancel()
{
    if (state() == State::Running || state() == State::Captured)
        set (State::Aborted);
}

double Calibrator::progress() const noexcept
{
    return total > 0 ? std::clamp ((double) sent.load() / std::max (1, cfg.numPulses), 0.0, 1.0) : 0.0;
}

void Calibrator::processBlock (SyncEngine& engine, const float* const* in, int numInputs,
                               int numSamples, bool transportPlaying)
{
    if (state() != State::Running)
        return;
    if (transportPlaying)
    {
        set (State::Aborted);   // the transport needs the outputs; measure while stopped
        return;
    }

    const int64_t blockStart = engine.outputTime();
    if (! begun)
    {
        begun = true;
        recStart = blockStart;
    }

    // Pulses due in this block go out with no delay, so we know exactly when they left.
    const int64_t pre = (int64_t) std::llround (cfg.prerollMs * sr / 1000.0);
    const double interval = cfg.intervalMs * sr / 1000.0;
    while (nextPulse < cfg.numPulses)
    {
        const int64_t due = recStart + pre + (int64_t) std::llround (nextPulse * interval);
        if (due >= blockStart + numSamples)
            break;
        emitted[(size_t) nextPulse] = engine.emitTestPulse (cfg.pulseOutput, (int) std::max<int64_t> (0, due - blockStart), cfg.pulseMs);
        ++nextPulse;
        sent.store (nextPulse);
    }

    // Record the returns. The input sample at position i of this block arrived together
    // with output sample i, so both share the same absolute time.
    for (int i = 0; i < numSamples && recorded < total; ++i, ++recorded)
        for (int c = 0; c < kNumInputs; ++c)
            capture[c][(size_t) recorded] = (c < numInputs && in[c] != nullptr) ? in[c][i] : 0.0f;

    if (recorded >= total)
        set (State::Captured);
}

// ---------------------------------------------------------------------------------------
bool Calibrator::findOnset (const float* x, int64_t length, int64_t at, int pre, int window, double& onset)
{
    const int64_t p0 = std::max<int64_t> (0, at - pre);
    const int64_t end = std::min<int64_t> (length, at + window);
    if (at <= p0 || end <= at)
        return false;

    double base = 0.0;
    for (int64_t i = p0; i < at; ++i)
        base += x[i];
    base /= (double) (at - p0);

    double noise = 0.0, peak = 0.0;
    for (int64_t i = p0; i < at; ++i)
        noise = std::max (noise, std::abs (x[i] - base));
    for (int64_t i = at; i < end; ++i)
        peak = std::max (peak, std::abs (x[i] - base));

    if (peak < 0.005 || peak < 4.0 * noise)
        return false;

    const double thr = std::max (0.1 * peak, 2.0 * noise);
    double prev = std::abs (x[at] - base);
    if (prev > thr)
    {
        onset = 0.0;
        return true;
    }
    for (int64_t i = at + 1; i < end; ++i)
    {
        const double d = std::abs (x[i] - base);
        if (d > thr)
        {
            const double frac = (thr - prev) / std::max (1e-12, d - prev);
            onset = (double) (i - 1 - at) + std::clamp (frac, 0.0, 1.0);
            return true;
        }
        prev = d;
    }
    return false;
}

bool Calibrator::findSettle (const float* x, int64_t length, int64_t at, int pre, int window,
                             double& changeStart, double& settled)
{
    const int64_t p0 = std::max<int64_t> (0, at - pre);
    const int64_t end = std::min<int64_t> (length, at + window);
    const int64_t tail = at + (int64_t) (0.8 * (end - at));
    if (at <= p0 || end - tail < 4)
        return false;

    double base = 0.0, fin = 0.0;
    for (int64_t i = p0; i < at; ++i) base += x[i];
    for (int64_t i = tail; i < end; ++i) fin += x[i];
    base /= (double) (at - p0);
    fin  /= (double) (end - tail);

    const double step = std::abs (fin - base);
    if (step < 0.003)
        return false;   // the CV did not move on this step

    double noise = 0.0;
    for (int64_t i = p0; i < at; ++i)
        noise = std::max (noise, std::abs (x[i] - base));
    if (noise > 0.25 * step)
        return false;

    int64_t s = -1;
    for (int64_t i = at; i < tail; ++i)
        if (std::abs (x[i] - base) > 0.05 * step) { s = i; break; }
    if (s < 0)
        return false;

    int64_t last = s;
    for (int64_t i = s; i < tail; ++i)
        if (std::abs (x[i] - fin) > 0.02 * step)
            last = i;

    changeStart = (double) (s - at);
    settled = (double) (last + 1 - at);
    return true;
}

void Calibrator::analyse()
{
    if (state() != State::Captured)
        return;

    const int pre = (int) std::llround (std::min (20.0, cfg.prerollMs) * sr / 1000.0);
    const int win = (int) std::llround (cfg.windowMs * sr / 1000.0);
    const double toMs = 1000.0 / sr;
    const int n = sent.load();

    std::vector<double> ref, voice, cvS, cvSettle, gate, margin;
    for (int k = 0; k < n; ++k)
    {
        const int64_t at = emitted[(size_t) k] - recStart;
        double o = 0.0, cs = 0.0, ce = 0.0, g = 0.0;
        if (findOnset (capture[kInRef].data(), recorded, at, pre, win, o))   ref.push_back (o * toMs);
        if (findOnset (capture[kInVoice].data(), recorded, at, pre, win, o)) voice.push_back (o * toMs);
        const bool hasCv   = findSettle (capture[kInCv].data(), recorded, at, pre, win, cs, ce);
        const bool hasGate = findOnset (capture[kInGate].data(), recorded, at, pre, win, g);
        if (hasCv)   { cvS.push_back (cs * toMs); cvSettle.push_back (ce * toMs); }
        if (hasGate) gate.push_back (g * toMs);
        if (hasCv && hasGate) margin.push_back ((g - ce) * toMs);
    }

    CalibrationResult r;
    r.pulsesSent = n;
    r.ref      = makeStat (ref);
    r.voice    = makeStat (voice);
    r.cvStart  = makeStat (cvS);
    r.cvSettle = makeStat (cvSettle);
    r.gate     = makeStat (gate);
    r.margin   = makeStat (margin);

    const bool hasRef   = r.ref.count >= 3;
    const bool hasVoice = r.voice.count >= 3;
    const bool reported = cfg.reportedRoundTripMs > 0.0;

    if (hasRef && reported)
    {
        r.driverErrorKnown = true;
        r.driverErrorMs = r.ref.median - cfg.reportedRoundTripMs;
    }
    if (hasVoice && hasRef)
    {
        r.moduleDelayMs = r.voice.median - r.ref.median;
        r.suggestedAdvanceMs = r.moduleDelayMs + (r.driverErrorKnown ? r.driverErrorMs : 0.0);
        r.advanceValid = true;
    }
    else if (hasVoice && reported)
    {
        r.suggestedAdvanceMs = r.voice.median - cfg.reportedRoundTripMs;
        r.advanceValid = true;
    }

    if (r.margin.count >= 2)
    {
        r.marginValid = true;
        r.suggestedExtraGateDelayMs = std::max (0.0, cfg.targetMarginMs - r.margin.min);
    }

    res = r;
    set (State::Done);
}

} // namespace modsync
