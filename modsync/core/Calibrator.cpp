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

namespace
{
    struct Line { double a = 0.0, b = 0.0; double at (int64_t i) const { return a + b * (double) i; } };

    // Least-squares straight line through x[from..to).
    Line fitLine (const float* x, int64_t from, int64_t to)
    {
        Line l;
        const double n = (double) (to - from);
        if (n < 2) { l.a = n > 0 ? x[from] : 0.0; return l; }
        double st = 0, sx = 0, stt = 0, stx = 0;
        for (int64_t i = from; i < to; ++i)
        {
            const double t = (double) i;
            st += t; sx += x[i]; stt += t * t; stx += t * x[i];
        }
        const double d = n * stt - st * st;
        l.b = d != 0.0 ? (n * stx - st * sx) / d : 0.0;
        l.a = (sx - l.b * st) / n;
        return l;
    }
}

bool Calibrator::findSettle (const float* x, int64_t length, int64_t at, int pre, int window, double sampleRate,
                             double& changeStart, double& settled, double* settled5,
                             std::vector<float>* curve, int curveStepSamples)
{
    // The Q960 moves within a few ms; anything the input path adds (AC coupling, a DC
    // filter, leftovers of an imperfect high-pass correction) drifts over tens to hundreds
    // of ms. So: find the fast transition, then judge "settled" against straight lines
    // fitted just before it and 20-40 ms after it. Slow drift then can't look like a
    // CV that is still moving.
    const double ms = sampleRate / 1000.0;
    const int64_t p0 = std::max<int64_t> (0, at - pre);
    const int64_t end = std::min<int64_t> (length, at + window);
    const int64_t half = std::max<int64_t> (2, (int64_t) std::llround (1.0 * ms));
    const int64_t preLen = (int64_t) std::llround (20.0 * ms), gap = (int64_t) std::llround (5.0 * ms);
    const int64_t tailA = (int64_t) std::llround (20.0 * ms), tailB = (int64_t) std::llround (40.0 * ms);

    // 1. the transition: where the signal changes fastest
    int64_t tc = -1;
    double best = 0.0;
    for (int64_t i = std::max (at, p0 + gap + half); i + tailB < end && i + half < end; ++i)
    {
        const double d = std::abs ((double) x[i + half] - (double) x[i - half]);
        if (d > best) { best = d; tc = i; }
    }
    if (tc < 0)
        return false;

    // 2. trends before and after it
    const int64_t preB = tc - gap, preA = std::max (p0, preB - preLen);
    if (preB - preA < (int64_t) std::llround (3.0 * ms))
        return false;
    const Line before = fitLine (x, preA, preB);
    const Line after  = fitLine (x, tc + tailA, tc + tailB);

    const double step = std::abs (after.at (tc) - before.at (tc));
    if (step < 0.003)
        return false;   // the CV did not move on this step

    double noise = 0.0, tailNoise = 0.0;
    for (int64_t i = preA; i < preB; ++i) noise = std::max (noise, std::abs (x[i] - before.at (i)));
    for (int64_t i = tc + tailA; i < tc + tailB; ++i) tailNoise = std::max (tailNoise, std::abs (x[i] - after.at (i)));
    if (noise > 0.25 * step || tailNoise > 0.25 * step)
        return false;   // too noisy, or still moving 20 ms later (not a clean step)

    // 3. where it starts to move, and the last moment it is still outside the tolerance
    int64_t s = tc;
    for (int64_t i = preB; i <= tc; ++i)
        if (std::abs (x[i] - before.at (i)) > std::max (0.05 * step, 1.5 * noise)) { s = i; break; }

    const double floorTol = 1.5 * std::max (noise, tailNoise);
    const double tol = std::max (0.02 * step, floorTol), tol5 = std::max (0.05 * step, floorTol);
    int64_t last = s, last5 = s;
    for (int64_t i = s; i < tc + tailA; ++i)
    {
        const double dev = std::abs (x[i] - after.at (i));
        if (dev > tol)  last = i;
        if (dev > tol5) last5 = i;
    }

    changeStart = (double) (s - at);
    settled = (double) (last + 1 - at);
    if (settled5 != nullptr)
        *settled5 = (double) (last5 + 1 - at);
    if (curve != nullptr)
    {
        curve->clear();
        const int64_t stepN = std::max (1, curveStepSamples);
        for (int64_t i = at; i < end; i += stepN)
        {
            const double span = after.at (i) - before.at (i);
            curve->push_back (std::abs (span) > 1e-12 ? (float) ((x[i] - before.at (i)) / span) : 0.0f);
        }
    }
    return true;
}

