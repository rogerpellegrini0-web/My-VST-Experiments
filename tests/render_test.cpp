// Offline test renderer for the Filament DSP engine (no JUCE needed).
//
//  * checks tuning of every model across the keyboard and at several sample rates
//  * checks that voices finish after release and that output stays finite / bounded
//  * writes demo WAV files so the models can be auditioned without a DAW
//
// Usage: filament_render_test [output_dir]
#include "../dsp/Engine.h"
#include "../dsp/Presets.h"
#include "../dsp/SympatheticEffect.h"

#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <functional>
#include <random>
#include <string>
#include <vector>

using namespace filament;

static const char* kExcNames[] = { "pluck", "bow", "reed", "lips", "jet" };
static const char* kResNames[] = { "string", "cyl", "cone", "open", "horn", "drum", "bell", "gong" };

// The classic pairings must be in tune across the keyboard; every other pairing must be
// stable and is reported for information.
static bool isClassic (int e, int r)
{
    return (e == 0 && r < 5) || (e == 1 && r == 0) || (e == 2 && (r == 1 || r == 2)) || (e == 3 && r == 4) || (e == 4 && r == 3);
}

static Params comboParams (int e, int r)
{
    Params p;
    p.exciter = (Exciter) e;
    p.resonator = (Resonator) r;
    return p;
}

static void writeWav (const std::string& path, const std::vector<float>& L, const std::vector<float>& R, int fs)
{
    std::ofstream f (path, std::ios::binary);
    auto u32 = [&] (uint32_t v) { f.write ((const char*) &v, 4); };
    auto u16 = [&] (uint16_t v) { f.write ((const char*) &v, 2); };
    const uint32_t frames = (uint32_t) L.size();
    f.write ("RIFF", 4); u32 (36 + frames * 4); f.write ("WAVE", 4);
    f.write ("fmt ", 4); u32 (16); u16 (1); u16 (2); u32 ((uint32_t) fs); u32 ((uint32_t) fs * 4); u16 (4); u16 (16);
    f.write ("data", 4); u32 (frames * 4);
    for (uint32_t i = 0; i < frames; ++i)
    {
        int16_t l = (int16_t) std::lround (clampf (L[i], -1.0f, 1.0f) * 32767.0f);
        int16_t r = (int16_t) std::lround (clampf (R[i], -1.0f, 1.0f) * 32767.0f);
        f.write ((const char*) &l, 2); f.write ((const char*) &r, 2);
    }
}

// YIN fundamental-frequency estimate. The analysis copy is low-passed (two one-pole stages
// at 3 kHz) so very bright sounds (ff brass, buzz) don't produce octave errors; this does
// not change the measured period.
static double estimatePitch (const float* xIn, int n, double fs)
{
    std::vector<float> lp ((size_t) n);
    {
        const double r = std::exp (-2.0 * (double) kPi * 3000.0 / fs);
        double z1 = 0, z2 = 0;
        for (int i = 0; i < n; ++i) { z1 = (1 - r) * xIn[i] + r * z1; z2 = (1 - r) * z1 + r * z2; lp[(size_t) i] = (float) z2; }
    }
    const float* x = lp.data();
    const int tauMin = (int) (fs / 4500.0), tauMax = std::min (n / 2, (int) (fs / 35.0));
    const int W = n - tauMax - 1;   // the longest lag read is tauMax + 1
    std::vector<double> d ((size_t) tauMax + 2, 0.0), c ((size_t) tauMax + 2, 1.0);
    for (int tau = 1; tau <= tauMax + 1; ++tau)
    {
        double s = 0.0;
        for (int j = 0; j < W; ++j) { const double e = x[j] - x[j + tau]; s += e * e; }
        d[(size_t) tau] = s;
    }
    double run = 0.0;
    for (int tau = 1; tau <= tauMax + 1; ++tau)
    {
        run += d[(size_t) tau];
        c[(size_t) tau] = run > 0 ? d[(size_t) tau] * tau / run : 1.0;
    }
    int best = -1;
    for (int tau = std::max (2, tauMin); tau < tauMax; ++tau)
        if (c[(size_t) tau] < 0.12 && c[(size_t) tau] <= c[(size_t) tau - 1] && c[(size_t) tau] <= c[(size_t) tau + 1]) { best = tau; break; }
    if (best < 0)
    {
        best = std::max (2, tauMin);
        for (int tau = best; tau < tauMax; ++tau) if (c[(size_t) tau] < c[(size_t) best]) best = tau;
    }
    const double a = c[(size_t) best - 1], b = c[(size_t) best], cc = c[(size_t) best + 1];
    const double den = a - 2 * b + cc;
    const double shift = std::fabs (den) > 1e-12 ? 0.5 * (a - cc) / den : 0.0;
    return fs / (best + shift);
}

struct Render { std::vector<float> L, R; };

static Render renderNote (Engine& e, int note, float vel, double fs, double holdSec, double tailSec)
{
    Render r;
    const int block = 256;
    const int hold = (int) (holdSec * fs), total = hold + (int) (tailSec * fs);
    r.L.resize ((size_t) total); r.R.resize ((size_t) total);
    e.noteOn (note, vel);
    for (int pos = 0; pos < total; pos += block)
    {
        const int n = std::min (block, total - pos);
        if (pos <= hold && pos + n > hold) e.noteOff (note);
        e.render (r.L.data() + pos, r.R.data() + pos, n);
    }
    return r;
}

static bool allFinite (const std::vector<float>& v)
{
    for (float s : v) if (! std::isfinite (s)) return false;
    return true;
}

static float peakOf (const std::vector<float>& v, size_t a = 0, size_t b = SIZE_MAX)
{
    float p = 0; b = std::min (b, v.size());
    for (size_t i = a; i < b; ++i) p = std::max (p, std::fabs (v[i]));
    return p;
}

