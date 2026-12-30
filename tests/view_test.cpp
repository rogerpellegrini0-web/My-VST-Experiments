// Checks that the plugin's displays tell the truth: the partials ModelView computes are
// compared with what the engine actually plays, and each control must visibly do its job.
#include "Engine.h"
#include "ModelView.h"
#include "Presets.h"

#include <chrono>
#include <cstdio>
#include <memory>

using namespace filament;

static int failures = 0;
static void check (bool ok, const char* what) { if (! ok) ++failures; std::printf ("  %-64s %s\n", what, ok ? "ok" : "FAIL"); }

static Params combo (int e, int r)
{
    Params p; p.exciter = (Exciter) e; p.resonator = (Resonator) r;
    p.vibratoDepth = 0.0f; p.bodyMix = 0.0f; p.stiffness = 0.0f; p.noise = 0.0f;
    return p;
}

// level of a sinusoid at f in x[start, start + n)
static double toneLevel (const std::vector<float>& x, int start, int n, double f, double fs)
{
    std::complex<double> s;
    for (int i = 0; i < n; ++i)
        s += (double) x[(size_t) (start + i)] * (0.5 - 0.5 * std::cos (2.0 * 3.14159265358979 * i / n)) * std::polar (1.0, -2.0 * 3.14159265358979 * f * i / fs);
    return std::abs (s) / n + 1e-15;
}

// nearest partial actually sounding around f
static double measuredPeak (const std::vector<float>& x, int start, int n, double f, double fs)
{
    double best = f, top = 0;
    for (double c = -50.0; c <= 50.0; c += 1.0)
    {
        const double g = f * std::exp2 (c / 1200.0), l = toneLevel (x, start, n, g, fs);
        if (l > top) { top = l; best = g; }
    }
    return best;
}