// ---------------------------------------------------------------------------------------
// Input high-pass identification.
//
// Audio inputs are usually AC-coupled, often with a second DC-blocking stage in the
// converter. A CV step then arrives as a jump that sags back towards zero along the
// filter's step response. The true CV is a staircase: flat between the Q960's steps.
// For a candidate pair of high-pass corners, the measured signal is linear in the
// unknown step heights, so a least-squares fit over the whole capture (away from the
// transitions themselves) tells how well that pair explains the data. The best pair is
// then inverted exactly. A DC-coupled input simply comes out as "no high-pass".

namespace
{
    double stepResponse (double w1, double w2, double t)
    {
        if (t < 0.0) return 0.0;
        if (w1 <= 0.0) return 1.0;
        if (w2 <= 0.0) return std::exp (-w1 * t);
        if (std::abs (w1 - w2) < 1e-9 * w1) return (1.0 - w1 * t) * std::exp (-w1 * t);
        return (w1 * std::exp (-w1 * t) - w2 * std::exp (-w2 * t)) / (w1 - w2);
    }

    // Solve A x = b (symmetric positive semi-definite, small) with a little ridge.
    bool solve (std::vector<double>& A, std::vector<double>& b, int n)
    {
        double maxDiag = 0.0;
        for (int i = 0; i < n; ++i) maxDiag = std::max (maxDiag, A[(size_t) (i * n + i)]);
        for (int i = 0; i < n; ++i) A[(size_t) (i * n + i)] += 1e-10 * maxDiag + 1e-30;
        for (int c = 0; c < n; ++c)
        {
            int piv = c;
            for (int r = c + 1; r < n; ++r)
                if (std::abs (A[(size_t) (r * n + c)]) > std::abs (A[(size_t) (piv * n + c)])) piv = r;
            if (std::abs (A[(size_t) (piv * n + c)]) < 1e-300) return false;
            if (piv != c)
            {
                for (int k = 0; k < n; ++k) std::swap (A[(size_t) (c * n + k)], A[(size_t) (piv * n + k)]);
                std::swap (b[(size_t) c], b[(size_t) piv]);
            }
            for (int r = c + 1; r < n; ++r)
            {
                const double f = A[(size_t) (r * n + c)] / A[(size_t) (c * n + c)];
                if (f == 0.0) continue;
                for (int k = c; k < n; ++k) A[(size_t) (r * n + k)] -= f * A[(size_t) (c * n + k)];
                b[(size_t) r] -= f * b[(size_t) c];
            }
        }
        for (int r = n - 1; r >= 0; --r)
        {
            double v = b[(size_t) r];
            for (int k = r + 1; k < n; ++k) v -= A[(size_t) (r * n + k)] * b[(size_t) k];
            b[(size_t) r] = v / A[(size_t) (r * n + r)];
        }
        return true;
    }
}

std::vector<int64_t> Calibrator::findSteps (const float* y, int64_t length, const std::vector<int64_t>& pulses,
                                             int pre, int window, double sampleRate)
{
    std::vector<int64_t> steps;
    const int64_t h = std::max<int64_t> (2, (int64_t) std::llround (1e-3 * sampleRate));
    for (const auto at : pulses)
    {
        const int64_t p0 = std::max<int64_t> (h, at - pre), end = std::min<int64_t> (length - h, at + window);
        double preMax = 0.0, best = 0.0;
        int64_t tc = -1;
        for (int64_t i = p0; i < at && i < end; ++i)
            preMax = std::max (preMax, (double) std::abs (y[i + h] - y[i - h]));
        for (int64_t i = std::max (at, p0); i < end; ++i)
        {
            const double d = std::abs ((double) y[i + h] - (double) y[i - h]);
            if (d > best) { best = d; tc = i; }
        }
        if (tc >= 0 && best > 0.002 && best > 4.0 * preMax)
            steps.push_back (tc);
    }
    return steps;
}

