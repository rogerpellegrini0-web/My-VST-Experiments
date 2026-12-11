// Filament - waveguide physical modeling synth
#include "ExciterSamples.h"

namespace filament
{

namespace
{
    struct Mode { float freq, t60, amp; };

    // Synthesis helpers. Everything is deterministic (fixed noise seeds).
    struct Gen
    {
        double fs;
        std::vector<float> x;

        Gen (double sampleRate, float seconds) : fs (sampleRate), x ((size_t) std::max (8, (int) (seconds * sampleRate)), 0.0f) {}
        int   n() const noexcept { return (int) x.size(); }
        float t (int i) const noexcept { return (float) i / (float) fs; }

        // a raised-cosine pulse of `width` seconds starting at `start`
        void pulse (float start, float width, float amp)
        {
            const int a = (int) (start * fs), w = std::max (2, (int) (width * fs));
            for (int i = 0; i < w && a + i < n(); ++i)
                x[(size_t) (a + i)] += amp * (0.5f - 0.5f * std::cos (kTwoPi * (float) i / (float) w));
        }

        // decaying noise (exponential envelope with a short linear attack)
        void noise (float attack, float t60, float amp, uint32_t seed)
        {
            Noise nz (seed);
            for (int i = 0; i < n(); ++i)
            {
                const float tt = t (i);
                const float env = std::min (1.0f, tt / std::max (1e-4f, attack)) * std::pow (10.0f, -3.0f * tt / t60);
                x[(size_t) i] += amp * env * nz.next();
            }
        }

        // damped sinusoids (the impulse response of resonant modes), struck at `start`
        void modes (const Mode* m, int count, float start = 0.0f)
        {
            const int a = (int) (start * fs);
            for (int k = 0; k < count; ++k)
            {
                if (m[k].freq >= 0.45f * (float) fs) continue;
                const float w = kTwoPi * m[k].freq / (float) fs;
                const float r = std::pow (10.0f, -3.0f / (m[k].t60 * (float) fs));
                float g = m[k].amp;
                for (int i = a; i < n(); ++i)
                {
                    x[(size_t) i] += g * std::sin (w * (float) (i - a));
                    g *= r;
                    if (std::fabs (g) < 1e-5f * std::fabs (m[k].amp)) break;
                }
            }
        }

        void lowpass (float hz)   // one pole
        {
            const float p = std::exp (-kTwoPi * hz / (float) fs);
            float z = 0.0f;
            for (auto& v : x) { z = (1.0f - p) * v + p * z; v = z; }
        }
        void highpass (float hz)
        {
            const float p = std::exp (-kTwoPi * hz / (float) fs);
            float z = 0.0f;
            for (auto& v : x) { z = (1.0f - p) * v + p * z; v -= z; }
        }
        void bandpass (float hz, float q)
        {
            BandPass bp; bp.setup (fs, hz, q);
            for (auto& v : x) v = bp.process (v);
        }
        // convolve with a short excitation-shaped sequence: feeds this signal through modes
        void throughModes (const Mode* m, int count)
        {
            std::vector<float> in = x;
            std::fill (x.begin(), x.end(), 0.0f);
            for (int k = 0; k < count; ++k)
            {
                if (m[k].freq >= 0.45f * (float) fs) continue;
                // two-pole resonator (impulse response = damped sinusoid)
                const float w = kTwoPi * m[k].freq / (float) fs;
                const float r = std::pow (10.0f, -3.0f / (m[k].t60 * (float) fs));
                const float a1 = -2.0f * r * std::cos (w), a2 = r * r;
                const float b = m[k].amp * std::sin (w);
                float y1 = 0.0f, y2 = 0.0f;
                for (int i = 0; i < n(); ++i)
                {
                    const float y = b * in[(size_t) i] - a1 * y1 - a2 * y2;
                    y2 = y1; y1 = y;
                    x[(size_t) i] += y;
                }
            }
        }
        // fades the last `seconds` out, removes DC, normalises the peak to 1
        std::vector<float> finish (float fadeSeconds)
        {
            float mean = 0.0f;
            for (float v : x) mean += v;
            mean /= (float) n();
            for (auto& v : x) v -= mean;
            const int f = std::min (n() - 1, (int) (fadeSeconds * fs));
            for (int i = 0; i < f; ++i)
                x[(size_t) (n() - 1 - i)] *= 0.5f - 0.5f * std::cos (kPi * (float) i / (float) f);
            float peak = 1e-9f;
            for (float v : x) peak = std::max (peak, std::fabs (v));
            for (auto& v : x) v /= peak;
            return std::move (x);
        }
    };

