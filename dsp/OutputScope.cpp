#include "OutputScope.h"

#include <algorithm>

namespace filament
{

void OutputScope::push (const float* left, const float* right, int n) noexcept
{
    if (watchers.load (std::memory_order_relaxed) <= 0) return;
    uint32_t w = written.load (std::memory_order_relaxed);
    for (int i = 0; i < n; ++i, ++w)
    {
        ring[w & (kSize - 1)].store (0.5f * (left[i] + right[i]), std::memory_order_relaxed);
        peaks[w & (kSize - 1)].store (std::max (std::fabs (left[i]), std::fabs (right[i])), std::memory_order_relaxed);
    }
    written.store (w, std::memory_order_release);
}

ScopeReader::ScopeReader()
{
    recent.reserve ((size_t) OutputScope::kSize / 2);
    fft.reserve ((size_t) kFftSize);
    frame.bands.fill (OutputScope::kFloorDb);
}

const ScopeReader::Frame& ScopeReader::update (const OutputScope& source, float noteHz)
{
    constexpr int kSize = OutputScope::kSize, kWave = OutputScope::kWavePoints;
    const uint32_t end = source.written.load (std::memory_order_acquire);
    const double fs = source.sampleRate.load (std::memory_order_relaxed);
    if (first) { lastWritten = end; first = false; }
    const uint32_t fresh = end - lastWritten;     // 0 when the host has stopped calling us
    lastWritten = end;

    // Nothing new can just mean that the host works in large blocks (or ahead of time): keep the
    // picture, and only take it for a stop after a third of a second.
    idle = fresh > 0 ? 0 : idle + 1;
    if (idle > 0 && idle < 10) return frame;

    // --- level
    float peak = 0.0f;
    for (uint32_t i = 0; i < std::min<uint32_t> (fresh, kSize / 2); ++i)
        peak = std::max (peak, source.peaks[(end - 1 - i) & (kSize - 1)].load (std::memory_order_relaxed));
    const float db = 20.0f * std::log10 (std::max (peak, 3.2e-5f));
    frame.peakDb = std::max (db, std::max (OutputScope::kFloorDb, frame.peakDb - 1.0f));

    // --- the latest stretch of sound, oldest first (silence if the host has stopped)
    const double period = fs / (double) clampf (noteHz, 20.0f, 8000.0f);
    const double shown = period * OutputScope::kCycles;
    const int search = (int) std::ceil (period);
    const int need = std::min (kSize / 2, std::max (kFftSize, (int) std::ceil (shown) + search + 4));
    recent.assign ((size_t) need, 0.0f);
    if (fresh > 0)
        for (int i = 0; i < need; ++i)
            recent[(size_t) i] = source.ring[(end - (uint32_t) (need - i)) & (kSize - 1)].load (std::memory_order_relaxed);

    // --- waveform: of all the places to start within the last cycle, take the one that looks
    // most like the previous picture (or, for a new note, like a sine), so it stands still
    if (noteHz != lastHz) { aligned = false; lastHz = noteHz; }
    std::array<float, 64> like;
    for (int k = 0; k < 64; ++k)
        like[(size_t) k] = aligned ? frame.wave[(size_t) (k * kWave / 64)] : std::sin (kTwoPi * (float) (OutputScope::kCycles * k) / 64.0f);
    const int base = need - (int) std::ceil (shown) - search - 2;
    auto at = [this] (double pos)
    {
        const int i = std::max (0, std::min ((int) recent.size() - 2, (int) pos));
        const float f = (float) (pos - i);
        return recent[(size_t) i] + f * (recent[(size_t) i + 1] - recent[(size_t) i]);
    };
    auto match = [&] (double start)
    {
        double xy = 0.0, xx = 1.0e-12;
        for (int k = 0; k < 64; ++k)
        {
            const double v = at (start + shown * k / 64.0);
            xy += v * like[(size_t) k];
            xx += v * v;
        }
        return xy / std::sqrt (xx);
    };
    double bestStart = base, best = -1.0e9;
    const double coarse = std::max (0.5, period / 200.0);
    for (double s = 0.0; s < search; s += coarse)
        if (const double m = match (base + s); m > best) { best = m; bestStart = base + s; }
    const double centre = bestStart;
    for (double s = -coarse; s <= coarse; s += coarse / 8.0)
        if (const double m = match (centre + s); m > best) { best = m; bestStart = centre + s; }

    float loudest = 0.0f;
    for (int k = 0; k < kWave; ++k)
    {
        const float v = at (bestStart + shown * k / (double) kWave);
        frame.wave[(size_t) k] = v;
        loudest = std::max (loudest, std::fabs (v));
    }
    aligned = loudest > 1.0e-4f;

    // --- spectrum: a full-scale sine reads 0 dB
    fft.assign ((size_t) kFftSize, {});
    for (int i = 0; i < kFftSize; ++i)
        fft[(size_t) i] = recent[(size_t) (need - kFftSize + i)] * (0.5f - 0.5f * std::cos (kTwoPi * (float) i / (float) kFftSize));
    fftInPlace (fft);
    const float toBin = (float) (kFftSize / fs);
    auto mag = [this] (int b) { return std::abs (fft[(size_t) std::max (0, std::min (kFftSize / 2, b))]) * (4.0f / (float) kFftSize); };
    float top = OutputScope::kFloorDb;
    for (int k = 0; k < OutputScope::kBands; ++k)
    {
        const float lo = bandHz ((float) k - 0.5f) * toBin, hi = bandHz ((float) k + 0.5f) * toBin, mid = bandHz ((float) k) * toBin;
        const int b = (int) mid;
        float m = mid < (float) (kFftSize / 2) ? lerpf (mag (b), mag (b + 1), mid - (float) b) : 0.0f;
        for (int j = (int) std::ceil (lo); j <= (int) hi && j <= kFftSize / 2; ++j) m = std::max (m, mag (j));
        const float level = 20.0f * std::log10 (std::max (m, 3.2e-5f));
        auto& band = frame.bands[(size_t) k];
        band = std::max (std::max (level, OutputScope::kFloorDb), band - 2.5f);
        top = std::max (top, band);
    }
    frame.silent = ! aligned && top <= OutputScope::kFloorDb + 0.5f && frame.peakDb <= OutputScope::kFloorDb + 0.5f;
    return frame;
}

} // namespace filament