Calibrator::HighpassModel Calibrator::identifyHighpass (const float* y, int64_t length, double sampleRate,
                                                        const std::vector<int64_t>& steps)
{
    HighpassModel best;
    if (steps.size() < 2 || length < 1000)
        return best;

    // Decimate to ~500 Hz; the filter is slow, the transitions are masked out anyway.
    const int64_t D = std::max<int64_t> (1, (int64_t) std::llround (sampleRate / 500.0));
    const int64_t nd = length / D;
    std::vector<double> yd ((size_t) nd), td ((size_t) nd);
    std::vector<char> use ((size_t) nd, 1);
    for (int64_t j = 0; j < nd; ++j)
    {
        double acc = 0.0;
        for (int64_t k = 0; k < D; ++k) acc += y[j * D + k];
        yd[(size_t) j] = acc / (double) D;
        td[(size_t) j] = ((double) (j * D) + 0.5 * (double) D) / sampleRate;
    }
    const double guardBefore = 0.005, guardAfter = 0.030;
    // The start of the capture may hold an edge the model can't see (whatever happened
    // just before recording began); the decaying remainder is covered by the
    // initial-condition terms below.
    for (int64_t j = 0; j < nd && td[(size_t) j] < 0.030; ++j) use[(size_t) j] = 0;
    for (const auto tc : steps)
    {
        const double t = (double) tc / sampleRate;
        for (int64_t j = 0; j < nd; ++j)
            if (td[(size_t) j] > t - guardBefore && td[(size_t) j] < t + guardAfter) use[(size_t) j] = 0;
    }

    const int K = (int) steps.size();
    auto sse = [&] (double f1, double f2) -> double
    {
        const double w1 = 2.0 * 3.14159265358979 * f1, w2 = 2.0 * 3.14159265358979 * f2;
        const int extra = 1 + (w1 > 0.0 ? 1 : 0) + (w2 > 0.0 ? 1 : 0);
        const int n = K + extra;
        std::vector<double> A ((size_t) (n * n), 0.0), b ((size_t) n, 0.0), col ((size_t) n);
        auto fill = [&] (int64_t j)
        {
            const double t = td[(size_t) j];
            int c = 0;
            col[(size_t) c++] = 1.0;
            if (w1 > 0.0) col[(size_t) c++] = std::exp (-w1 * t);
            if (w2 > 0.0) col[(size_t) c++] = std::exp (-w2 * t);
            for (int k = 0; k < K; ++k)
                col[(size_t) c++] = stepResponse (w1, w2, t - (double) steps[(size_t) k] / sampleRate);
        };
        for (int64_t j = 0; j < nd; ++j)
        {
            if (! use[(size_t) j]) continue;
            fill (j);
            for (int r = 0; r < n; ++r)
            {
                const double cr = col[(size_t) r];
                if (cr == 0.0) continue;
                b[(size_t) r] += cr * yd[(size_t) j];
                for (int c = r; c < n; ++c) A[(size_t) (r * n + c)] += cr * col[(size_t) c];
            }
        }
        for (int r = 0; r < n; ++r)
            for (int c = 0; c < r; ++c) A[(size_t) (r * n + c)] = A[(size_t) (c * n + r)];
        if (! solve (A, b, n))
            return 1e300;
        double e = 0.0;
        for (int64_t j = 0; j < nd; ++j)
        {
            if (! use[(size_t) j]) continue;
            fill (j);
            double m = 0.0;
            for (int c = 0; c < n; ++c) m += col[(size_t) c] * b[(size_t) c];
            e += (yd[(size_t) j] - m) * (yd[(size_t) j] - m);
        }
        return e;
    };

    // Coarse grid over corner frequencies (0 = no such stage), then refine.
    const double grid[] { 0.0, 0.1, 0.15, 0.22, 0.33, 0.5, 0.7, 1.0, 1.4, 2.0, 2.8, 4.0, 5.6, 8.0, 11.0, 16.0, 22.0 };
    best.residual = 1e300;
    for (double f1 : grid)
        for (double f2 : grid)
        {
            if (f2 > f1 || (f1 == 0.0 && f2 > 0.0) || (f1 > 0.0 && f2 == f1)) continue;
            const double e = sse (f1, f2);
            if (e < best.residual) { best.residual = e; best.f1 = f1; best.f2 = f2; }
        }
    for (int it = 0; it < 4 && best.f1 > 0.0; ++it)
    {
        const double k = it < 2 ? 1.18 : 1.06;
        const HighpassModel centre = best;
        for (double m1 : { 1.0 / k, 1.0, k })
            for (double m2 : { 1.0 / k, 1.0, k })
            {
                const double f1 = centre.f1 * m1, f2 = centre.f2 * m2;
                if (f2 >= f1 * 0.999 && f2 > 0.0) continue;
                const double e = sse (f1, f2);
                if (e < best.residual) { best.residual = e; best.f1 = f1; best.f2 = f2; }
            }
    }
    return best;
}

