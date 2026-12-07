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
    auto pct = [&] (double q) { return v[(size_t) std::lround (q * (double) (n - 1))]; };
    s.p10 = pct (0.1);
    s.p90 = pct (0.9);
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

bool Calibrator::findEdge (const float* x, int64_t length, int64_t at, int pre, int window, int span, double& edge)
{
    const int64_t p0 = std::max<int64_t> (span, at - pre);
    const int64_t end = std::min<int64_t> (length, at + window);
    if (at <= p0 || end <= at)
        return false;
    auto jump = [&] (int64_t i) { return (double) x[i] - (double) x[i - span]; };

    double noise = 0.0, peak = 0.0;
    for (int64_t i = p0; i < at; ++i) noise = std::max (noise, std::abs (jump (i)));
    for (int64_t i = at; i < end; ++i) peak = std::max (peak, jump (i));
    if (peak < 0.05 || peak < 4.0 * noise)
        return false;

    for (int64_t i = at; i < end; ++i)
        if (jump (i) > 0.5 * peak)
        {
            // the edge is where the signal crosses halfway between before and after
            const double lo = x[i - span], hi = lo + peak, mid = 0.5 * (lo + hi);
            int64_t j = i - span + 1;
            while (j < i && x[j] < mid) ++j;
            const double prev = x[j - 1], cur = x[j];
            const double frac = cur > prev ? std::clamp ((mid - prev) / (cur - prev), 0.0, 1.0) : 0.0;
            edge = (double) (j - 1 - at) + frac;
            return true;
        }
    return false;
}

// ---------------------------------------------------------------------------------------
// Pitch measurement.
//
// Return B left carries the audio of an oscillator that follows the Q960 row (tuned high,
// not through a VCA). Its pitch is measured once per cycle from rising zero crossings.
// Audio passes AC coupling untouched, so the interface's DC blocking no longer matters,
// and the result is in cents: what you actually hear.

void Calibrator::trackPitch (const float* x, int64_t length, double sampleRate, std::vector<PitchPoint>& out)
{
    out.clear();
    if (length < 16)
        return;

    // Remove DC / slow movement (one-pole high-pass at 30 Hz), measure the level.
    std::vector<float> y ((size_t) length);
    const double a = 1.0 / (1.0 + 2.0 * 3.14159265358979 * 30.0 / sampleRate);
    double px = x[0], py = 0.0, sumSq = 0.0;
    for (int64_t i = 0; i < length; ++i)
    {
        py = a * (py + x[i] - px);
        px = x[i];
        y[(size_t) i] = (float) py;
        sumSq += py * py;
    }
    const double rms = std::sqrt (sumSq / (double) length);
    if (rms < 1e-4)
        return;   // nothing patched
    const double hyst = 0.1 * rms;

    // Rising zero crossings, with hysteresis against noise.
    bool armed = false;
    double lastCross = -1.0;
    const double minPeriod = sampleRate / 8000.0, maxPeriod = sampleRate / 40.0;
    for (int64_t i = 1; i < length; ++i)
    {
        const double v0 = y[(size_t) (i - 1)], v1 = y[(size_t) i];
        if (v1 < -hyst)
            armed = true;
        if (armed && v0 < 0.0 && v1 >= 0.0)
        {
            const double cross = (double) (i - 1) + v0 / (v0 - v1);
            armed = false;
            if (lastCross >= 0.0)
            {
                const double period = cross - lastCross;
                if (period >= minPeriod && period <= maxPeriod)
                    out.push_back ({ 0.5 * (cross + lastCross), 1200.0 * std::log2 (sampleRate / period) });
            }
            lastCross = cross;
        }
    }
}

namespace
{
    double medianOf (std::vector<double> v)
    {
        if (v.empty()) return 0.0;
        std::nth_element (v.begin(), v.begin() + (long) v.size() / 2, v.end());
        return v[v.size() / 2];
    }