    std::vector<float> makePick (double fs)
    {
        Gen g (fs, 0.03f);
        g.pulse (0.0f, 0.00025f, 1.0f);                 // the plectrum's click
        Gen s (fs, 0.03f);
        s.noise (0.0005f, 0.012f, 0.5f, 101);           // scrape along the string winding
        s.highpass (1500.0f);
        for (int i = 0; i < g.n(); ++i) g.x[(size_t) i] += s.x[(size_t) i];
        static constexpr Mode ring[] = { { 2300.0f, 0.01f, 0.25f } };
        g.modes (ring, 1);
        return g.finish (0.005f);
    }

    std::vector<float> makeFinger (double fs)
    {
        Gen g (fs, 0.03f);
        g.pulse (0.0f, 0.004f, 1.0f);                   // soft flesh: a wide, smooth push
        g.noise (0.001f, 0.008f, 0.08f, 202);
        g.lowpass (2500.0f);
        return g.finish (0.008f);
    }

    std::vector<float> makeFeltHammer (double fs)
    {
        Gen g (fs, 0.06f);
        // felt compresses: the force rises slowly, then snaps back
        const int w = (int) (0.0025f * fs);
        for (int i = 0; i < w; ++i)
        {
            const float u = (float) i / (float) w;
            g.x[(size_t) i] += std::pow (std::sin (kPi * u), 1.5f) * (1.0f - 0.4f * u);
        }
        static constexpr Mode thump[] = { { 95.0f, 0.04f, 0.15f }, { 210.0f, 0.03f, 0.1f } };
        g.modes (thump, 2);
        g.noise (0.0003f, 0.02f, 0.04f, 303);
        g.lowpass (4000.0f);
        return g.finish (0.02f);
    }

    std::vector<float> makeWoodMallet (double fs)
    {
        Gen g (fs, 0.12f);
        g.pulse (0.0f, 0.0008f, 0.6f);
        static constexpr Mode wood[] = { { 350.0f, 0.06f, 0.6f }, { 960.0f, 0.04f, 0.45f }, { 1850.0f, 0.025f, 0.3f },
                                         { 3100.0f, 0.015f, 0.2f } };
        g.modes (wood, 4);
        return g.finish (0.03f);
    }

    std::vector<float> makeMetalTap (double fs)
    {
        Gen g (fs, 0.35f);
        g.pulse (0.0f, 0.0002f, 0.8f);
        static constexpr Mode metal[] = { { 1210.0f, 0.30f, 0.5f }, { 2770.0f, 0.22f, 0.45f }, { 4150.0f, 0.18f, 0.3f },
                                          { 5430.0f, 0.15f, 0.3f }, { 7980.0f, 0.10f, 0.2f }, { 10600.0f, 0.07f, 0.12f } };
        g.modes (metal, 6);
        return g.finish (0.1f);
    }

    std::vector<float> makeGuitarBody (double fs)
    {
        Gen g (fs, 0.30f);
        g.pulse (0.0f, 0.0004f, 1.0f);                  // the pick
        g.noise (0.0002f, 0.006f, 0.3f, 404);
        // acoustic guitar body: Helmholtz air mode, top plate modes, higher plate modes
        static constexpr Mode body[] = {
            { 98.0f, 0.12f, 1.0f },  { 196.0f, 0.10f, 0.8f }, { 228.0f, 0.08f, 0.5f }, { 390.0f, 0.07f, 0.5f },
            { 475.0f, 0.06f, 0.45f }, { 560.0f, 0.05f, 0.4f }, { 820.0f, 0.04f, 0.35f }, { 1080.0f, 0.03f, 0.3f },
            { 1480.0f, 0.025f, 0.25f }, { 2200.0f, 0.02f, 0.2f }, { 3300.0f, 0.012f, 0.15f } };
        g.throughModes (body, 11);
        return g.finish (0.08f);
    }

    std::vector<float> makeViolinBody (double fs)
    {
        Gen g (fs, 0.20f);
        g.pulse (0.0f, 0.0003f, 1.0f);
        // violin: A0 air mode, CBR, B1- / B1+ corpus modes and the "bridge hill" near 2.5 kHz
        static constexpr Mode body[] = {
            { 275.0f, 0.06f, 0.6f }, { 405.0f, 0.05f, 0.5f }, { 460.0f, 0.05f, 0.9f }, { 540.0f, 0.045f, 0.9f },
            { 700.0f, 0.03f, 0.4f }, { 1000.0f, 0.025f, 0.35f }, { 2300.0f, 0.012f, 0.6f }, { 2600.0f, 0.012f, 0.6f },
            { 3100.0f, 0.01f, 0.35f }, { 4200.0f, 0.008f, 0.2f } };
        g.throughModes (body, 10);
        return g.finish (0.05f);
    }

