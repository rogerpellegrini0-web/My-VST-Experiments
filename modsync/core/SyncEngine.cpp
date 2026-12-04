#include "SyncEngine.h"

#include <algorithm>
#include <cmath>

namespace modsync
{

int SyncEngine::latencySamplesFor (double latencyBudgetMs, double sampleRate)
{
    return (int) std::llround (std::max (0.0, latencyBudgetMs) * sampleRate / 1000.0);
}

void SyncEngine::prepare (double sampleRate, int maxBlockSize)
{
    sr = sampleRate > 0 ? sampleRate : 48000.0;
    maxBlock = std::max (1, maxBlockSize);
    eventCapacity = 8192;
    events.clear();
    events.reserve (eventCapacity);
    latency = latencySamplesFor (cfg.latencyBudgetMs, sr);
    reset();
}

void SyncEngine::reset()
{
    events.clear();
    dropped = 0;
    gateHigh.fill (false);
    pulseEnd.fill (0);
    wasPlaying = false;
    expectedPpq = 0.0;
    pendingStart = waitingForPattern = running = suppressStartClock = false;
    startStep = 0;
    chaseCount = 0;
    lastStep = -1;
    held.fill (0);
}

void SyncEngine::setSettings (const Settings& s)
{
    cfg = s;
    cfg.stepsPerBeat = std::max (1, cfg.stepsPerBeat);
    cfg.patternSteps = std::max (1, cfg.patternSteps);
    latency = latencySamplesFor (cfg.latencyBudgetMs, sr);
}

int SyncEngine::ms (double milliseconds) const
{
    return (int) std::llround (milliseconds * sr / 1000.0);
}

int SyncEngine::delayFor (int out) const
{
    const bool lane = out >= kLane1;
    // The reset belongs to the clock: they must keep their order, so they share a timing.
    const int trimOut = out == kReset ? kClock : out;
    const double advance = (lane ? cfg.laneAdvanceMs : cfg.advanceMs) + cfg.trimMs[(size_t) trimOut];
    const int d = latency - ms (advance);
    return std::clamp (d, 0, (int) (sr * 10.0));
}

int SyncEngine::phaseOf (int64_t step) const
{
    const int64_t p = cfg.patternSteps;
    return (int) (((step % p) + p) % p);
}

void SyncEngine::push (int out, EvType type, int64_t time, int width)
{
    if (events.size() >= eventCapacity)
    {
        ++dropped;
        return;
    }
    time = std::max (time, outBase);
    Event ev { time, (int32_t) width, (uint8_t) out, type };
    // Mostly appended in order; walk back from the end to keep the list sorted and stable.
    auto it = events.end();
    while (it != events.begin() && (it - 1)->time > time)
        --it;
    events.insert (it, ev);
}

int64_t SyncEngine::emitTestPulse (int output, int sampleOffset, double widthMs)
{
    const int64_t t = outBase + std::max (0, sampleOffset);
    push (output, EvType::Pulse, t, std::max (1, ms (widthMs)));
    return t;
}

// ---------------------------------------------------------------------------------------
void SyncEngine::process (const Transport& t, const NoteEvent* notes, int numNotes,
                          float* const* out, int numOutputs, int numSamples)
{
    if (numSamples <= 0)
        return;

    // ---- MIDI lanes (work whether or not the transport runs) ----
    const int gap = std::max (0, ms (cfg.retriggerGapMs));
    for (int i = 0; i < numNotes; ++i)
    {
        const auto& n = notes[i];
        if (n.lane < 0 || n.lane >= kNumLanes)
            continue;
        const int o = kLane1 + n.lane;
        const int64_t when = outBase + std::clamp (n.sampleOffset, 0, numSamples - 1) + delayFor (o);
        auto& h = held[(size_t) n.lane];

        if (n.allOff)
        {
            h = 0;
            push (o, EvType::GateOff, when);
            continue;
        }
        if (cfg.laneMode[(size_t) n.lane] == LaneMode::Trigger || cfg.acCoupledOutputs)
        {
            if (n.on)
                push (o, EvType::Pulse, when, pulseWidth());
            continue;
        }
        if (n.on)
        {
            if (h == 0)
                push (o, EvType::GateOn, when);
            else if (gap > 0)
            {
                push (o, EvType::GateOff, when);
                push (o, EvType::GateOn, when + gap);
            }
            ++h;
        }
        else if (h > 0 && --h == 0)
        {
            push (o, EvType::GateOff, when);
        }
    }

    // ---- transport ----
    if (! t.playing)
    {
        if (wasPlaying)
            stopAt (0);
        wasPlaying = false;
    }
    else
    {
        const double bpm = t.bpm > 1.0 ? t.bpm : 120.0;
        currentBpm = bpm;
        const double dpps = bpm / 60.0 / sr;                 // beats per sample
        double p = t.ppq;
        const double tolerance = 0.125 / cfg.stepsPerBeat;   // an eighth of a step

        if (! wasPlaying || std::abs (p - expectedPpq) > tolerance)
            startAt (0, p);
        wasPlaying = true;

        const bool loop = t.looping && t.loopEndPpq > t.loopStartPpq + 1e-9;
        int a = 0;
        while (a < numSamples)
        {
            int b = numSamples;
            bool wrap = false;
            if (loop && p < t.loopEndPpq && p + (numSamples - a) * dpps > t.loopEndPpq + 1e-12)
            {
                b = a + (int) std::ceil ((t.loopEndPpq - p) / dpps - 1e-9);
                b = std::clamp (b, a + 1, numSamples);
                wrap = b < numSamples;
            }
            runSegment (a, b, p, dpps);
            p += (b - a) * dpps;
            a = b;
            if (wrap)
            {
                p = t.loopStartPpq;
                startAt (a, p);
            }
        }
        expectedPpq = p;
    }

    render (out, numOutputs, numSamples);
}

void SyncEngine::startAt (int sampleOffset, double ppq)
{
    const int spb = cfg.stepsPerBeat;
    const int64_t first = (int64_t) std::ceil (ppq * spb - 1e-6);
    lastStep = first - 1;
    const int phase = phaseOf (first);
    const bool ris = cfg.startMode == StartMode::ResetIsFirstStep;
    const int extra = cfg.startMode == StartMode::ResetThenExtraClock ? 1 : 0;

    running = false;
    pendingStart = true;
    waitingForPattern = false;
    chaseCount = extra;
    suppressStartClock = false;
    startStep = first;

    if (phase == 0)
    {
        suppressStartClock = ris;       // for "reset is step 1" the reset plays the step
    }
    else
    {
        const int needed = ris ? phase - 1 : phase + extra;
        const int lookBack = ms (cfg.resetLeadMs) + needed * std::max (1, ms (cfg.chaseIntervalMs)) + 1;
        if (cfg.chase == ChaseMode::Burst && lookBack <= delayFor (kClock))
        {
            chaseCount = needed;
        }
        else
        {
            startStep = first + (cfg.patternSteps - phase);
            waitingForPattern = true;
            suppressStartClock = ris;
            chaseCount = extra;
        }
    }

    {
        const double stepPpq = 1.0 / spb;
        const double past = ppq - std::floor (ppq * spb + 1e-6) * stepPpq;
        startInfo.count++;
        startInfo.msAfterStep = std::max (0.0, past) * 60000.0 / currentBpm;
        startInfo.step = startStep;
        startInfo.chaseClocks = chaseCount;
        startInfo.waiting = waitingForPattern;
    }

    if (! wasPlaying)
        push (kRun, cfg.acCoupledOutputs ? EvType::Pulse : EvType::GateOn,
              outBase + sampleOffset + delayFor (kRun), pulseWidth());
}

void SyncEngine::stopAt (int sampleOffset)
{
    if (! cfg.acCoupledOutputs)
        push (kRun, EvType::GateOff, outBase + sampleOffset + delayFor (kRun));
    if (cfg.resetOnStop)
        push (kReset, EvType::Pulse, outBase + sampleOffset + delayFor (kClock), pulseWidth());
    pendingStart = waitingForPattern = running = false;
}

bool SyncEngine::swingActive() const noexcept
{
    if (cfg.swingPercent <= 50.0 + 1e-9)
        return false;
    const double unitSteps = (cfg.swingOn == SwingUnit::Sixteenth ? 0.25 : 0.5) * cfg.stepsPerBeat;
    return unitSteps >= 1.0 - 1e-9 && std::abs (unitSteps - std::round (unitSteps)) < 1e-9;
}

double SyncEngine::stepPpq (int64_t k) const noexcept
{
    const int spb = cfg.stepsPerBeat;
    if (! swingActive())
        return (double) k / spb;

    // Piecewise-linear time warp over each group of two swing units.
    const int64_t u = (int64_t) std::llround ((cfg.swingOn == SwingUnit::Sixteenth ? 0.25 : 0.5) * spb);
    const int64_t group = 2 * u;
    const int64_t x = ((k % group) + group) % group;
    const int64_t g0 = k - x;
    const double s = std::clamp (cfg.swingPercent / 100.0, 0.5, 0.75);
    const double y = x < u ? (double) x * 2.0 * s
                           : 2.0 * s * (double) u + (double) (x - u) * (2.0 - 2.0 * s);
    return ((double) g0 + y) / spb;
}

void SyncEngine::runSegment (int start, int end, double ppqAtStart, double ppqPerSample)
{
    // Steps are visited in order from the last one handled. With swing a step's clock can
    // fall after the step's grid position, so it can't be skipped just because the block
    // starts past its grid position.
    int64_t k = lastStep + 1;
    for (;; ++k)
    {
        const double stepPpq = this->stepPpq (k);
        int off = start + (int) std::floor ((stepPpq - ppqAtStart) / ppqPerSample + 1e-9);
        if (off >= end)
            break;
        off = std::max (off, start);
        onStep (k, off);
    }
}

void SyncEngine::onStep (int64_t step, int sampleOffset)
{
    const int64_t tClock = outBase + sampleOffset + delayFor (kClock);
    const int lead  = std::max (1, ms (cfg.resetLeadMs));
    // The reset must be over before the clock that follows it: many sequencers ignore
    // clocks while reset is held high.
    const int resetWidth = std::max (1, std::min (pulseWidth(), lead / 2));
    const int phase = phaseOf (step);
    const int ci = std::max (2, ms (cfg.chaseIntervalMs));
    const int chaseWidth = std::max (1, std::min (pulseWidth(), cfg.acCoupledOutputs ? ci / 4 : ci / 2));

    auto clock = [&] (int64_t when, int width) { push (kClock, EvType::Pulse, when, width); };
    auto bar   = [&] { if (phase == 0) push (kBar, EvType::Pulse, outBase + sampleOffset + delayFor (kBar), pulseWidth()); };

    if (pendingStart)
    {
        if (step < startStep)
        {
            lastStep = step;
            return;
        }
        // step == startStep (steps are visited in order)
        if (suppressStartClock)
        {
            push (kReset, EvType::Pulse, tClock, pulseWidth());          // reset *is* step 1
        }
        else
        {
            push (kReset, EvType::Pulse, tClock - (int64_t) chaseCount * ci - lead, resetWidth);
            for (int j = 0; j < chaseCount; ++j)
                clock (tClock - (int64_t) (chaseCount - j) * ci, chaseWidth);
            clock (tClock, pulseWidth());
        }
        pendingStart = waitingForPattern = false;
        running = true;
        lastStep = step;
        bar();
        return;
    }

    lastStep = step;
    if (! running)
        return;

    if (phase == 0 && cfg.resyncEachPattern)
    {
        switch (cfg.startMode)
        {
            case StartMode::ResetThenClock:
                push (kReset, EvType::Pulse, tClock - lead, resetWidth);
                clock (tClock, pulseWidth());
                break;
            case StartMode::ResetIsFirstStep:
                push (kReset, EvType::Pulse, tClock, pulseWidth());
                break;
            case StartMode::ResetThenExtraClock:
                push (kReset, EvType::Pulse, tClock - ci - lead, resetWidth);
                clock (tClock - ci, chaseWidth);      // the silent clock the sequencer needs
                clock (tClock, pulseWidth());
                break;
        }
    }
    else
    {
        clock (tClock, pulseWidth());
    }
    bar();
}

// ---------------------------------------------------------------------------------------
void SyncEngine::render (float* const* out, int numOutputs, int numSamples)
{
    const int64_t end = outBase + numSamples;
    size_t e = 0;
    int i = 0;
    const float level = cfg.level;

    while (i < numSamples)
    {
        const int64_t now = outBase + i;
        while (e < events.size() && events[e].time <= now)
        {
            const auto& ev = events[e++];
            switch (ev.type)
            {
                case EvType::Pulse:   pulseEnd[ev.out] = std::max (pulseEnd[ev.out], ev.time + ev.width); ++activity[ev.out]; break;
                case EvType::GateOn:  gateHigh[ev.out] = true; ++activity[ev.out]; break;
                case EvType::GateOff: gateHigh[ev.out] = false; break;
            }
        }

        int64_t next = end;
        if (e < events.size())
            next = std::min (next, events[e].time);
        for (int ch = 0; ch < kNumOutputs; ++ch)
            if (pulseEnd[(size_t) ch] > now)
                next = std::min (next, pulseEnd[(size_t) ch]);

        const int n = (int) (next - now);
        for (int ch = 0; ch < std::min (numOutputs, (int) kNumOutputs); ++ch)
        {
            if (out[ch] == nullptr)
                continue;
            const float v = (gateHigh[(size_t) ch] || now < pulseEnd[(size_t) ch]) ? level : 0.0f;
            std::fill (out[ch] + i, out[ch] + i + n, v);
        }
        i += n;
    }

    events.erase (events.begin(), events.begin() + (std::ptrdiff_t) e);
    outBase = end;
}

} // namespace modsync