    // Pitch at time t, linearly interpolated between cycle measurements.
    double pitchAt (const std::vector<Calibrator::PitchPoint>& p, size_t lo, size_t hi, double t)
    {
        if (lo >= hi) return 0.0;
        if (t <= p[lo].t) return p[lo].cents;
        if (t >= p[hi - 1].t) return p[hi - 1].cents;
        size_t k = lo;
        while (k + 1 < hi && p[k + 1].t < t) ++k;
        const double f = (t - p[k].t) / std::max (1e-9, p[k + 1].t - p[k].t);
        return p[k].cents + f * (p[k + 1].cents - p[k].cents);
    }
}

bool Calibrator::analysePitchStep (const std::vector<PitchPoint>& track, int64_t at, int pre, int window,
                                   double sampleRate, double coarseCents, double fineCents, double gateAt,
                                   int curveStepSamples, PitchStep& out)
{
    const double ms = sampleRate / 1000.0;
    const double from = (double) (at - pre), to = (double) (at + window);
    size_t lo = 0;
    while (lo < track.size() && track[lo].t < from) ++lo;
    size_t hi = lo;
    while (hi < track.size() && track[hi].t < to) ++hi;
    if (hi - lo < 20)
        return false;   // no usable oscillator signal

    // 1. the transition: where the pitch changes fastest
    double tc = -1.0, best = 0.0;
    for (double t = (double) at + ms; t < to - 45.0 * ms; t += 0.25 * ms)
    {
        const double d = std::abs (pitchAt (track, lo, hi, t + ms) - pitchAt (track, lo, hi, t - ms));
        if (d > best) { best = d; tc = t; }
    }
    if (tc < 0.0)
        return false;

    // 2. the old and the new pitch (medians, robust against the odd bad cycle)
    std::vector<double> b, a;
    for (size_t k = lo; k < hi; ++k)
    {
        if (track[k].t >= tc - 15.0 * ms && track[k].t < tc - 3.0 * ms) b.push_back (track[k].cents);
        if (track[k].t >= tc + 25.0 * ms && track[k].t < tc + 45.0 * ms) a.push_back (track[k].cents);
    }
    if (b.size() < 3 || a.size() < 3)
        return false;
    const double before = medianOf (b), after = medianOf (a);
    const double step = after - before;

    // cycle-to-cycle wobble of the steady pitch (90th percentile, so one bad cycle can't
    // widen the tolerances)
    std::vector<double> dev;
    for (double v : b) dev.push_back (std::abs (v - before));
    for (double v : a) dev.push_back (std::abs (v - after));
    std::sort (dev.begin(), dev.end());
    const double noise = dev[(size_t) std::lround (0.9 * (double) (dev.size() - 1))];
    if (std::abs (step) < 15.0 || noise > 0.25 * std::abs (step))
        return false;   // the pitch did not move on this step (or the signal is too unsteady)

    // 3. start, and the last cycle still outside each tolerance
    const double startTol = std::max (0.05 * std::abs (step), 1.5 * noise);
    double start = tc;
    size_t ks = lo;
    for (size_t k = lo; k < hi; ++k)
        if (track[k].t >= tc - 5.0 * ms && std::abs (track[k].cents - before) > startTol) { start = track[k].t; ks = k; break; }

    auto settleTime = [&] (double tol) -> double
    {
        size_t last = ks;
        bool any = false;
        for (size_t k = ks; k < hi && track[k].t < tc + 25.0 * ms; ++k)
            if (std::abs (track[k].cents - after) > tol) { last = k; any = true; }
        if (! any || last + 1 >= hi)
            return start;
        // interpolate between the last cycle outside the tolerance and the next one
        const double d0 = std::abs (track[last].cents - after), d1 = std::abs (track[last + 1].cents - after);
        const double f = d0 > d1 ? (d0 - tol) / (d0 - d1) : 1.0;
        return track[last].t + std::clamp (f, 0.0, 1.0) * (track[last + 1].t - track[last].t);
    };

    out.stepCents = step;
    out.noiseCents = noise;
    out.start = (start - (double) at);
    out.coarse = (settleTime (std::max (coarseCents, 1.5 * noise)) - (double) at);
    out.fine = (settleTime (std::max (fineCents, 1.5 * noise)) - (double) at);
    out.errorAtGate = gateAt >= 0.0 ? std::abs (pitchAt (track, lo, hi, (double) at + gateAt) - after) : -1.0;

    // 4. the curve for the graph: cents from the new pitch, approaching from below
    out.curve.clear();
    const double sign = step > 0.0 ? 1.0 : -1.0;
    for (int64_t i = at; i < at + window; i += std::max (1, curveStepSamples))
        out.curve.push_back ((float) ((pitchAt (track, lo, hi, (double) i) - after) * sign));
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

    std::vector<double> ref, voice, gate, pStart, pCoarse, pFine, mCoarse, mFine, errGate;
    std::vector<std::vector<float>> curves;

    std::vector<PitchPoint> track;
    trackPitch (capture[kInPitch].data(), recorded, sr, track);
    const int curveStep = std::max (1, (int) std::llround (0.25e-3 * sr));
    const int span = std::max (2, (int) std::llround (0.25e-3 * sr));

    for (int k = 0; k < n; ++k)
    {
        const int64_t at = emitted[(size_t) k] - recStart;
        double o = 0.0, g = 0.0;
        if (findOnset (capture[kInRef].data(), recorded, at, pre, win, o))   ref.push_back (o * toMs);
        if (findOnset (capture[kInVoice].data(), recorded, at, pre, win, o)) voice.push_back (o * toMs);
        const bool hasGate = findEdge (capture[kInGate].data(), recorded, at, pre, win, span, g);
        if (hasGate) gate.push_back (g * toMs);

        PitchStep ps;
        if (analysePitchStep (track, at, pre, win, sr, cfg.coarseCents, cfg.fineCents, hasGate ? g : -1.0, curveStep, ps))
        {
            pStart.push_back (ps.start * toMs);
            pCoarse.push_back (ps.coarse * toMs);
            pFine.push_back (ps.fine * toMs);
            curves.push_back (std::move (ps.curve));
            if (hasGate)
            {
                mCoarse.push_back ((g - ps.coarse) * toMs);
                mFine.push_back ((g - ps.fine) * toMs);
                errGate.push_back (ps.errorAtGate);
            }
        }
    }

    CalibrationResult r;
    r.pulsesSent = n;
    r.ref         = makeStat (ref);
    r.voice       = makeStat (voice);
    r.gate        = makeStat (gate);
    r.pitchStart  = makeStat (pStart);
    r.pitchCoarse = makeStat (pCoarse);
    r.pitchFine   = makeStat (pFine);
    r.marginCoarse = makeStat (mCoarse);
    r.marginFine   = makeStat (mFine);
    r.errorAtGate  = makeStat (errGate);
    r.pitchCurves  = std::move (curves);
    r.curveStepMs  = 1000.0 * curveStep / sr;
    r.coarseCents  = cfg.coarseCents;
    r.fineCents    = cfg.fineCents;
    r.pitchSignal  = track.size() > 100;
    r.pitchStepsMeasured = (int) pFine.size();
    if (! track.empty())
    {
        std::vector<double> cents;
        for (const auto& p : track) cents.push_back (p.cents);
        std::sort (cents.begin(), cents.end());
        auto hz = [] (double c) { return std::pow (2.0, c / 1200.0); };
        r.pitchLowHz  = hz (cents[(size_t) std::lround (0.05 * (double) (cents.size() - 1))]);
        r.pitchHighHz = hz (cents[(size_t) std::lround (0.95 * (double) (cents.size() - 1))]);
    }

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

    if (r.marginFine.count >= 2)
    {
        r.marginValid = true;
        r.suggestedExtraGateDelayCoarseMs = std::max (0.0, cfg.targetMarginMs - r.marginCoarse.min);
        r.suggestedExtraGateDelayFineMs   = std::max (0.0, cfg.targetMarginMs - r.marginFine.min);

        // What matters is how far off each note is when its gate opens. A note that settles
        // just outside the fine tolerance (or wobbles around it) can have a very late
        // "within 5 cents" time and so a huge negative margin while being, say, 6 cents
        // off at the gate: inaudible. Don't ask for more delay in that case.
        r.inTuneAtGate = r.errorAtGate.count > 0 && r.errorAtGate.max <= 1.5 * cfg.fineCents;
        if (r.inTuneAtGate)
            r.suggestedExtraGateDelayCoarseMs = r.suggestedExtraGateDelayFineMs = 0.0;
    }

    res = r;
    set (State::Done);
}

} // namespace modsync
