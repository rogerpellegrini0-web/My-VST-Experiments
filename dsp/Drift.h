// Filament - waveguide physical modeling synth
// Drift: small, smooth, irregular movement - the unsteadiness of a real player and a real
// instrument. Three layers of smoothed random motion (a slow wander, a medium wobble and a
// tiny fast flutter) are summed. Each layer eases between random targets over randomly
// varying intervals, so the movement is roughly periodic but never repeats like an LFO.
#pragma once

#include "DspUtils.h"

#include <array>

namespace filament
{

class DriftSource
{
public:
    void seed (uint32_t s) noexcept
    {
        // scramble the bits so that neighbouring seeds give unrelated movement
        s ^= s >> 16; s *= 0x85ebca6bu; s ^= s >> 13; s *= 0xc2b2ae35u; s ^= s >> 16;
        rng.seed (s);
        for (auto& l : layers)
        {
            l.from = rng.next(); l.to = rng.next();
            l.pos = 0.5f + 0.5f * rng.next();
            l.interval = 1.0f + 0.4f * rng.next();
        }
    }

    // Advances by `seconds` (already scaled by the drift rate) and returns -1..1.
    float advance (float seconds) noexcept
    {
        static constexpr float kHz[kLayers]     = { 0.2f, 1.7f, 8.0f };
        static constexpr float kWeight[kLayers] = { 0.62f, 0.30f, 0.08f };
        float sum = 0.0f;
        for (int k = 0; k < kLayers; ++k)
        {
            auto& l = layers[(size_t) k];
            // two targets (one there, one back) make roughly one cycle
            l.pos += seconds * 2.0f * kHz[k] / l.interval;
            if (l.pos >= 1.0f)
            {
                l.pos = std::min (l.pos - 1.0f, 0.999f);
                l.from = l.to;
                l.to = rng.next();
                l.interval = 1.0f + 0.4f * rng.next();
            }
            const float s = l.pos * l.pos * (3.0f - 2.0f * l.pos);
            sum += kWeight[k] * (l.from + (l.to - l.from) * s);
        }
        return sum;
    }

    float random() noexcept { return rng.next(); }   // -1..1, for per-note variation

private:
    static constexpr int kLayers = 3;
    struct Layer { float from = 0.0f, to = 0.0f, pos = 0.0f, interval = 1.0f; };
    std::array<Layer, kLayers> layers {};
    Noise rng;
};

// The Rate knob: 0 = four times slower, 0.5 = natural, 1 = four times faster.
inline float driftRateScale (float knob) noexcept { return std::exp2 (4.0f * (clampf (knob, 0.0f, 1.0f) - 0.5f)); }

} // namespace filament