int main (int argc, char** argv)
{
    const std::string outDir = argc > 1 ? argv[1] : ".";
    // `filament_render_test <dir> <part> <parts>` runs every parts-th section only, so that the
    // suite can be spread over several processes; without them it runs everything
    const bool split = argc == 4;
    const bool verbose = argc == 3;
    const int part = split ? std::atoi (argv[2]) : 0, parts = split ? std::max (1, std::atoi (argv[3])) : 1;
    int section = 0;
    auto inThisPart = [&] { return section++ % parts == part; };
    int failures = 0;

    // ---------------------------------------------------------------- tuning
    if (inThisPart())
    {
    std::printf ("== Tuning, classic pairings (cents error) ==\n");
    const int notes[] = { 28, 40, 52, 64, 76, 88, 96 };
    for (double fs : { 44100.0, 48000.0, 96000.0 })
    {
        for (int e = 0; e < kNumExciters; ++e)
        for (int r = 0; r < kNumResonators; ++r)
        {
            if (! isClassic (e, r)) continue;
            std::printf ("fs=%6.0f %-5s/%-6s", fs, kExcNames[e], kResNames[r]);
            for (int note : notes)
            {
                Engine eng;
                eng.prepare (fs, 512);
                Params p = comboParams (e, r);
                p.vibratoDepth = 0.0f;
                p.bodyMix = 0.0f;
                p.decay = 8.0f;
                eng.setParams (p);
                const bool pluck = e == 0;
                Render rr = renderNote (eng, note, 0.8f, fs, 1.2, 0.0);
                const int start = (int) ((pluck ? 0.15 : 0.6) * fs);
                const int len   = (int) (0.4 * fs);
                const double f0 = estimatePitch (rr.L.data() + start, len, fs);
                const double expected = 440.0 * std::pow (2.0, (note - 69) / 12.0);
                const double cents = 1200.0 * std::log2 (f0 / expected);
                const float level = peakOf (rr.L, (size_t) start, (size_t) (start + len));
                const bool silent = level < 1e-3f;
                // Winds overblow / can't speak at the very extremes of the keyboard; only the
                // mid range is a hard requirement for them.
                const bool required = pluck || e == 1 || (note >= 40 && note <= 88);
                const bool bad = ! allFinite (rr.L) || (required && (silent || std::fabs (cents) > 10.0));
                if (bad) ++failures;
                if (silent) std::printf (" %3d:silent%s", note, bad ? "!" : " ");
                else        std::printf (" %3d:%+6.1f%s", note, cents, bad ? "!" : " ");
            }
            std::printf ("\n");
        }
    }
    }

    // ---------------------------------------------------------------- full matrix
    if (inThisPart())
    {
    std::printf ("\n== All pairings at 48 kHz: cents error @ A2/A3/A4, RMS (dBFS) @ A3 ==\n");
    std::printf ("%-12s", "");
    for (int r = 0; r < kNumResonators; ++r) std::printf ("| %-29s", kResNames[r]);
    std::printf ("\n");
    float rmsTable[kNumExciters][kNumResonators] {};
    for (int e = 0; e < kNumExciters; ++e)
    {
        std::printf ("%-12s", kExcNames[e]);
        for (int r = 0; r < kNumResonators; ++r)
        {
            char cell[64]; int pos = 0;
            for (int note : { 45, 57, 69 })
            {
                Engine eng; eng.prepare (48000.0, 512);
                Params p = comboParams (e, r); p.vibratoDepth = 0; p.bodyMix = 0;
                eng.setParams (p);
                Render rr = renderNote (eng, note, 0.8f, 48000.0, 1.0, 0.0);
                if (! allFinite (rr.L)) ++failures;
                const int start = (int) ((e == 0 ? 0.1 : 0.5) * 48000), len = 19200;
                double rms = 0; for (int i = start; i < start + len; ++i) rms += (double) rr.L[(size_t) i] * rr.L[(size_t) i];
                rms = std::sqrt (rms / len);
                const double expected = 440.0 * std::pow (2.0, (note - 69) / 12.0);
                const double c = 1200.0 * std::log2 (estimatePitch (rr.L.data() + start, len, 48000.0) / expected);
                if (note == 57) rmsTable[e][r] = (float) rms;
                if (rms < 1e-4) pos += std::snprintf (cell + pos, sizeof (cell) - (size_t) pos, "   --  ");
                else            pos += std::snprintf (cell + pos, sizeof (cell) - (size_t) pos, "%+6.0f ", std::fabs (c) > 9999 ? 9999.0 : c);
            }
            std::snprintf (cell + pos, sizeof (cell) - (size_t) pos, "%5.1f", 20 * std::log10 (rmsTable[e][r] + 1e-9));
            std::printf ("| %-29s", cell);
        }
        std::printf ("\n");
    }
    if (verbose)
    {
        std::printf ("\nGain trims for -18 dBFS RMS (multiply into kComboGain):\n");
        for (int e = 0; e < kNumExciters; ++e)
        {
            std::printf ("  {");
            for (int r = 0; r < kNumResonators; ++r)
                std::printf (" %5.2ff,", rmsTable[e][r] > 1e-4f ? 0.1259f / rmsTable[e][r] : 1.0f);
            std::printf (" },   // %s\n", kExcNames[e]);
        }
    }
    }

    // ---------------------------------------------------------------- release / levels
    if (inThisPart())
    {
    std::printf ("\n== Voice release (48 kHz, A3) ==\n");
    for (int e = 0; e < kNumExciters; ++e)
    for (int r = 0; r < kNumResonators; ++r)
    {
        Engine eng; eng.prepare (48000.0, 512);
        eng.setParams (comboParams (e, r));
        Render rr = renderNote (eng, 57, 0.8f, 48000.0, 1.0, 4.0);
        const bool bad = ! allFinite (rr.L) || eng.activeVoiceCount() != 0;
        if (bad) { ++failures; std::printf ("%s/%s: voices left %d FAIL\n", kExcNames[e], kResNames[r], eng.activeVoiceCount()); }
    }
    std::printf ("all pairings checked\n");
    }

    // ---------------------------------------------------------------- stress
    if (inThisPart())
    {
    std::printf ("\n== Stress: 400 random notes per exciter, random resonators + extreme params ==\n");
    for (int e = 0; e < kNumExciters; ++e)
    {
        Engine eng; eng.prepare (48000.0, 512);
        std::mt19937 rng (1234 + e);
        std::uniform_real_distribution<float> u (0.0f, 1.0f);
        Params p = comboParams (e, 0);
        std::vector<float> L (512), R (512);
        bool finite = true; float pk = 0;
        for (int b = 0; b < 4000; ++b)
        {
            if (b % 10 == 0)
            {
                p.resonator = (Resonator) std::min (kNumResonators - 1, (int) (u (rng) * kNumResonators));
                p.tone = u (rng); p.shape = u (rng); p.position = u (rng); p.pressure = u (rng); p.noise = u (rng);
                p.damping = u (rng); p.stiffness = u (rng); p.decay = 0.1f + 30 * u (rng);
                p.attack = 0.001f + u (rng); p.release = 0.01f + 3 * u (rng);
                p.vibratoDepth = u (rng); p.bodyMix = u (rng); p.bodySize = u (rng);
                p.strange = u (rng) < 0.3f ? 0.0f : u (rng); p.atToStrange = u (rng);
                p.buzz = u (rng) < 0.5f ? 0.0f : u (rng);
                p.symMix = u (rng) < 0.5f ? 0.0f : u (rng); p.symDecay = 0.5f + 19.5f * u (rng);
                p.symKey = (int) (u (rng) * 12) % 12; p.symTuning = (int) (u (rng) * 5) % 5;
                p.voiceMode = (VoiceMode) std::min (2, (int) (u (rng) * 3)); p.glide = u (rng) * 0.3f;
                eng.setParams (p);
                eng.setChannelPressure (u (rng));
                eng.setPitchBend (u (rng) * 2 - 1);
                eng.setModWheel (u (rng));
                eng.noteOn (24 + (int) (u (rng) * 84), 0.05f + u (rng) * 0.95f);
                if (u (rng) < 0.6f) eng.noteOff (24 + (int) (u (rng) * 84));
                if (u (rng) < 0.05f) eng.allNotesOff();
            }
            eng.render (L.data(), R.data(), 512);
            finite = finite && allFinite (L) && allFinite (R);
            pk = std::max (pk, peakOf (L));
        }
        if (! finite) ++failures;
        std::printf ("%-6s finite %s  peak %.3f\n", kExcNames[e], finite ? "yes" : "NO", pk);
    }
    }

    // ---------------------------------------------------------------- playing modes
    if (inThisPart())
    {
    std::printf ("\n== Mono / legato / glide / expression ==\n");
    {
        const double fs = 48000.0;
        auto pitchAt = [&] (const std::vector<float>& x, double t) {
            return 1200.0 * std::log2 (estimatePitch (x.data() + (int) (t * fs), (int) (0.12 * fs), fs) / 220.0);   // cents re A3
        };
        auto rmsAt = [&] (const std::vector<float>& x, double t0, double t1) {
            double r = 0; for (int i = (int) (t0 * fs); i < (int) (t1 * fs); ++i) r += (double) x[(size_t) i] * x[(size_t) i];
            return std::sqrt (r / ((t1 - t0) * fs));
        };
        auto check = [&] (bool ok, const char* what) { if (! ok) ++failures; std::printf ("  %-58s %s\n", what, ok ? "ok" : "FAIL"); };

        // Script: A3 at 0 s, C4 at 0.6 s (overlapping), release C4 at 1.2 s, release A3 at 1.8 s.
        auto run = [&] (Params p, std::vector<float>& L, int& maxVoices, float pressure = -1.0f) {
            Engine eng; eng.prepare (fs, 512); eng.setParams (p);
            const int total = (int) (2.4 * fs);
            L.assign ((size_t) total, 0.0f); std::vector<float> R ((size_t) total);
            maxVoices = 0;
            if (pressure >= 0.0f) eng.setChannelPressure (pressure);
            for (int pos = 0; pos < total; pos += 256)
            {
                const double t = pos / fs;
                auto at = [&] (double when) { return when >= t && when < t + 256 / fs; };
                if (at (0.0)) eng.noteOn (57, 0.8f);
                if (at (0.6)) eng.noteOn (60, 0.8f);
                if (at (1.2)) eng.noteOff (60);
                if (at (1.8)) eng.noteOff (57);
                eng.render (L.data() + pos, R.data() + pos, std::min (256, total - pos));
                maxVoices = std::max (maxVoices, eng.activeVoiceCount());
            }
        };

        std::vector<float> L; int mv = 0;
        Params p = comboParams (2, 1);                 // reed / cylindrical
        p.vibratoDepth = 0; p.bodyMix = 0; p.attack = 0.05f;

        p.voiceMode = VoiceMode::Legato; run (p, L, mv);
        check (mv == 1, "legato: a single voice");
        check (std::fabs (pitchAt (L, 0.40)) < 10.0, "legato: first note A3");
        check (std::fabs (pitchAt (L, 0.95) - 300.0) < 10.0, "legato: slurs to C4");
        check (std::fabs (pitchAt (L, 1.50)) < 10.0, "legato: returns to held A3 on release");
        // no re-attack: level around the slur stays close to the sustained level
        check (rmsAt (L, 0.60, 0.65) > 0.5 * rmsAt (L, 0.45, 0.55), "legato: no gap / re-attack at the slur");

        p.glide = 0.3f; run (p, L, mv);
        const double mid = pitchAt (L, 0.66);
        check (mid > 30.0 && mid < 270.0, "glide 0.3 s: pitch is between the notes after 60 ms");
        check (std::fabs (pitchAt (L, 1.05) - 300.0) < 12.0, "glide 0.3 s: arrives at C4");

        p.glide = 0.0f; p.voiceMode = VoiceMode::Poly; run (p, L, mv);
        check (mv == 2, "poly: two voices for overlapping notes");

        // Aftertouch as breath: fully assigned, no pressure -> silent; full pressure -> sounds
        p.voiceMode = VoiceMode::Mono; p.atToBreath = 1.0f;
        run (p, L, mv, 0.0f);
        check (rmsAt (L, 0.3, 0.5) < 1e-3, "AT->Breath 100%, no pressure: silent");
        run (p, L, mv, 1.0f);
        check (rmsAt (L, 0.3, 0.5) > 0.03, "AT->Breath 100%, full pressure: sounds");
        run (p, L, mv, 0.7f);
        const double partial = rmsAt (L, 0.3, 0.5);
        run (p, L, mv, 1.0f);
        check (partial < rmsAt (L, 0.3, 0.5), "AT->Breath: more pressure, more sound");

        // Growl stays stable on every sustained exciter
        p.atToBreath = 0.0f; p.growl = 1.0f;
        bool ok = true;
        for (int e = 1; e < kNumExciters; ++e) for (int r = 0; r < kNumResonators; ++r)
        { p.exciter = (Exciter) e; p.resonator = (Resonator) r; run (p, L, mv); ok = ok && allFinite (L) && rmsAt (L, 0.3, 0.5) > 1e-3; }
        check (ok, "growl 100%: all sustained pairings finite and sounding");

        // Mono pluck re-plucks; legato pluck is a hammer-on (no new burst)
        p = comboParams (0, 0); p.vibratoDepth = 0; p.bodyMix = 0; p.voiceMode = VoiceMode::Mono;
        run (p, L, mv);
        const double monoLevel = rmsAt (L, 0.60, 0.65);
        p.voiceMode = VoiceMode::Legato; run (p, L, mv);
        check (std::fabs (pitchAt (L, 0.75) - 300.0) < 10.0, "legato pluck: hammer-on changes pitch");
        check (rmsAt (L, 0.60, 0.65) < monoLevel, "legato pluck: softer than a re-pluck");
    }
    }

    // ---------------------------------------------------------------- strange knob
    if (inThisPart())
    {
    std::printf ("\n== Strange knob ==\n");
    {
        const double fs = 48000.0;
        auto check = [&] (bool ok, const char* what) { if (! ok) ++failures; std::printf ("  %-58s %s\n", what, ok ? "ok" : "FAIL"); };

        // every pairing, every 10 %: stable, releases, level within a sane window
        bool stable = true, released = true, levelsOk = true;
        float lo = 0.0f, hi = -200.0f;
        for (int e = 0; e < kNumExciters; ++e)
        for (int r = 0; r < kNumResonators; ++r)
        for (int k = 0; k <= 10; ++k)
        {
            Engine eng; eng.prepare (fs, 512);
            Params p = comboParams (e, r); p.strange = (float) k / 10.0f; p.bodyMix = 0;
            eng.setParams (p);
            Render rr = renderNote (eng, 57, 0.8f, fs, 1.0, 4.0);
            stable = stable && allFinite (rr.L);
            released = released && eng.activeVoiceCount() == 0;
            double rms = 0; const int a = (int) (0.3 * fs), len = (int) (0.5 * fs);
            for (int i = a; i < a + len; ++i) rms += (double) rr.L[(size_t) i] * rr.L[(size_t) i];
            const float db = (float) (10.0 * std::log10 (rms / len + 1e-20));
            if (db > -60.0f) { lo = std::min (lo, db); hi = std::max (hi, db); }
            if (db > -3.0f) levelsOk = false;
            if (verbose && (db < -40.0f || db > -8.0f))
                std::printf ("    %s/%s strange %.1f: %.1f dB\n", kExcNames[e], kResNames[r], p.strange, db);
        }
        check (stable, "all pairings x 0..100 %: output finite");
        check (released, "all pairings x 0..100 %: voices end after release");
        check (levelsOk, "all pairings x 0..100 %: no voice louder than -3 dBFS RMS");
        std::printf ("  (sounding levels span %.1f .. %.1f dBFS RMS)\n", lo, hi);

        // inharmonicity of a plucked A2: mean |deviation| of partials 2..8 from k * f0
        auto inharm = [&] (float strange) {
            Engine eng; eng.prepare (fs, 512);
            Params p = comboParams (0, 0); p.vibratoDepth = 0; p.bodyMix = 0; p.decay = 8; p.strange = strange;
            eng.setParams (p);
            Render rr = renderNote (eng, 45, 0.9f, fs, 0.8, 0.0);
            const int a = (int) (0.05 * fs), len = (int) (0.6 * fs);
            auto mag = [&] (double f) {
                double re = 0, im = 0;
                for (int i = 0; i < len; ++i) { const double w = 0.5 - 0.5 * std::cos (2.0 * (double) kPi * i / len), ph = 2.0 * (double) kPi * f * i / fs;
                                                re += w * rr.L[(size_t) (a + i)] * std::cos (ph); im -= w * rr.L[(size_t) (a + i)] * std::sin (ph); }
                return std::sqrt (re * re + im * im); };
            double dev = 0;
            for (int k = 2; k <= 8; ++k)
            {
                double best = 0, bf = 0;
                for (double f = 110.0 * (k - 0.45); f <= 110.0 * (k + 0.45); f += 0.5) { const double m = mag (f); if (m > best) { best = m; bf = f; } }
                dev += std::fabs (1200.0 * std::log2 (bf / (110.0 * k)));
            }
            return dev / 7.0; };
        const double h0 = inharm (0.0f), h5 = inharm (0.5f);
        std::printf ("  plucked A2 partial deviation: %.1f cents at 0 %%, %.1f cents at 50 %%\n", h0, h5);
        check (h0 < 3.0, "strange 0 %: harmonic partials");
        check (h5 > 20.0, "strange 50 %: clearly inharmonic partials");
    }
    }

    // ---------------------------------------------------------------- buzz + sympathetic strings
    if (inThisPart())
    {
    std::printf ("\n== Bridge buzz and sympathetic strings ==\n");
    {
        const double fs = 48000.0;
        auto check = [&] (bool ok, const char* what) { if (! ok) ++failures; std::printf ("  %-58s %s\n", what, ok ? "ok" : "FAIL"); };

        // High-frequency share (energy above ~2.5 kHz relative to total) of plucked notes,
        // with and without buzz, over several notes and velocities.
        auto hfShare = [&] (float buzz, int note, float vel, double t0, double t1) {
            Engine eng; eng.prepare (fs, 256);
            Params p; p.bodyMix = 0; p.vibratoDepth = 0; p.decay = 6; p.damping = 0.2f; p.tone = 0.6f; p.buzz = buzz;
            eng.setParams (p);
            Render rr = renderNote (eng, note, vel, fs, t1 + 0.1, 0.0);
            const double r = std::exp (-2.0 * (double) kPi * 2500.0 / fs);
            double x1 = 0, y1 = 0, y2 = 0, z1 = 0, e = 0, t = 0;
            for (int i = 0; i < (int) (t1 * fs); ++i)
            {
                const double x = rr.L[(size_t) i];
                const double y = r * (y1 + x - x1); x1 = x; y1 = y;
                const double z = r * (z1 + y - y2); y2 = y; z1 = z;
                if (i >= (int) (t0 * fs)) { e += z * z; t += x * x; }
            }
            return 10.0 * std::log10 (e / (t + 1e-20) + 1e-12); };
        double meanGain = 0, minGain = 1e9; int cases = 0;
        for (int note : { 40, 52, 64 })
        for (float vel : { 0.6f, 0.75f, 0.9f })
        {
            const double g = hfShare (0.8f, note, vel, 0.5, 1.5) - hfShare (0.0f, note, vel, 0.5, 1.5);
            meanGain += g; minGain = std::min (minGain, g); ++cases;
        }
        meanGain /= cases;
        std::printf ("  plucked notes, 0.5-1.5 s, extra energy above 2.5 kHz with buzz 80 %%: mean %+.1f dB, min %+.1f dB\n", meanGain, minGain);
        check (meanGain > 5.0 && minGain > 0.0, "buzz: brighter jawari tone on plucked strings");

        // equal notes must sound equally loud and long: play one several times (the pick noise differs)
        double spread = 0;
        for (float buzz : { 0.7f, 1.0f })
        for (int note : { 45, 57, 69, 76 })
        {
            Engine eng; eng.prepare (fs, 256);
            Params p; p.bodyMix = 0; p.vibratoDepth = 0; p.tone = 0.75f; p.noise = 0.1f; p.position = 0.3f; p.decay = 6; p.damping = 0.2f; p.stiffness = 0.1f; p.buzz = buzz; p.release = 0.02f;
            eng.setParams (p);
            double lo = 1e9, hi = -1e9;
            for (int k = 0; k < 8; ++k)
            {
                const auto r = renderNote (eng, note, 0.8f, fs, 1.0, 0.6);
                double e = 1e-20; for (int i = 0; i < (int) fs; ++i) e += (double) r.L[(size_t) i] * r.L[(size_t) i];
                lo = std::min (lo, 10 * std::log10 (e)); hi = std::max (hi, 10 * std::log10 (e));
            }
            spread = std::max (spread, hi - lo);
        }
        std::printf ("  the same buzzing note eight times: levels within %.1f dB\n", spread);
        check (spread < 2.8, "buzz: equal notes are equally loud");

        bool stable = true, released = true;
        for (int e = 0; e < kNumExciters; ++e)
        for (int r = 0; r < kNumResonators; ++r)
        for (float buzz : { 0.5f, 1.0f })
        {
            Engine eng; eng.prepare (fs, 512);
            Params p = comboParams (e, r); p.buzz = buzz; eng.setParams (p);
            Render rr = renderNote (eng, 57, 0.8f, fs, 1.0, 4.0);
            stable = stable && allFinite (rr.L) && peakOf (rr.L) < 1.0f;
            released = released && eng.activeVoiceCount() == 0;
        }
        check (stable, "buzz 50/100 % on all pairings: finite, below full scale");
        check (released, "buzz 50/100 % on all pairings: voices end after release");

        // sympathetic strings: a short, damped note; listen to what keeps ringing
        auto tail = [&] (int note, float mix, int tuning, double& pitch) {
            Engine eng; eng.prepare (fs, 256);
            Params p; p.bodyMix = 0; p.vibratoDepth = 0; p.decay = 0.4f; p.release = 0.05f;
            p.symMix = mix; p.symKey = 9; p.symTuning = tuning; p.symDecay = 6.0f;
            eng.setParams (p);
            Render rr = renderNote (eng, note, 0.9f, fs, 0.3, 2.0);
            const int a = (int) (1.0 * fs), len = (int) (0.5 * fs);
            double e = 0; for (int i = a; i < a + len; ++i) e += (double) rr.L[(size_t) i] * rr.L[(size_t) i];
            pitch = e > 1e-12 ? estimatePitch (rr.L.data() + a, len, fs) : 0.0;
            return 10.0 * std::log10 (e / len + 1e-20); };
        double pitchIn = 0, pitchOut = 0, pitchOff = 0;
        const double inKey = tail (57, 1.0f, 1, pitchIn), outKey = tail (58, 1.0f, 1, pitchOut), off = tail (57, 0.0f, 1, pitchOff);
        std::printf ("  tail 0.7 s after a short A3 / Bb3 (drone on A): %.1f / %.1f dB, off: %.1f dB, ring pitch %.1f Hz\n", inKey, outKey, off, pitchIn);
        check (inKey > -70.0 && inKey > outKey + 10.0, "sympathetic: in-key notes ring on, out-of-key much less");
        check (std::fabs (1200.0 * std::log2 (pitchIn / 220.0)) < 10.0, "sympathetic: rings at the played pitch");
        check (off < -150.0, "sympathetic: Mix 0 adds nothing");

        // stereo layout: low strings left, high strings right (chromatic C3..B3)
        auto balance = [&] (int note) {
            Engine eng; eng.prepare (fs, 256);
            Params p; p.bodyMix = 0; p.vibratoDepth = 0; p.decay = 0.4f; p.release = 0.05f;
            p.symMix = 1.0f; p.symKey = 0; p.symTuning = 0; p.symDecay = 6.0f;
            eng.setParams (p);
            Render rr = renderNote (eng, note, 0.9f, fs, 0.3, 1.5);
            double el = 0, er = 0;
            for (int i = (int) (0.8 * fs); i < (int) (1.8 * fs); ++i) { el += (double) rr.L[(size_t) i] * rr.L[(size_t) i]; er += (double) rr.R[(size_t) i] * rr.R[(size_t) i]; }
            return 10.0 * std::log10 ((er + 1e-20) / (el + 1e-20)); };
        const double dBal = balance (50), aBal = balance (57);
        std::printf ("  sympathetic ring, right-minus-left: D3 %+.1f dB, A3 %+.1f dB\n", dBal, aBal);
        check (dBal < -1.0 && aBal > 1.0, "sympathetic: low strings left, high strings right");
    }
    }

    // ---------------------------------------------------------------- polyphony
    if (inThisPart())
    {
    std::printf ("\n== Polyphony ==\n");
    for (int limit : { 16, 32, 64 })
    {
        Engine eng; eng.prepare (48000.0, 512);
        Params p; p.polyVoices = limit; p.decay = 20.0f; eng.setParams (p);
        std::vector<float> L (512), R (512);
        int most = 0; bool finite = true;
        for (int n = 0; n < 72; ++n) { eng.noteOn (24 + n, 0.7f); eng.render (L.data(), R.data(), 512); most = std::max (most, eng.activeVoiceCount()); finite = finite && allFinite (L); }
        const bool ok = most == limit && finite;
        if (! ok) ++failures;
        std::printf ("  Poly %d, 72 held notes: at most %d voices sounding %s\n", limit, most, ok ? "ok" : "FAIL");
    }
    }

    // ---------------------------------------------------------------- Filament Sympathetic (effect)
    if (inThisPart())
    {
    std::printf ("\n== Filament Sympathetic effect ==\n");
    {
        const double fs = 48000.0;
        auto check = [&] (bool ok, const char* what) { if (! ok) ++failures; std::printf ("  %-58s %s\n", what, ok ? "ok" : "FAIL"); };
        // input: a 0.4 s decaying tone at `midi`, then silence; returns tail level 1-2 s
        auto ring = [&] (SymFxParams fp, int midi, double* maxDiff = nullptr, std::vector<float>* outL = nullptr) {
            SympatheticEffect fx; fx.prepare (fs, 256); fx.setParams (fp);
            const int n = (int) (2.0 * fs);
            std::vector<float> L ((size_t) n), R;
            const double f = 440.0 * std::pow (2.0, (midi - 69) / 12.0);
            for (int i = 0; i < n; ++i) { const double t = i / fs; L[(size_t) i] = t < 0.4 ? (float) (0.3 * std::sin (2.0 * (double) kPi * f * t) * std::exp (-t * 5)) : 0.0f; }
            R = L; const std::vector<float> dry = L;
            for (int pos = 0; pos + 256 <= n; pos += 256) fx.process (L.data() + pos, R.data() + pos, 256);
            if (maxDiff) { *maxDiff = 0; for (int i = 0; i < n; ++i) *maxDiff = std::max (*maxDiff, (double) std::fabs (L[(size_t) i] - dry[(size_t) i])); }
            if (outL) *outL = L;
            double e = 0; for (int i = (int) fs; i < n; ++i) e += (double) L[(size_t) i] * L[(size_t) i];
            return 10.0 * std::log10 (e / fs + 1e-20); };

        SymFxParams p; p.key = 9; p.mix = 0.0f;
        double diff = 1; ring (p, 57, &diff);
        check (diff < 1e-7, "Mix 0: output identical to the input");

        p.mix = 1.0f; p.bodyMix = 0.0f;
        const double inKey = ring (p, 57), offKey = ring (p, 58);
        std::printf ("  drone on A, tail 1-2 s: A played %.1f dB, Bb played %.1f dB\n", inKey, offKey);
        check (inKey > -60.0 && inKey > offKey + 15.0, "in-key input rings on, out-of-key much less");

        float midi[SympatheticBank::kMaxStrings];
        const int c1 = buildSympatheticTuning (0, SymTuning::Chromatic, 36, 1, 0, midi), c4 = buildSympatheticTuning (0, SymTuning::Chromatic, 36, 4, 0, midi);
        const int h4 = buildSympatheticTuning (0, SymTuning::HarmonicSeries, 36, 4, 0, midi);
        std::printf ("  strings: chromatic 1 octave %d, 4 octaves %d; harmonic series 4 octaves %d\n", c1, c4, h4);
        check (c1 == 12 && c4 == 48 && h4 == 32, "octave range sets the number of strings");

        double lo = 1e9, hi = -1e9;
        for (int oct = 1; oct <= 4; ++oct) { SymFxParams q = p; q.tuning = SymTuning::Chromatic; q.lowMidi = 36; q.octaves = oct;
                                             const double l = ring (q, 57); lo = std::min (lo, l); hi = std::max (hi, l); }
        check (hi - lo < 8.0, "level roughly independent of the octave range");

        // stereo layout: low strings left, high strings right
        {
            SymFxParams q = p; q.tuning = SymTuning::Chromatic; q.lowMidi = 36; q.octaves = 4; q.panByPitch = true;
            auto balance = [&] (int note) {
                SympatheticEffect fx; fx.prepare (fs, 256); fx.setParams (q);
                const int n = (int) (1.5 * fs); std::vector<float> L ((size_t) n), R;
                const double f = 440.0 * std::pow (2.0, (note - 69) / 12.0);
                for (int i = 0; i < n; ++i) { const double t = i / fs; L[(size_t) i] = t < 0.3 ? (float) (0.3 * std::sin (2.0 * (double) kPi * f * t)) : 0.0f; }
                R = L;
                for (int pos = 0; pos + 256 <= n; pos += 256) fx.process (L.data() + pos, R.data() + pos, 256);
                double el = 0, er = 0; for (int i = (int) (0.6 * fs); i < n; ++i) { el += (double) L[(size_t) i] * L[(size_t) i]; er += (double) R[(size_t) i] * R[(size_t) i]; }
                return 10.0 * std::log10 ((er + 1e-20) / (el + 1e-20)); };   // > 0: right-heavy
            const double low = balance (38), high = balance (81);
            std::printf ("  Low->High layout, ringing strings right-minus-left: low note %+.1f dB, high note %+.1f dB\n", low, high);
            // a high note also rings the lower strings whose overtones match it (an octave or two
            // down, further left), so it sits right of a low note rather than hard right
            check (low < -3.0 && high > low + 4.0, "Low->High layout: low notes left, high notes further right");
        }

        bool stable = true; std::mt19937 rng (3); std::uniform_real_distribution<float> u (0, 1);
        for (int k = 0; k < 40; ++k)
        {
            SymFxParams q; q.key = (int) (u (rng) * 12) % 12; q.tuning = (SymTuning) ((int) (u (rng) * 6) % 6); q.lowMidi = 24 + 12 * ((int) (u (rng) * 5) % 5);
            q.octaves = 1 + (int) (u (rng) * 4) % 4; q.decay = 0.3f + 29.7f * u (rng); q.damping = u (rng); q.clang = u (rng); q.detune = 30 * u (rng);
            q.exciteDb = -24 + 42 * u (rng); q.width = u (rng); q.bodyMix = u (rng); q.bodySize = u (rng); q.mix = u (rng); q.outputDb = -24 + 30 * u (rng);
            std::vector<float> out; ring (q, 36 + (int) (u (rng) * 48), nullptr, &out);
            for (float v : out) stable = stable && std::isfinite (v) && std::fabs (v) < 4.0f;
        }
        check (stable, "random settings: stable and bounded");

        // ---- MIDI-played mode: held notes tune the strings
        std::printf ("  -- MIDI-played mode --\n");
        {
            // noise in; `events(fx, t)` plays notes at block starts; returns the output (left)
            auto play = [&] (SymFxParams q, double seconds, double noiseUntil, const std::function<void (SympatheticEffect&, double)>& events) {
                SympatheticEffect fx; fx.prepare (fs, 256); fx.setParams (q);
                const int n = (int) (seconds * fs);
                std::vector<float> L ((size_t) n), R; std::mt19937 nr (11); std::uniform_real_distribution<float> nu (-1, 1);
                for (int i = 0; i < n; ++i) L[(size_t) i] = i < noiseUntil * fs ? 0.3f * nu (nr) : 0.0f;
                R = L;
                for (int pos = 0; pos + 256 <= n; pos += 256) { events (fx, pos / fs); fx.process (L.data() + pos, R.data() + pos, 256); }
                return L; };
            auto lvl = [&] (const std::vector<float>& x, double a, double b) {
                double e = 0; for (int i = (int) (a * fs); i < (int) (b * fs); ++i) e += (double) x[(size_t) i] * x[(size_t) i];
                return 10.0 * std::log10 (e / ((b - a) * fs) + 1e-20); };
            auto pitchOf = [&] (const std::vector<float>& x, double a) { return estimatePitch (x.data() + (int) (a * fs), (int) (0.25 * fs), fs); };

            SymFxParams q; q.source = SymSource::Midi; q.stack = SymNoteStack::Unison; q.mix = 1.0f; q.bodyMix = 0.0f; q.decay = 4.0f;
            const auto none = play (q, 1.5, 0.5, [] (SympatheticEffect&, double) {});
            const auto held = play (q, 1.5, 0.5, [] (SympatheticEffect& fx, double t) { if (t == 0) fx.noteOn (57, 0.8f); });
            const double lNone = lvl (none, 0.8, 1.4), lHeld = lvl (held, 0.8, 1.4), pHeld = pitchOf (held, 0.9);
            std::printf ("  noise burst, tail: no note held %.1f dB, A3 held %.1f dB at %.1f Hz\n", lNone, lHeld, pHeld);
            check (lHeld > -65.0 && lHeld > lNone + 40.0, "MIDI mode: only held notes ring");
            check (std::fabs (1200.0 * std::log2 (pHeld / 220.0)) < 10.0, "MIDI mode: the string sounds the held note");

            // the same in Key mode for a level comparison (drone on A)
            SymFxParams k = q; k.source = SymSource::KeyScale; k.key = 9;
            const double lKey = lvl (play (k, 1.5, 0.5, [] (SympatheticEffect&, double) {}), 0.8, 1.4);
            SymFxParams q2 = q; q2.stack = SymNoteStack::OctaveFifth;
            const double lStack = lvl (play (q2, 1.5, 0.5, [] (SympatheticEffect& fx, double t) { if (t == 0) fx.noteOn (57, 0.8f); }), 0.8, 1.4);
            std::printf ("  tail level: Key mode drone %.1f dB; MIDI mode one note %.1f dB, + oct + 5th %.1f dB\n", lKey, lHeld, lStack);
            check (std::fabs (lHeld - lKey) < 9.0 && std::fabs (lStack - lKey) < 9.0, "MIDI mode level close to Key mode");

            // bend
            const auto bent = play (q, 1.5, 0.5, [] (SympatheticEffect& fx, double t) { if (t == 0) { fx.noteOn (57, 0.8f); fx.setPitchBend (2.0f); } });
            const double pBent = pitchOf (bent, 0.9);
            std::printf ("  bend +2: %.1f Hz\n", pBent);
            check (std::fabs (1200.0 * std::log2 (pBent / (220.0 * std::pow (2.0, 2.0 / 12.0)))) < 10.0, "pitch bend retunes the held strings");

            // release (continuous noise; key up at 1 s) and the sustain pedal
            q.release = 0.3f;
            const auto rel = play (q, 2.0, 2.0, [] (SympatheticEffect& fx, double t) { if (t == 0) fx.noteOn (57, 0.8f); if (t >= 1.0 && t < 1.0 + 256 / 48000.0) fx.noteOff (57); });
            const auto ped = play (q, 2.0, 2.0, [] (SympatheticEffect& fx, double t) { if (t == 0) { fx.setSustain (true); fx.noteOn (57, 0.8f); }
                                                                                     if (t >= 1.0 && t < 1.0 + 256 / 48000.0) fx.noteOff (57); });
            const double before = lvl (rel, 0.7, 1.0), after = lvl (rel, 1.6, 2.0), pedal = lvl (ped, 1.6, 2.0);
            std::printf ("  key up at 1 s: %.1f dB before, %.1f dB 0.6 s later; with the sustain pedal %.1f dB\n", before, after, pedal);
            check (after < before - 25.0 && std::fabs (pedal - before) < 4.0, "note-off damps the strings, the sustain pedal holds them");

            // velocity
            const double soft = lvl (play (q, 1.5, 0.5, [] (SympatheticEffect& fx, double t) { if (t == 0) fx.noteOn (57, 0.1f); }), 0.8, 1.4);
            std::printf ("  velocity 0.1 vs 0.8: %.1f vs %.1f dB\n", soft, lHeld);
            check (soft < lHeld - 3.0, "softer notes excite the strings less");

            // a big chord storm: more strings than the bank has
            SymFxParams r = q; r.stack = SymNoteStack::OctaveBelowAbove; r.release = 2.0f;
            bool fine = true; int most = 0;
            {
                SympatheticEffect fx; fx.prepare (fs, 256); fx.setParams (r);
                std::vector<float> L (256), R (256); std::mt19937 nr (5); std::uniform_real_distribution<float> nu (-1, 1);
                for (int b = 0; b < 1200; ++b)
                {
                    if (b % 4 == 0) fx.noteOn (24 + (b / 4 * 7) % 80, 0.9f);
                    if (b % 4 == 2 && b > 200) fx.noteOff (24 + ((b - 200) / 4 * 7) % 80);
                    if (b == 600) fx.setSustain (true);
                    if (b == 900) fx.setSustain (false);
                    if (b % 50 == 0) { r.clang = nu (nr) * 0.5f + 0.5f; r.decay = 1.0f + 10.0f * (nu (nr) + 1.0f); fx.setParams (r); fx.setPitchBend (nu (nr) * 2.0f); }
                    for (int i = 0; i < 256; ++i) L[(size_t) i] = R[(size_t) i] = 0.5f * nu (nr);
                    fx.process (L.data(), R.data(), 256);
                    most = std::max (most, fx.stringCount());
                    for (int i = 0; i < 256; ++i) fine = fine && std::isfinite (L[(size_t) i]) && std::fabs (L[(size_t) i]) < 4.0f;
                }
                fx.allNotesOff();
                for (int b = 0; b < 2000; ++b) { std::fill (L.begin(), L.end(), 0.0f); std::fill (R.begin(), R.end(), 0.0f); fx.process (L.data(), R.data(), 256); }
                std::printf ("  note storm: at most %d strings; %d left processing after all notes off\n", most, fx.stringCount());
                fine = fine && most <= SympatheticBank::kMaxStrings && fx.stringCount() == 0;
            }
            check (fine, "note storm: stable, string limit kept, strings freed afterwards");

            // switching modes while sounding
            bool sw = true;
            {
                SymFxParams m = q; SympatheticEffect fx; fx.prepare (fs, 256); fx.setParams (m);
                std::vector<float> L (256), R (256); std::mt19937 nr (9); std::uniform_real_distribution<float> nu (-1, 1);
                for (int b = 0; b < 800; ++b)
                {
                    if (b % 100 == 0) { m.source = (b / 100) % 2 ? SymSource::KeyScale : SymSource::Midi; fx.setParams (m); }
                    if (b % 30 == 0) fx.noteOn (40 + b % 30, 0.7f);
                    for (int i = 0; i < 256; ++i) L[(size_t) i] = R[(size_t) i] = 0.3f * nu (nr);
                    fx.process (L.data(), R.data(), 256);
                    for (int i = 0; i < 256; ++i) sw = sw && std::isfinite (L[(size_t) i]) && std::fabs (L[(size_t) i]) < 4.0f;
                }
            }
            check (sw, "switching Key / MIDI mode while playing: stable");
        }
    }
    }

    // ---------------------------------------------------------------- sampled exciters
    if (inThisPart())
    {
    std::printf ("\n== Sampled exciters ==\n");
    {
        const double fs = 48000.0;
        auto check = [&] (bool ok, const char* what) { if (! ok) ++failures; std::printf ("  %-58s %s\n", what, ok ? "ok" : "FAIL"); };
        auto run = [&] (Params p, int note, double seconds) {
            Engine eng; eng.prepare (fs, 256); eng.setParams (p);
            return renderNote (eng, note, 0.8f, fs, seconds, 0.3); };
        auto lv = [&] (const std::vector<float>& x, double a, double b) {
            double e = 0; for (int i = (int) (a * fs); i < (int) (b * fs); ++i) e += (double) x[(size_t) i] * x[(size_t) i];
            return 10.0 * std::log10 (e / ((b - a) * fs) + 1e-20); };

        // level 0 = off
        {
            Params a = comboParams (0, 0); a.vibratoDepth = 0;
            Params b = a; b.exSample = (int) ExSample::GuitarBody; b.exSampleLevel = 0.0f;
            const auto ra = run (a, 57, 0.5), rb = run (b, 57, 0.5);
            double d = 0; for (size_t i = 0; i < ra.L.size(); ++i) d = std::max (d, (double) std::fabs (ra.L[i] - rb.L[i]));
            check (d < 1e-6, "Sample Level 0: identical to no sample");
        }

        // every sample through a plucked string: in tune, level near the pick burst
        {
            Params base = comboParams (0, 0); base.vibratoDepth = 0; base.bodyMix = 0;
            const double ref = lv (run (base, 57, 1.0).L, 0.1, 0.6);
            double worstC = 0, lo = 1e9, hi = -1e9;
            for (int s = 1; s < (int) ExSample::User; ++s)
            {
                Params p = base; p.exSample = s; p.exSampleLevel = 1.0f;
                for (int note : { 45, 57, 69 })
                {
                    const auto r = run (p, note, 1.0);
                    const double f = estimatePitch (r.L.data() + (int) (0.4 * fs), (int) (0.25 * fs), fs);
                    // an inharmonic sample can ring one harmonic much louder than the rest
                    // (Metal Tap's 1210 Hz mode is A2's 11th harmonic): accept any exact harmonic
                    const double f0 = 440.0 * std::pow (2.0, (note - 69) / 12.0);
                    const double h  = std::max (1.0, std::round (f / f0));
                    worstC = std::max (worstC, std::fabs (1200.0 * std::log2 (f / (h * f0))));
                    if (note == 57) { const double l = lv (r.L, 0.1, 0.6); lo = std::min (lo, l - ref); hi = std::max (hi, l - ref); }
                }
            }
            std::printf ("  plucked string, 11 samples x 3 notes: worst tuning %.1f cents (of a harmonic); level vs pick burst %+.1f .. %+.1f dB\n", worstC, lo, hi);
            check (worstC < 8.0, "sampled plucks stay in tune");
            check (lo > -4.0 && hi < 4.0, "sampled plucks sit near the standard pick level");
        }

        // sustained exciters: the sample adds an attack transient; the sustain and pitch are unchanged
        {
            bool tuned = true, sustain = true, louder = true;
            for (int e = 1; e < kNumExciters; ++e)
            {
                const int r = e == 1 ? 0 : e == 2 ? 1 : e == 3 ? 4 : 3;   // the classic pairing
                Params a = comboParams (e, r); a.vibratoDepth = 0; a.bodyMix = 0;
                Params b = a; b.exSample = (int) ExSample::MetalTap; b.exSampleLevel = 1.0f;
                const auto ra = run (a, 57, 1.2), rb = run (b, 57, 1.2);
                const double atkA = lv (ra.L, 0.0, 0.05), atkB = lv (rb.L, 0.0, 0.05), susA = lv (ra.L, 0.6, 1.1), susB = lv (rb.L, 0.6, 1.1);
                const double fa = estimatePitch (ra.L.data() + (int) (0.6 * fs), (int) (0.3 * fs), fs);
                const double fb = estimatePitch (rb.L.data() + (int) (0.6 * fs), (int) (0.3 * fs), fs);
                std::printf ("  %-5s/%-6s attack %+.1f dB with the sample, sustain %+.1f dB, pitch %+.1f cents\n", kExcNames[e], kResNames[r],
                             atkB - atkA, susB - susA, 1200.0 * std::log2 (fb / fa));
                tuned   = tuned && std::fabs (1200.0 * std::log2 (fb / fa)) < 5.0;
                sustain = sustain && std::fabs (susB - susA) < 2.5;
                louder  = louder && atkB > atkA + 2.0;
            }
            check (louder, "sustained exciters: the sample adds an audible attack");
            check (sustain && tuned, "sustained exciters: sustain level and pitch unchanged");
        }

        // a user sample, Pitch and Length
        {
            std::vector<float> knock ((size_t) (0.2 * fs));
            for (size_t i = 0; i < knock.size(); ++i) { const double t = (double) i / fs; knock[i] = (float) (std::sin (2 * (double) kPi * 1500 * t) * std::exp (-t * 30)); }
            Params p = comboParams (0, 0); p.vibratoDepth = 0; p.exSample = (int) ExSample::User; p.exSampleLevel = 1.0f;
            Engine eng; eng.prepare (fs, 256); eng.setParams (p);
            const auto silent = renderNote (eng, 57, 0.8f, fs, 0.3, 0.1);
            Engine eng2; eng2.prepare (fs, 256); eng2.setParams (p); eng2.setUserSample (knock.data(), (int) knock.size());
            const auto sounding = renderNote (eng2, 57, 0.8f, fs, 0.3, 0.1);
            std::printf ("  user sample at 100%%: none set %.1f dB, set %.1f dB\n", lv (silent.L, 0, 0.3), lv (sounding.L, 0, 0.3));
            check (lv (silent.L, 0, 0.3) < -100 && lv (sounding.L, 0, 0.3) > -40, "user sample drives the voice (silent when none is set)");

            // Length: a long noise sample into a quickly-decaying string keeps it sounding only
            // as long as the sample plays
            std::vector<float> hiss ((size_t) fs);
            { Noise nz (77); for (auto& v : hiss) v = 0.5f * nz.next(); }
            auto tailWith = [&] (float length) {
                Params q = p; q.decay = 0.1f; q.exSampleLength = length;
                Engine e3; e3.prepare (fs, 256); e3.setParams (q); e3.setUserSample (hiss.data(), (int) hiss.size());
                return lv (renderNote (e3, 57, 0.8f, fs, 0.8, 0.1).L, 0.3, 0.6); };
            const double shortL = tailWith (0.05f), longL = tailWith (2.0f);
            std::printf ("  1 s noise sample, 0.3-0.6 s: Length 50 ms %.1f dB, Length 2 s %.1f dB\n", shortL, longL);
            check (longL > shortL + 30.0, "Length cuts the sample off");
            bool fine = true;
            for (float pitch : { -24.0f, -7.0f, 0.0f, 12.0f, 24.0f })
                for (int smp = 1; smp < (int) ExSample::User; ++smp)
                {
                    Params q = comboParams (smp % kNumExciters, (smp * 3) % kNumResonators); q.exSample = smp; q.exSamplePitch = pitch; q.exSampleLevel = 1.0f;
                    const auto r = run (q, 36 + smp * 4, 0.4);
                    for (float v : r.L) fine = fine && std::isfinite (v) && std::fabs (v) < 4.0f;
                }
            check (fine, "all samples at all pitches, many pairings: stable");
        }
    }
    }

    // ---------------------------------------------------------------- drum, bell, gong
    if (inThisPart())
    {
    std::printf ("\n== Drum, bell, gong ==\n");
    {
        const double fs = 48000.0;
        auto check = [&] (bool ok, const char* what) { if (! ok) ++failures; std::printf ("  %-58s %s\n", what, ok ? "ok" : "FAIL"); };
        auto strike = [&] (Params p, int note, float vel, double seconds) { Engine eng; eng.prepare (fs, 256); eng.setParams (p); return renderNote (eng, note, vel, fs, seconds, 0.0).L; };
        auto tone = [&] (const std::vector<float>& x, double t0, double seconds, double f) {
            double re = 0, im = 0; const int a = (int) (t0 * fs), n = (int) (seconds * fs);
            for (int i = 0; i < n; ++i) { const double w = 0.5 - 0.5 * std::cos (2.0 * (double) kPi * i / n), ph = 2.0 * (double) kPi * f * i / fs; re += w * x[(size_t) (a + i)] * std::cos (ph); im += w * x[(size_t) (a + i)] * std::sin (ph); }
            return std::sqrt (re * re + im * im) / n; };
        auto peakNear = [&] (const std::vector<float>& x, double t0, double seconds, double f, double cents) {
            double best = 0, at = 0; for (double c = -cents; c <= cents; c += 2.0) { const double l = tone (x, t0, seconds, f * std::exp2 (c / 1200.0)); if (l > best) { best = l; at = c; } } return at; };
        auto high = [&] (const std::vector<float>& x, double t0, double t1) {   // RMS above ~3 kHz, dB
            const double r = std::exp (-2.0 * (double) kPi * 3000.0 / fs); double x1 = 0, y1 = 0, y2 = 0, z1 = 0, e = 1e-20;
            for (int i = 0; i < (int) (t1 * fs); ++i) { const double v = x[(size_t) i], y = r * (y1 + v - x1), z = r * (z1 + y - y2); x1 = v; y1 = y; y2 = y; z1 = z; if (i >= (int) (t0 * fs)) e += z * z; }
            return 10.0 * std::log10 (e / ((t1 - t0) * fs)); };

        double worst = 0;
        for (int r = 5; r < 8; ++r) for (int e = 0; e < kNumExciters; ++e) for (int note : { 45, 57, 69 })
        {
            Params p = comboParams (e, r); p.vibratoDepth = 0; p.bodyMix = 0;
            const double f = 440.0 * std::exp2 ((note - 69) / 12.0), c = peakNear (strike (p, note, 0.6f, 1.6), 1.0, 0.5, f, 100);
            worst = std::max (worst, std::fabs (c));
        }
        std::printf ("  struck, bowed and blown: the note's own mode is at most %.0f cents off\n", worst);
        check (worst <= 16.0, "in tune with every exciter");

        Params tom = comboParams (0, 5); tom.decay = 1.0f; tom.bodyMix = 0; tom.vibratoDepth = 0; tom.velocitySens = 1.0f;
        const auto hard = strike (tom, 45, 1.0f, 1.2), soft = strike (tom, 45, 0.3f, 1.2);
        const double drop = peakNear (hard, 0.0, 0.12, 110, 300) - peakNear (hard, 0.7, 0.3, 110, 300), softDrop = peakNear (soft, 0.0, 0.12, 110, 300) - peakNear (soft, 0.7, 0.3, 110, 300);
        std::printf ("  tom: pitch falls %.0f cents after a hard hit, %.0f after a soft one\n", drop, softDrop);
        check (drop > 20.0 && drop < 200.0 && softDrop < 0.5 * drop, "drum: hard hits start sharp and fall");

        auto snares = tom; snares.buzz = 0.8f;
        check (high (strike (snares, 45, 0.8f, 0.5), 0.05, 0.2) > high (strike (tom, 45, 0.8f, 0.5), 0.05, 0.2) + 12.0, "drum: Buzz adds snares");

        Params gong = comboParams (0, 7); gong.decay = 8; gong.damping = 0.25f; gong.bodyMix = 0; gong.vibratoDepth = 0; gong.velocitySens = 1.0f; gong.tone = 0.4f; gong.stiffness = 0.9f;
        auto plain = gong; plain.stiffness = 0.0f;
        const auto crash = strike (gong, 40, 1.0f, 1.5), dry = strike (plain, 40, 1.0f, 1.5);
        std::printf ("  gong, above 3 kHz: %.1f dB at the hit, %.1f dB after 0.3 s (without Bloom %.1f)\n", high (crash, 0.0, 0.03), high (crash, 0.2, 0.4), high (dry, 0.2, 0.4));
        check (high (crash, 0.2, 0.4) > high (dry, 0.2, 0.4) + 6.0 && high (crash, 0.2, 0.4) > high (crash, 0.0, 0.03), "gong: the crash swells after the hit");
        // the big modes' own loudness is that of the gong without Bloom
        auto all = [&] (const std::vector<float>& x) { double e = 1e-20; for (int i = (int) (0.2 * fs); i < (int) (0.4 * fs); ++i) e += (double) x[(size_t) i] * x[(size_t) i]; return 10.0 * std::log10 (e / (0.2 * fs)); };
        gong.levelDb = plain.levelDb = -24.0f;   // clear of the output stage's soft clipping
        const double louder   = all (strike (plain, 40, 1.0f, 0.5)) - all (strike (plain, 40, 0.4f, 0.5));
        const double brighter = high (strike (gong, 40, 1.0f, 0.5), 0.2, 0.4) - high (strike (gong, 40, 0.4f, 0.5), 0.2, 0.4);
        std::printf ("  gong hit hard instead of softly: big modes %.1f dB louder, crash %.1f dB\n", louder, brighter);
        check (brighter > 1.5 * louder, "gong: hard hits crash out of proportion");
    }
    }

    // ---------------------------------------------------------------- live input
    if (inThisPart())
    {
    std::printf ("\n== Live Input: another track as the exciter ==\n");
    {
        const double fs = 48000.0;
        auto check = [&] (bool ok, const char* what) { if (! ok) ++failures; std::printf ("  %-66s %s\n", what, ok ? "ok" : "FAIL"); };
        auto db = [&] (const std::vector<float>& x, double a, double b) { double e = 1e-20; for (int i = (int) (a * fs); i < (int) (b * fs); ++i) e += (double) x[(size_t) i] * x[(size_t) i]; return 10.0 * std::log10 (e / ((b - a) * fs)); };
        auto saw = [&] (double note, float level, double from, double to, double total) {
            std::vector<float> x ((size_t) (total * fs)); const double f = 440.0 * std::exp2 ((note - 69.0) / 12.0);
            for (size_t i = 0; i < x.size(); ++i) { const double t = (double) i / fs, ph = f * t; if (t >= from && t < to) x[i] = level * (float) (2.0 * (ph - std::floor (ph)) - 1.0); }
            return x; };
        struct Ev { double t; int note; bool on; };
        // `block`: the host's block size; the input is handed over block by block like in the plugin
        auto play = [&] (const Params& p, const std::vector<float>* in, std::vector<Ev> evs, double total, int block, int* voicesLeft = nullptr) {
            Engine eng; eng.prepare (fs, block); eng.setParams (p);
            const int n = (int) (total * fs); std::vector<float> L ((size_t) n), R ((size_t) n);
            for (int pos = 0; pos < n; )
            {
                int len = std::min (block - pos % block, n - pos);
                for (auto& e : evs) { const int at = (int) (e.t * fs); if (at == pos) { if (e.on) eng.noteOn (e.note, 0.8f); else eng.noteOff (e.note); } else if (at > pos && at < pos + len) len = at - pos; }
                if (in != nullptr) eng.setLiveInput (in->data() + pos);
                eng.render (L.data() + pos, R.data() + pos, len);
                pos += len;
            }
            if (voicesLeft != nullptr) *voicesLeft = eng.activeVoiceCount();
            return L; };
        auto setup = [&] (int e, int r) { Params p = comboParams (e, r); p.vibratoDepth = 0; p.bodyMix = 0; p.exSample = (int) ExSample::Live; p.exSampleLevel = 1.0f; p.decay = 3.0f; return p; };

        const auto same = saw (50, 0.3f, 0.0, 9.0, 1.5);
        const Params str = setup (0, 0);
        const auto on = play (str, &same, { { 0, 50, true } }, 1.5, 512);
        check (db (on, 0.5, 1.5) > -25.0 && allFinite (on), "a held note sounds with the other track");
        check (std::fabs (1200.0 * std::log2 (estimatePitch (on.data() + 48000, 12000, fs) / (440.0 * std::exp2 (-19.0 / 12.0)))) < 5.0, "in tune");
        check (db (play (str, nullptr, { { 0, 50, true } }, 1.5, 512), 0.0, 1.5) < -150.0, "nothing connected: silent");
        check (db (play (str, &same, {}, 1.5, 512), 0.0, 1.5) < -150.0, "no key: nothing gets through");
        const auto small = play (str, &same, { { 0, 50, true } }, 1.5, 64);
        double diff = 0; for (size_t i = 0; i < on.size(); ++i) diff = std::max (diff, (double) std::fabs (on[i] - small[i]));
        check (diff < 1e-4, "the host's block size makes no difference");
        {
            Params off = str; off.exSample = 0; off.exSampleLevel = 0.7f;
            check (play (off, &same, { { 0, 50, true } }, 1.0, 512) == play (off, nullptr, { { 0, 50, true } }, 1.0, 512), "Sample not on Live Input: the side-chain is ignored");
        }
        const auto quiet = saw (50, 0.03f, 0.0, 9.0, 1.5), loud = saw (50, 1.0f, 0.0, 9.0, 1.5);
        const double lq = db (play (str, &quiet, { { 0, 50, true } }, 1.5, 512), 0.5, 1.5), ll = db (play (str, &loud, { { 0, 50, true } }, 1.5, 512), 0.5, 1.5);
        std::printf ("  track at -30 dBFS: %.1f dB; at 0 dBFS: %.1f dB\n", lq, ll);
        check (std::fabs (lq - ll) < 2.0, "the other track's fader hardly matters");
        {
            // ... but its dynamics do: the same input, played 20 dB softer after a loud start
            auto dyn = saw (56, 0.5f, 0.0, 9.0, 3.0); for (size_t i = (size_t) (1.5 * fs); i < dyn.size(); ++i) dyn[i] *= 0.1f;
            Params p = str; p.decay = 0.5f;
            const auto x = play (p, &dyn, { { 0, 50, true } }, 3.0, 512);
            const double drop = db (x, 1.0, 1.4) - db (x, 2.4, 2.9);
            std::printf ("  a passage 20 dB softer comes out %.1f dB softer\n", drop);
            check (drop > 14.0 && drop < 26.0, "soft passages on it stay soft");
        }

        // all pairings, in and out of tune
        double lo = 99, hi = -99, peak = 0; bool fin = true;
        for (int e = 0; e < kNumExciters; ++e) for (int r = 0; r < kNumResonators; ++r) for (double interval : { 0.0, 7.0, 6.3 })
        {
            const auto in = saw (50 + interval, 0.4f, 0.0, 9.0, 1.5);
            const auto x = play (setup (e, r), &in, { { 0, 50, true } }, 1.5, 512);
            fin = fin && allFinite (x); const double l = db (x, 0.5, 1.5); lo = std::min (lo, l); hi = std::max (hi, l); peak = std::max (peak, (double) peakOf (x));
        }
        std::printf ("  40 pairings, three intervals: %.1f .. %.1f dB\n", lo, hi);
        check (fin && lo > -40.0 && hi < -3.0, "every pairing sounds and stays under control");

        // Bow and Air Jet into the Horn once had two states, one 10 dB louder, and jumped between them
        for (int e : { 1, 4 })
        {
            double low = 99, high = -99, top = 0, off = 0;
            for (int note : { 45, 50, 57, 62, 69 }) for (float force : { 0.2f, 0.5f, 0.8f }) for (int mode = 0; mode < 3; ++mode)
            {
                Params p = setup (e, 4); p.pressure = force;
                if (mode == 0) p.exSample = 0;
                const auto in = saw (note + (mode == 2 ? 7.0 : 0.0), 0.4f, 0.0, 9.0, 1.5);
                const auto x = play (p, &in, { { 0, note, true } }, 1.5, 512);
                const double l = db (x, 0.6, 1.5); low = std::min (low, l); high = std::max (high, l); top = std::max (top, (double) peakOf (x));
                if (mode == 0) off = std::max (off, std::fabs (1200.0 * std::log2 (estimatePitch (x.data() + 40000, 16000, fs) / (440.0 * std::exp2 ((note - 69) / 12.0)))));
            }
            std::printf ("  %s + Horn, alone and with Live Input: %.1f .. %.1f dB, peak %.2f, tuning within %.0f cents\n", e == 1 ? "Bow" : "Jet", low, high, top, off);
            check (high - low < 11.0 && high < -12.0 && top < 0.9 && off < 12.0, "... speaks in tune, no loudness jump");

            Params p = setup (e, 4); p.exSample = 0;
            double hop = 0, last = 0;
            for (int note = 45; note <= 72; ++note)
            {
                const double l = db (play (p, nullptr, { { 0, note, true } }, 1.0, 512), 0.6, 1.0);
                if (note > 45) hop = std::max (hop, std::fabs (l - last));
                last = l;
            }
            std::printf ("  largest step from key to key: %.1f dB\n", hop);
            check (hop < 4.0, "... even from key to key");
        }

        // a key held while the other track is still silent
        {
            const auto late = saw (50, 0.3f, 1.5, 9.0, 3.0);
            const auto x = play (str, &late, { { 0, 50, true } }, 3.0, 512);
            check (db (x, 0.5, 1.4) < -100.0 && db (x, 2.0, 3.0) > -25.0, "a key held in silence sounds once the other track plays");
        }
        // letting go
        {
            const auto in = saw (50, 0.3f, 0.0, 9.0, 4.0); int left = -1;
            Params p = str; p.release = 0.3f;
            const auto x = play (p, &in, { { 0, 50, true }, { 1.0, 50, false } }, 4.0, 512, &left);
            check (db (x, 2.0, 2.5) < db (x, 0.5, 1.0) - 40.0 && left == 0, "With Keys: ends when the key is let go");
            p.liveAlways = true;
            const auto y = play (p, &in, { { 0, 50, true }, { 1.0, 50, false } }, 4.0, 512, &left);
            check (std::fabs (db (y, 3.0, 4.0) - db (y, 0.5, 1.0)) < 3.0 && left == 1, "Always: goes on after the key is let go");
            play (p, &in, { { 0, 50, true }, { 0, 57, true }, { 0.5, 50, false }, { 0.5, 57, false }, { 1.0, 62, true }, { 1.2, 62, false } }, 4.0, 512, &left);
            check (left == 1, "Always: the next note replaces the last chord");
            Engine eng; eng.prepare (fs, 256); eng.setParams (p); eng.noteOn (50, 0.8f); eng.noteOff (50);
            std::vector<float> L (256), R (256);
            auto run = [&] (double sec) { for (int i = 0; i < (int) (sec * fs / 256); ++i) { eng.setLiveInput (in.data()); eng.render (L.data(), R.data(), 256); } };
            run (0.5); const bool open = eng.activeVoiceCount() == 1;
            p.liveAlways = false; eng.setParams (p); run (3.0);
            check (open && eng.activeVoiceCount() == 0, "Always switched off: everything ends");
            p.liveAlways = true; p.voiceMode = VoiceMode::Legato; eng.setParams (p); eng.noteOn (50, 0.8f); eng.noteOff (50); run (2.0);
            const bool legatoOpen = eng.activeVoiceCount() == 1; eng.allNotesOff(); run (3.0);
            check (legatoOpen && eng.activeVoiceCount() == 0, "Always in Legato; All Notes Off ends it");
        }
    }
    }

    // ---------------------------------------------------------------- drift
    if (inThisPart())
    {
    std::printf ("\n== Drift ==\n");
    {
        const double fs = 48000.0;
        auto check = [&] (bool ok, const char* what) { if (! ok) ++failures; std::printf ("  %-58s %s\n", what, ok ? "ok" : "FAIL"); };
        auto play = [&] (Params p, uint32_t seed, double seconds, int block) {
            Engine eng; eng.setDriftSeed (seed); eng.prepare (fs, block); eng.setParams (p);
            const int n = (int) (seconds * fs);
            Render r; r.L.assign ((size_t) n, 0.0f); r.R.assign ((size_t) n, 0.0f);
            eng.noteOn (57, 0.8f);
            for (int pos = 0; pos < n; pos += block) eng.render (r.L.data() + pos, r.R.data() + pos, std::min (block, n - pos));
            return r; };
        auto correlation = [&] (const std::vector<float>& a, const std::vector<float>& b) {   // after the first second
            double xy = 0, xx = 1e-20, yy = 1e-20;
            for (size_t i = (size_t) fs; i < a.size(); ++i) { xy += (double) a[i] * b[i]; xx += (double) a[i] * a[i]; yy += (double) b[i] * b[i]; }
            return xy / std::sqrt (xx * yy); };

        // the random movement itself
        {
            DriftSource d; d.seed (3);
            double sum = 0, sq = 0, step = 0; float last = d.advance (0.001f), lo = last, hi = last;
            const int n = 600000;   // ten minutes at 1 ms
            for (int i = 0; i < n; ++i) { const float v = d.advance (0.001f); sum += v; sq += (double) v * v; step = std::max (step, (double) std::fabs (v - last)); lo = std::min (lo, v); hi = std::max (hi, v); last = v; }
            std::printf ("  movement: mean %+.3f, rms %.3f, range %+.2f..%+.2f, largest 1 ms step %.4f\n", sum / n, std::sqrt (sq / n), lo, hi, step);
            check (std::fabs (sum / n) < 0.05 && lo >= -1.0f && hi <= 1.0f && std::sqrt (sq / n) > 0.2 && step < 0.02, "smooth, centred, within its limits");
        }

        const int classic[6][2] = { { 0, 0 }, { 1, 0 }, { 2, 1 }, { 2, 2 }, { 3, 4 }, { 4, 3 } };
        bool steady = true, tuned = true, moves = true, independent = true;
        for (const auto& c : classic)
        {
            Params p = comboParams (c[0], c[1]); p.vibratoDepth = 0.0f; p.decay = 8.0f;
            const auto a0 = play (p, 1, 1.5, 256), b0 = play (p, 2, 1.5, 256);
            steady = steady && a0.L == b0.L && a0.R == b0.R;

            p.drift = 1.0f;
            const auto a = play (p, 1, 6.0, 256), b = play (p, 2, 6.0, 256);
            double lo = 1e9, hi = -1e9, sum = 0; int n = 0;
            for (double t = 0.8; t < 5.7; t += 0.35)
            {
                const double cents = 1200.0 * std::log2 (estimatePitch (a.L.data() + (int) (t * fs), (int) (0.12 * fs), fs) / 220.0);
                lo = std::min (lo, cents); hi = std::max (hi, cents); sum += cents; ++n;
            }
            const double corr = correlation (a.L, b.L);
            std::printf ("  %-5s/%-6s Drift 100%%: pitch %+5.1f..%+5.1f cents (mean %+.1f), two copies correlate %+.2f\n",
                         kExcNames[c[0]], kResNames[c[1]], lo, hi, sum / n, corr);
            tuned = tuned && lo > -18.0 && hi < 18.0 && std::fabs (sum / n) < 9.0;
            moves = moves && hi - lo > 3.0;
            independent = independent && std::fabs (corr) < 0.8;
        }
        check (steady, "Drift 0: every copy identical and repeatable");
        check (moves && tuned, "Drift 100 %: the pitch moves but the note stays in tune");
        check (independent, "Drift: two copies move independently");

        // repeated notes differ, and only with Drift
        {
            auto pair = [&] (float drift) {
                Params p = comboParams (0, 0); p.vibratoDepth = 0.0f; p.noise = 0.0f; p.release = 0.02f; p.drift = drift;
                Engine eng; eng.prepare (fs, 256); eng.setParams (p);
                const auto first = renderNote (eng, 57, 0.8f, fs, 0.3, 1.0), second = renderNote (eng, 57, 0.8f, fs, 0.3, 1.0);
                double d = 0, e = 1e-20;
                for (int i = 0; i < (int) (0.3 * fs); ++i) { const double x = first.L[(size_t) i], y = second.L[(size_t) i]; d += (x - y) * (x - y); e += x * x; }
                return 10.0 * std::log10 (d / e + 1e-20); };
            const double still = pair (0.0f), alive = pair (0.6f);
            std::printf ("  the same note twice, difference: Drift 0 %.0f dB, 60 %% %.0f dB\n", still, alive);
            check (still < -60.0 && alive > -30.0, "repeated notes vary with Drift only");
        }

        // hard plucks: whatever the seed, Drift must vary the tone and not make notes jump out
        {
            double lo = 1e9, hi = -1e9;
            for (float tone : { 0.55f, 0.85f })
            {
                Params p = comboParams (0, 0); p.vibratoDepth = 0.0f; p.tone = tone; p.noise = 0.05f; p.position = 0.3f; p.decay = 7.0f;
                auto level = [&] (uint32_t seed) { const auto r = play (p, seed, 1.0, 256); double e = 1e-20; for (float v : r.L) e += (double) v * v; return 10.0 * std::log10 (e); };
                p.drift = 0.0f; const double steadyLevel = level (1);
                p.drift = 0.3f;
                for (uint32_t seed = 1; seed <= 16; ++seed) { const double d = level (seed * 7919u) - steadyLevel; lo = std::min (lo, d); hi = std::max (hi, d); }
            }
            std::printf ("  hard plucks, Drift 30 %%, 16 seeds: level %+.1f..%+.1f dB against the steady note\n", lo, hi);
            check (lo > -2.0 && hi < 2.0, "hard plucks keep their level");
        }

        // every pairing at the extremes of Rate, with the knob moving
        bool stable = true;
        for (int e = 0; e < kNumExciters; ++e)
            for (int r = 0; r < kNumResonators; ++r)
            {
                Params p = comboParams (e, r); p.bodyMix = 0.7f; p.strange = (r % 2) ? 0.5f : 0.0f;
                Engine eng; eng.prepare (fs, 128); std::vector<float> L (128), R (128);
                for (int b = 0; b < 700; ++b)
                {
                    p.drift = (b / 60) % 3 * 0.5f; p.driftRate = (b / 90) % 2 ? 1.0f : 0.0f; eng.setParams (p);
                    if (b % 100 == 0) eng.noteOn (30 + (b / 100) * 9, 0.9f);
                    if (b == 600) eng.allNotesOff();
                    eng.render (L.data(), R.data(), 128);
                    for (int i = 0; i < 128; ++i) stable = stable && std::isfinite (L[(size_t) i]) && std::isfinite (R[(size_t) i]) && std::fabs (L[(size_t) i]) <= 1.0f;
                }
            }
        check (stable, "all pairings, Drift and Rate moving: stable");
    }
    }

    // ---------------------------------------------------------------- velocity -> bite
    if (inThisPart())
    {
    std::printf ("\n== Velocity to Bite ==\n");
    {
        const double fs = 48000.0;
        auto speaks = [&] (float vel, float vb) {
            double sum = 0;
            for (int note : { 55, 62, 69 })
            {
                Params p = comboParams (2, 1); p.vibratoDepth = 0; p.bodyMix = 0; p.attack = 0.02f; p.bite = 0.7f; p.velToBite = vb;
                Engine eng; eng.prepare (fs, 64); eng.setParams (p);
                Render rr = renderNote (eng, note, vel, fs, 1.0, 0.0);
                auto lv = [&] (double a, double b) { double r = 0; for (int i = (int) (a * fs); i < (int) (b * fs); ++i) r += (double) rr.L[(size_t) i] * rr.L[(size_t) i];
                                                     return 10.0 * std::log10 (r / ((b - a) * fs) + 1e-20); };
                const double fin = lv (0.8, 1.0); double t = 0;
                for (int k = 0; k < 80; ++k) if (lv (k * 0.01, k * 0.01 + 0.01) < fin - 3.0) t = (k + 1) * 0.01;
                sum += t;
            }
            return sum / 3.0; };
        const double off3 = speaks (0.3f, 0.0f), off10 = speaks (1.0f, 0.0f), on3 = speaks (0.3f, 0.7f), on10 = speaks (1.0f, 0.7f);
        std::printf ("  reed/cylinder speaks in: Vel->Bite 0%%: %.0f / %.0f ms (soft / hard); 70%%: %.0f / %.0f ms\n", off3 * 1000, off10 * 1000, on3 * 1000, on10 * 1000);
        if (! (std::fabs (off3 - off10) < 0.015 && on3 > on10 + 0.03)) ++failures;
        std::printf ("  %-58s %s\n", "Vel->Bite: hard notes start faster than soft ones", (std::fabs (off3 - off10) < 0.015 && on3 > on10 + 0.03) ? "ok" : "FAIL");
    }
    }

    // ---------------------------------------------------------------- presets
    if (inThisPart())
    {
    std::printf ("\n== Factory presets (phrase G3 C4 G4 C5; no pressure / full pressure) ==\n");
    for (const auto& preset : factoryPresets())
    {
        const double fs = 48000.0;
        double levels[2] {}; double worstCents = 0; bool finite = true, released = true;
        for (int pass = 0; pass < 3; ++pass)
        {
            // passes 0/1: level without / with pressure. Pass 2: pitch, with the sympathetic
            // strings muted (a note plus a string ringing a fifth below is genuinely periodic
            // at the lower pitch, which fools any pitch tracker).
            Params pp = preset.params;
            if (pass == 2) pp.symMix = 0.0f;
            Engine eng; eng.prepare (fs, 512); eng.setParams (pp);
            eng.setChannelPressure (pass == 0 ? 0.0f : 1.0f);   // (pass 2 also uses full pressure)
            const int notes[] = { 55, 60, 67, 72 };
            const int perNote = (int) (0.7 * fs), total = perNote * 4 + (int) ((isModal (preset.params.resonator) ? 45.0 : 5.0) * fs);
            std::vector<float> L ((size_t) total + 512), R ((size_t) total + 512);
            double sum = 0; int count = 0;
            for (int pos = 0; pos < total; pos += 512)
            {
                const int k = pos / perNote;
                if (pos % perNote < 512 && k < 4) { if (k > 0) eng.noteOff (notes[k - 1]); eng.noteOn (notes[k], 0.8f); }
                if (k == 4 && pos % perNote < 512) eng.noteOff (notes[3]);
                // Live Input: a sawtooth on the other track, playing the same notes
                float saw[512];
                if (pp.exSample == (int) ExSample::Live)
                {
                    const double f = 440.0 * std::exp2 ((notes[std::min (k, 3)] - 69) / 12.0);
                    for (int i = 0; i < 512; ++i) { const double ph = f * (pos + i) / fs; saw[i] = k < 4 ? 0.2f * (float) (2.0 * (ph - std::floor (ph)) - 1.0) : 0.0f; }
                    eng.setLiveInput (saw);
                }
                eng.render (L.data() + pos, R.data() + pos, 512);
                if (k == 4 && pos % perNote < 512 && pp.liveAlways) { pp.liveAlways = false; eng.setParams (pp); }   // (stays open by design)
                if (k > 4 && eng.activeVoiceCount() == 0) break;   // (bells ring for long; stop once silent)
            }
            for (int k = 0; k < 4; ++k)
            {
                const bool struck = preset.params.resonator == Resonator::Drum && preset.params.exciter == Exciter::Pluck;   // soon over
                const int a = k * perNote + (int) ((struck ? 0.0 : 0.25) * fs), len = (int) ((struck ? 0.15 : 0.35) * fs);
                double r = 0; for (int i = a; i < a + len; ++i) r += (double) L[(size_t) i] * L[(size_t) i];
                sum += r / len; ++count;
                if (std::string (preset.category) != "Strange" && ! isModal (preset.params.resonator) && pass == 2)
                {
                    const double expected = 440.0 * std::pow (2.0, (notes[k] - 69) / 12.0);
                    const double c = 1200.0 * std::log2 (estimatePitch (L.data() + a, len, fs) / expected);
                    // octave-equivalent error (the pitch tracker may pick a sub/super-octave)
                    const double ce = std::fabs (std::remainder (c, 1200.0));
                    worstCents = std::max (worstCents, ce);
                }
            }
            if (pass < 2) levels[pass] = 10.0 * std::log10 (sum / count + 1e-20);
            finite = finite && allFinite (L);
            released = released && eng.activeVoiceCount() == 0;
        }
        // attack: sustained realistic presets must speak quickly (level stays within 3 dB
        // of its final value from this point on), averaged over notes
        double settle = 0;
        if (std::string (preset.category) == "Realistic" && preset.params.exciter != Exciter::Pluck)
        {
            int n = 0;
            for (int note : { 48, 60, 72 })
            {
                Params pp = preset.params; pp.symMix = 0; pp.vibratoDepth = 0;
                Engine eng; eng.prepare (fs, 64); eng.setParams (pp);
                Render rr = renderNote (eng, note, 0.85f, fs, 1.4, 0.0);
                auto lv = [&] (double a, double b) { double r = 0; for (int i = (int) (a * fs); i < (int) (b * fs); ++i) r += (double) rr.L[(size_t) i] * rr.L[(size_t) i];
                                                     return 10.0 * std::log10 (r / ((b - a) * fs) + 1e-20); };
                const double fin = lv (1.2, 1.4); double t = 0;
                for (int k = 0; k < 110; ++k) if (lv (k * 0.01, k * 0.01 + 0.01) < fin - 3.0) t = (k + 1) * 0.01;
                settle += t; ++n;
            }
            settle /= n;
        }
        const bool pitched = std::string (preset.category) != "Strange" && ! isModal (preset.params.resonator);
        const bool ok = finite && released && levels[0] > -38.0 && levels[1] > -38.0
                        && levels[0] < -5.0 && levels[1] < -5.0 && (! pitched || worstCents < 15.0) && settle < 0.2;
        if (! ok) ++failures;
        std::printf ("  %-9s %-20s level %6.1f / %6.1f dB   %s  %s  %s\n", preset.category, preset.name, levels[0], levels[1],
                     pitched ? (std::string ("pitch err ") + std::to_string ((int) std::lround (worstCents)) + "c").c_str() : "           ",
                     settle > 0 ? (std::string ("speaks in ") + std::to_string ((int) std::lround (settle * 1000)) + " ms").c_str() : "                ",
                     ok ? "ok" : "FAIL");
    }
    }

    // ---------------------------------------------------------------- demos
    if (inThisPart())
    {
    std::printf ("\n== Writing demo WAVs to %s ==\n", outDir.c_str());
    struct Demo { const char* name; int e, r; float attack, vib, body; };
    const Demo demos[] = {
        { "pluck_string", 0, 0, 0.05f, 0.15f, 0.5f },
        { "bow_string",   1, 0, 0.12f, 0.35f, 0.4f },
        { "reed_cyl",     2, 1, 0.04f, 0.10f, 0.0f },
        { "reed_cone",    2, 2, 0.04f, 0.20f, 0.0f },
        { "lips_horn",    3, 4, 0.05f, 0.10f, 0.0f },
        { "jet_open",     4, 3, 0.06f, 0.30f, 0.0f },
        { "bow_cone",     1, 2, 0.10f, 0.20f, 0.2f },
        { "pluck_horn",   0, 4, 0.05f, 0.00f, 0.3f },
        { "reed_string",  2, 0, 0.05f, 0.15f, 0.4f },
    };
    for (const auto& dm : demos)
    {
        const double fs = 48000.0;
        Engine eng; eng.prepare (fs, 512);
        Params p = comboParams (dm.e, dm.r);
        p.attack = dm.attack; p.vibratoDepth = dm.vib; p.bodyMix = dm.body; p.release = 0.4f;
        if (dm.e == 0) p.decay = 5.0f;
        eng.setParams (p);

        const int phrase[][3] = { {50,0,2},{57,2,2},{62,4,2},{64,6,1},{65,7,1},{64,8,2},{62,10,2},
                                  {57,12,4},{50,12,4},{53,12,4} };
        const double beat = 0.32;
        const int total = (int) (19 * beat * fs);
        std::vector<float> L ((size_t) total), R ((size_t) total);
        for (int pos = 0; pos < total; pos += 64)
        {
            const double t0 = pos / fs, t1 = (pos + 64) / fs;
            for (auto& ev : phrase)
            {
                const double on = ev[1] * beat, off = (ev[1] + ev[2]) * beat - 0.03;
                if (on >= t0 && on < t1) eng.noteOn (ev[0], 0.85f);
                if (off >= t0 && off < t1) eng.noteOff (ev[0]);
            }
            eng.render (L.data() + pos, R.data() + pos, std::min (64, total - pos));
        }
        const std::string path = outDir + "/demo_" + dm.name + ".wav";
        writeWav (path, L, R, (int) fs);
        std::printf ("%s  (peak %.3f)\n", path.c_str(), peakOf (L));
    }
    }

    std::printf ("\n%s (%d failure%s)\n", failures ? "FAILED" : "PASSED", failures, failures == 1 ? "" : "s");
    return failures ? 1 : 0;
}
