// Filament Sympathetic - a sympathetic-string resonator effect.
#include "SympatheticEffect.h"

namespace filament
{

namespace
{
    float dbToGain (float db) noexcept { return std::pow (10.0f, db / 20.0f); }
    constexpr float kCoupling = 0.012f;   // input -> strings (same as Filament's bridge)
    constexpr float kWetScale = 0.7f;     // strings -> output for a 12-string bank
}

void SympatheticEffect::prepare (double sampleRate, int maxBlockSize)
{
    fs = sampleRate;
    bank.prepare (fs, 23.0f);             // lowest possible string: C1 minus detune headroom
    body.prepare (fs);
    dcL.setup (fs, 12.0f);
    dcR.setup (fs, 12.0f);
    for (auto* v : { &mono, &wetL, &wetR, &bodyL, &bodyR })
        v->assign ((size_t) std::max (1, maxBlockSize), 0.0f);
    reset();
}

void SympatheticEffect::reset()
{
    bank.reset();
    body.reset();
    dcL.reset(); dcR.reset();
    exciteGain = dbToGain (params.exciteDb);
    mixGain    = clampf (params.mix, 0.0f, 1.0f);
    outGain    = dbToGain (params.outputDb);
    firstBlock = true;
}

void SympatheticEffect::process (float* left, float* right, int n)
{
    if ((int) mono.size() < n)   // only if the host lied about the block size
        for (auto* v : { &mono, &wetL, &wetR, &bodyL, &bodyR }) v->resize ((size_t) n);

    // tune the strings (cheap when nothing changed)
    const int count = buildSympatheticTuning (params.key, params.tuning, params.lowMidi, params.octaves, params.detune, midi);
    bank.configure (midi, count, params.decay, params.damping, params.clang, params.panByPitch);

    // smoothed gains (linear ramps across the block)
    // (no ramp on the first block: parameters may have been set after prepare)
    const float exc1 = dbToGain (params.exciteDb), mix1 = clampf (params.mix, 0.0f, 1.0f), out1 = dbToGain (params.outputDb);
    const float exc0 = firstBlock ? exc1 : exciteGain;
    const float mix0 = firstBlock ? mix1 : mixGain;
    const float out0 = firstBlock ? out1 : outGain;
    firstBlock = false;
    exciteGain = exc1; mixGain = mix1; outGain = out1;
    const float inv = 1.0f / (float) n;

    for (int i = 0; i < n; ++i)
        mono[(size_t) i] = 0.5f * (left[i] + right[i]) * lerpf (exc0, exc1, (float) i * inv);

    // more strings resonate more: keep the wet level roughly independent of the count
    const float outScale = kWetScale * std::sqrt (12.0f / (float) std::max (1, count));
    bank.process (mono.data(), wetL.data(), wetR.data(), n, kCoupling, outScale, params.width);

    // the strings' sound goes through the body (mid); their stereo spread is kept (side)
    for (int i = 0; i < n; ++i)
        mono[(size_t) i] = 0.5f * (wetL[(size_t) i] + wetR[(size_t) i]);
    body.setSize (params.bodySize);
    body.process (mono.data(), bodyL.data(), bodyR.data(), n, clampf (params.bodyMix, 0.0f, 1.0f));

    for (int i = 0; i < n; ++i)
    {
        const float side = 0.5f * (wetL[(size_t) i] - wetR[(size_t) i]);
        const float wl = std::tanh (dcL.process (bodyL[(size_t) i] + side));
        const float wr = std::tanh (dcR.process (bodyR[(size_t) i] - side));
        const float t = (float) i * inv;
        const float m = lerpf (mix0, mix1, t), g = lerpf (out0, out1, t);
        const float dl = left[i], dr = right[i];
        left[i]  = (dl * (1.0f - m) + wl * m) * g;
        right[i] = (dr * (1.0f - m) + wr * m) * g;
    }
}

} // namespace filament