    std::vector<float> makeSoundboard (double fs)
    {
        Gen g (fs, 0.50f);
        // felt hammer
        const int w = (int) (0.002f * fs);
        for (int i = 0; i < w; ++i) g.x[(size_t) i] += std::pow (std::sin (kPi * (float) i / (float) w), 1.5f);
        // a dense, irregular set of soundboard modes (fixed pseudo-random spacing)
        Mode m[40];
        Noise nz (505);
        float f = 55.0f;
        for (int k = 0; k < 40; ++k)
        {
            f *= 1.09f + 0.06f * nz.next();
            m[k] = { f, 0.45f * std::pow (0.93f, (float) k) + 0.03f, 0.6f / std::sqrt (1.0f + (float) k * 0.3f) };
        }
        g.throughModes (m, 40);
        g.lowpass (6000.0f);
        return g.finish (0.15f);
    }

    std::vector<float> makeBreathChiff (double fs)
    {
        Gen g (fs, 0.08f);
        g.noise (0.004f, 0.05f, 1.0f, 606);
        g.bandpass (2200.0f, 0.8f);
        Gen low (fs, 0.08f);
        low.noise (0.006f, 0.04f, 0.5f, 607);
        low.bandpass (700.0f, 1.2f);
        for (int i = 0; i < g.n(); ++i) g.x[(size_t) i] += low.x[(size_t) i];
        return g.finish (0.02f);
    }

    std::vector<float> makeBowScrape (double fs)
    {
        Gen g (fs, 0.12f);
        // irregular stick-slip catches: a train of small pulses with jittered spacing
        Noise nz (707);
        float pos = 0.0f;
        while (pos < 0.11f)
        {
            const float env = std::min (1.0f, pos / 0.01f) * std::pow (10.0f, -3.0f * pos / 0.12f);
            g.pulse (pos, 0.0003f, env * (0.6f + 0.4f * nz.next()));
            pos += 0.0012f + 0.0018f * (0.5f + 0.5f * nz.next());
        }
        Gen hiss (fs, 0.12f);
        hiss.noise (0.005f, 0.08f, 0.3f, 708);
        hiss.highpass (2000.0f);
        for (int i = 0; i < g.n(); ++i) g.x[(size_t) i] += hiss.x[(size_t) i];
        return g.finish (0.03f);
    }

    std::vector<float> makeTongueSlap (double fs)
    {
        Gen g (fs, 0.05f);
        g.pulse (0.0f, 0.0015f, -1.0f);                 // the reed pulled off the tongue...
        g.pulse (0.0015f, 0.0006f, 0.8f);               // ...and slapping back
        static constexpr Mode pop[] = { { 140.0f, 0.03f, 0.4f }, { 900.0f, 0.015f, 0.3f } };
        g.modes (pop, 2, 0.0015f);
        return g.finish (0.01f);
    }
}

void ExciterSampleLibrary::build (double sampleRate)
{
    if (std::fabs (sampleRate - builtRate) < 1e-6) return;
    builtRate = sampleRate;
    auto& t = tables;
    // trims (dB) measured through a plucked string so each sits near the level of the
    // standard pick burst (the body samples carry much more energy than a click)
    auto put = [&t, sampleRate] (ExSample id, std::vector<float> (*make) (double), float trimDb)
    {
        auto v = make (sampleRate);
        const float g = std::pow (10.0f, trimDb / 20.0f);
        for (auto& x : v) x *= g;
        t[(size_t) id] = std::move (v);
    };
    put (ExSample::Pick,        makePick,        6.5f);
    put (ExSample::Finger,      makeFinger,     -3.0f);
    put (ExSample::FeltHammer,  makeFeltHammer, -3.7f);
    put (ExSample::WoodMallet,  makeWoodMallet, -1.6f);
    put (ExSample::MetalTap,    makeMetalTap,    4.6f);
    put (ExSample::GuitarBody,  makeGuitarBody, -4.7f);
    put (ExSample::ViolinBody,  makeViolinBody, -5.4f);
    put (ExSample::Soundboard,  makeSoundboard,  2.9f);
    put (ExSample::BreathChiff, makeBreathChiff, 2.4f);
    put (ExSample::BowScrape,   makeBowScrape,  -1.7f);
    put (ExSample::TongueSlap,  makeTongueSlap, -5.6f);
}

SampleRef ExciterSampleLibrary::get (ExSample s) const noexcept
{
    if (s == ExSample::User) return user;
    const int i = (int) s;
    if (i <= 0 || i >= kNumExSamples) return {};
    const auto& v = tables[(size_t) i];
    return { v.data(), (int) v.size() };
}

} // namespace filament