int main()
{
    const double fs = 48000.0;
    const int note = 57;
    auto view = std::make_unique<ModelView> (fs);
    auto partialNear = [] (const ModelViewData& d, float ratio)
    {
        Partial best; best.ratio = -99.0f;
        for (const auto& p : d.partials) if (std::fabs (p.ratio - ratio) < std::fabs (best.ratio - ratio)) best = p;
        return best;
    };

    std::printf ("== Partials against the engine's sound (plucked) ==\n");
    for (int r = 0; r < kNumResonators; ++r)
        for (float stiffness : { 0.0f, 0.5f })
        {
            Params p = combo (0, r); p.stiffness = stiffness; p.tone = 0.95f; p.damping = 0.3f; p.decay = 4.0f; p.position = 0.35f;
            const auto d = view->analyse (p, note, 0.8f);
            auto eng = std::make_unique<Engine>(); eng->prepare (fs, 256); eng->setParams (p);
            const int n = 256 * 300;
            std::vector<float> L ((size_t) n), R ((size_t) n);
            eng->noteOn (note, 0.8f);
            for (int i = 0; i < n; i += 256) eng->render (&L[(size_t) i], &R[(size_t) i], 256);

            double worstCents = 0, worstRing = 1; int compared = 0;
            for (const auto& part : d.partials)
            {
                if (part.ratio > 12.5f || part.level < -30.0f || part.ring < 0.15f) continue;
                const double f = part.ratio * d.noteHz;
                const int win = 8192, a = 2400;
                worstCents = std::max (worstCents, std::fabs (1200.0 * std::log2 (measuredPeak (L, a, win, f, fs) / f)));
                const int gap = (int) (std::min (0.5, 0.4 * (double) part.ring) * fs);
                const double drop = 20.0 * std::log10 (toneLevel (L, a, win, f, fs) / toneLevel (L, a + gap, win, f, fs));
                const double ratio = 60.0 * gap / fs / drop / part.ring;
                worstRing = std::max (worstRing, std::max (ratio, 1.0 / ratio));
                ++compared;
            }
            std::printf ("  resonator %d, stiffness %.1f: %d partials compared, worst tuning %.0f cents, worst ring time x%.2f", r, stiffness, compared, worstCents, worstRing);
            const bool ok = compared >= 3 && worstCents <= 4.0 && worstRing > 0.0 && worstRing < 1.25;
            if (! ok) ++failures;
            std::printf ("  %s\n", ok ? "ok" : "FAIL");
        }

    std::printf ("== Controls ==\n");
    {
        Params p = combo (0, 0);
        auto level = [&] (const Params& q, float ratio) { return partialNear (view->analyse (q, note, 0.8f), ratio).level; };
        auto ring  = [&] (const Params& q, float ratio) { return partialNear (view->analyse (q, note, 0.8f), ratio).ring; };
        auto q = p; q.position = 1.0f;
        check (level (q, 2.0f) < level (q, 1.0f) - 20.0f && level (q, 3.0f) > level (q, 1.0f) - 12.0f, "Position in the middle: every other partial gone");
        q = p; q.damping = 0.9f; auto q2 = p; q2.damping = 0.1f;
        check (level (q, 12.0f) < level (q2, 12.0f) - 6.0f && ring (q, 12.0f) < 0.5f * ring (q2, 12.0f), "Damping: high partials weaker and shorter");
        q = p; q.decay = 8.0f; q2 = p; q2.decay = 2.0f;
        check (std::fabs (ring (q, 1.0f) / ring (q2, 1.0f) - 4.0f) < 0.4f, "Decay: ring time follows the knob");
        q = p; q.stiffness = 0.7f;
        float stretch = 0; for (const auto& a : view->analyse (q, note, 0.8f).partials) stretch = std::max (stretch, std::fabs (a.ratio - std::round (a.ratio)));
        check (stretch > 0.2f, "Stiffness: partials leave the harmonic grid");
        q = p; q.strange = 0.6f; stretch = 0;
        for (const auto& a : view->analyse (q, note, 0.8f).partials) stretch = std::max (stretch, std::fabs (a.ratio - std::round (a.ratio)));
        check (stretch > 0.2f, "Strange: partials leave the harmonic grid");
        const auto cyl = view->analyse (combo (2, 1), note, 0.8f);
        check (std::fabs (cyl.partials[0].ratio - 1.0f) < 0.05f && std::fabs (cyl.partials[1].ratio - 3.0f) < 0.15f, "Cylindrical tube: odd partials only");

        auto width = [&] (const Params& a) { const auto& d = view->analyse (a, note, 0.8f); double e = 0, m = 0; for (size_t i = 0; i < d.excitation.size(); ++i) { const double s = (double) d.excitation[i] * d.excitation[i]; e += s; m += s * (double) i; } return m / e; };
        q = p; q.tone = 0.1f; q2 = p; q2.tone = 0.9f;
        check (width (q) > 3.0 * width (q2), "Hardness: soft picks are wider");
        q = p; q.exSample = (int) ExSample::GuitarBody; q.exSampleLevel = 1.0f; q2 = q; q2.exSampleLength = 0.02f;
        const float full = view->analyse (q, note, 0.8f).windowSeconds, cut = view->analyse (q2, note, 0.8f).windowSeconds;
        check (cut <= 0.021f && full > cut, "Sample Length: shorter");
        std::vector<float> ramp (4800); for (size_t i = 0; i < ramp.size(); ++i) ramp[i] = std::sin (0.05f * (float) i);
        view->setUserSample (ramp); q.exSample = (int) ExSample::User;
        check (std::fabs (view->analyse (q, note, 0.8f).windowSeconds - 0.1f) < 0.001f, "User Sample is shown");
        view->setUserSample ({});
        q = combo (4, 3); q.attack = 0.4f;
        const auto slow = view->analyse (q, note, 0.8f);
        double early = 0, late = 0; for (int i = 0; i < 2400; ++i) { early += std::fabs (slow.excitation[(size_t) i + 2400]); late += std::fabs (slow.excitation[(size_t) (slow.steadyStart - 2400 + i)]); }
        check (slow.sustained && slow.windowSeconds >= 0.45f && early < late, "Attack: the breath builds up");
        const auto first = view->analyse (combo (1, 0), 45, 0.7f); view->analyse (combo (3, 4), 70, 1.0f);
        check (first.excitation == view->analyse (combo (1, 0), 45, 0.7f).excitation, "same settings, same picture");
    }

    std::printf ("== Everything, everywhere ==\n");
    {
        bool ok = true; double slowest = 0; int n = 0; float peaks[kNumExciters] = {};
        std::vector<Params> all;
        for (const auto& preset : factoryPresets()) all.push_back (preset.params);
        for (int e = 0; e < kNumExciters; ++e) for (int r = 0; r < kNumResonators; ++r)
            for (float s : { 0.0f, 0.5f, 1.0f }) { Params p; p.exciter = (Exciter) e; p.resonator = (Resonator) r; p.strange = s; p.buzz = s; all.push_back (p); }
        for (const auto& p : all)
            for (int k : { 24, 57, 96 })
            {
                const auto t = std::chrono::steady_clock::now();
                const auto& d = view->analyse (p, k, 1.0f);
                slowest = std::max (slowest, std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - t).count()); ++n;
                ok = ok && ! d.partials.empty() && d.spectrum.size() == (size_t) ModelViewData::kSpectrumPoints && d.windowSeconds > 0.0f
                        && (size_t) (d.windowSeconds * fs) <= d.excitation.size() + 1u && (size_t) (d.steadyStart + d.steadyLength) <= d.excitation.size();
                for (float v : d.excitation) { ok = ok && std::isfinite (v); if (k == 57) peaks[(int) p.exciter] = std::max (peaks[(int) p.exciter], std::fabs (v)); }
                for (float v : d.spectrum) ok = ok && std::isfinite (v) && v <= 0.0f;
                for (const auto& a : d.partials) ok = ok && std::isfinite (a.level) && a.level <= 0.0f && a.ring > 0.0f && a.ratio > 0.0f;
            }
        std::printf ("  %d pictures, slowest %.1f ms; excitation peaks %.2f %.2f %.2f %.2f %.2f\n", n, slowest, peaks[0], peaks[1], peaks[2], peaks[3], peaks[4]);
        check (ok, "all presets and pairings at low, middle and high notes");

        // a voice that blows up is silenced by the engine: held blown and bowed notes must live on
        bool alive = true;
        for (const auto& preset : factoryPresets())
            for (int k = 24; k <= 105; k += 9)
            {
                if (preset.params.exciter == Exciter::Pluck) continue;
                auto eng = std::make_unique<Engine>(); eng->prepare (fs, 256); eng->setParams (preset.params);
                float L[256], R[256];
                eng->noteOn (k, 1.0f);
                for (int b = 0; b < 40; ++b) eng->render (L, R, 256);
                if (eng->activeVoiceCount() == 0) { alive = false; std::printf ("  %s dies at note %d\n", preset.name, k); }
            }
        check (alive, "no preset blows up anywhere on the keyboard");
    }
    std::printf (failures ? "FAILED (%d)\n" : "PASSED (%d failures)\n", failures);
    return failures ? 1 : 0;
}