void Calibrator::undoHighpass (const float* y, int64_t length, double sampleRate, const HighpassModel& m,
                               std::vector<float>& out)
{
    out.assign (y, y + length);
    for (double f : { m.f1, m.f2 })
    {
        if (f <= 0.0 || length < 2) continue;
        // inverse of y[n] = a (y[n-1] + x[n] - x[n-1])
        const double a = 1.0 / (1.0 + 2.0 * 3.14159265358979 * f / sampleRate);
        double xPrev = out[0], yPrev = out[0];
        for (int64_t i = 1; i < length; ++i)
        {
            const double yi = out[(size_t) i];
            const double xi = xPrev + yi / a - yPrev;
            out[(size_t) i] = (float) xi;
            xPrev = xi;
            yPrev = yi;
        }
    }
}

void Calibrator::analyse()
{
    if (state() != State::Captured)
        return;

    const int pre = (int) std::llround (std::min (20.0, cfg.prerollMs) * sr / 1000.0);
    const int win = (int) std::llround (cfg.windowMs * sr / 1000.0);
    const double toMs = 1000.0 / sr;
    const int n = sent.load();

    std::vector<double> ref, voice, cvS, cvSettle, cvSettle5, gate, margin, margin5;
    std::vector<std::vector<float>> curves;

    // The CV return: undo the input's high-pass (AC coupling, converter DC filter) first.
    std::vector<float> restored;
    const float* cvSignal = capture[kInCv].data();
    HighpassModel hp;
    if (cfg.cvInputAcCoupled && recorded > 0)
    {
        std::vector<int64_t> pulses;
        for (int k = 0; k < n; ++k) pulses.push_back (emitted[(size_t) k] - recStart);
        const auto steps = findSteps (cvSignal, recorded, pulses, pre, win, sr);
        hp = identifyHighpass (cvSignal, recorded, sr, steps);
        undoHighpass (cvSignal, recorded, sr, hp, restored);
        cvSignal = restored.data();
    }
    for (int k = 0; k < n; ++k)
    {
        const int64_t at = emitted[(size_t) k] - recStart;
        double o = 0.0, cs = 0.0, ce = 0.0, g = 0.0;
        if (findOnset (capture[kInRef].data(), recorded, at, pre, win, o))   ref.push_back (o * toMs);
        if (findOnset (capture[kInVoice].data(), recorded, at, pre, win, o)) voice.push_back (o * toMs);
        double ce5 = 0.0;
        std::vector<float> curve;
        const int curveStep = std::max (1, (int) std::llround (0.25e-3 * sr));
        bool hasCv = findSettle (cvSignal, recorded, at, pre, win, sr, cs, ce, &ce5, &curve, curveStep);
        if (hasCv)
            curves.push_back (std::move (curve));
        const int span = std::max (2, (int) std::llround (0.25e-3 * sr));
        const bool hasGate = findEdge (capture[kInGate].data(), recorded, at, pre, win, span, g);
        if (hasCv)   { cvS.push_back (cs * toMs); cvSettle.push_back (ce * toMs); cvSettle5.push_back (ce5 * toMs); }
        if (hasGate) gate.push_back (g * toMs);
        if (hasCv && hasGate) { margin.push_back ((g - ce) * toMs); margin5.push_back ((g - ce5) * toMs); }
    }

    CalibrationResult r;
    r.pulsesSent = n;
    r.inputHighpassHz1 = hp.f1;
    r.inputHighpassHz2 = hp.f2;
    r.ref      = makeStat (ref);
    r.voice    = makeStat (voice);
    r.cvStart  = makeStat (cvS);
    r.cvSettle = makeStat (cvSettle);
    r.gate     = makeStat (gate);
    r.margin   = makeStat (margin);
    r.cvSettle5 = makeStat (cvSettle5);
    r.cvCurves = std::move (curves);
    r.curveStepMs = 1000.0 * std::max (1, (int) std::llround (0.25e-3 * sr)) / sr;
    r.margin5   = makeStat (margin5);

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
        r.suggestedExtraGateDelay5Ms = std::max (0.0, cfg.targetMarginMs - r.margin5.min);
    }

    res = r;
    set (State::Done);
}

} // namespace modsync
