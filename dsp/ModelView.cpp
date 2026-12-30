#include "ModelView.h"

#include <algorithm>

namespace filament
{

namespace
{
    using cd = std::complex<double>;
    constexpr int kFftSize = 8192;

    void transform (std::vector<std::complex<float>>& x)   // in-place radix-2 FFT
    {
        const size_t n = x.size();
        for (size_t i = 1, j = 0; i < n; ++i)
        {
            size_t bit = n >> 1;
            for (; j & bit; bit >>= 1) j ^= bit;
            j ^= bit;
            if (i < j) std::swap (x[i], x[j]);
        }
        for (size_t len = 2; len <= n; len <<= 1)
        {
            const auto step = std::polar (1.0, -2.0 * (double) kPi / (double) len);
            for (size_t i = 0; i < n; i += len)
            {
                cd w (1.0, 0.0);
                for (size_t k = 0; k < len / 2; ++k, w *= step)
                {
                    const auto a = x[i + k], b = x[i + k + len / 2] * std::complex<float> (w);
                    x[i + k] = a + b;
                    x[i + k + len / 2] = a - b;
                }
            }
        }
    }

    float roundUp (float seconds)   // 1-2-5 steps, so the time axis stays put while a knob moves
    {
        for (float decade = 0.001f; decade < 10.0f; decade *= 10.0f)
            for (float m : { 1.0f, 2.0f, 5.0f })
                if (seconds <= decade * m * 1.001f) return decade * m;
        return 10.0f;
    }
}

ModelView::ModelView (double sampleRate) : fs (sampleRate)
{
    library.build (fs);
    voice.prepare (fs, 12345u, 12345u);
    voice.setSampleLibrary (&library);
    data.sampleRate = fs;
}

void ModelView::setUserSample (std::vector<float> samples)
{
    user = std::move (samples);
    library.setUser (user.empty() ? nullptr : user.data(), (int) user.size());
}

const ModelViewData& ModelView::analyse (Params p, int note, float velocity)
{
    p.drift = 0.0f;
    p.vibratoDepth = 0.0f;
    data.sustained = p.exciter != Exciter::Pluck;
    data.noteHz = 440.0f * std::exp2 (((float) note - 69.0f) / 12.0f);

    // How much to record: a plucked note's burst (or sample), or the attack of a sustained one
    // and then its steady state. The spectrum is taken once the note is under way.
    const float attack = data.sustained ? clampf (p.attack, 0.001f, 1.8f) : 0.0f;
    const float sampleTime = p.exSample > 0 && p.exSampleLevel > 0.0f ? std::min (2.0f, p.exSampleLength) : 0.0f;
    const int spectrumStart = (int) ((data.sustained ? attack + 0.12f : 0.03f) * (float) fs);
    const int steady = (int) (4.0 * fs / data.noteHz) + 1;
    const int total = std::max ({ spectrumStart + kFftSize + steady, (int) (sampleTime * (float) fs), (int) (0.1 * fs) });

    // Two blocks: the partials are read after the first, before Strange's level-dependent
    // stages have anything to work on.
    data.excitation.assign ((size_t) total, 0.0f);
    output.assign ((size_t) total, 0.0f);
    voice.prepareView (note, velocity, p);
    combDelay = p.exciter == Exciter::Pluck && ! voice.twoSegment ? voice.pluckComb : 0;
    const VoiceMod mod;
    voice.tap = data.excitation.data();
    voice.render (output.data(), 1, p, mod);
    findPartials();
    voice.render (output.data() + 1, total - 1, p, mod);
    voice.tap = nullptr;

    // the visible window
    float peak = 0.0f;
    for (float v : data.excitation) peak = std::max (peak, std::fabs (v));
    if (data.sustained)
    {
        data.windowSeconds = std::min (2.0f, roundUp (std::max (0.1f, attack + 0.05f)));
        data.steadyStart = spectrumStart + kFftSize;
        data.steadyLength = steady - 1;
    }
    else
    {
        int last = total - 1;
        while (last > 0 && std::fabs (data.excitation[(size_t) last]) <= 0.01f * peak) --last;
        data.windowSeconds = roundUp ((float) ((double) (last + 1) / fs));
        data.steadyStart = data.steadyLength = 0;
    }

    // silence up to the end of the window
    data.excitation.resize (std::max (data.excitation.size(), (size_t) std::ceil ((double) data.windowSeconds * fs)), 0.0f);

    findSpectrum (spectrumStart);
    return data;
}

// The resonator is a loop: a partial sits wherever the phase around it is a whole number of
// turns, resonates in proportion to 1 / (1 - loop gain), and rings according to how much each
// trip around the loop loses.
void ModelView::findPartials()
{
    data.partials.clear();
    const Voice& v = voice;
    const bool single = ! v.twoSegment;

    struct Response { cd loop; double level; };
    auto delay = [] (float d, double w)   // the fractional delay, with its interpolator's loss
    {
        return std::polar ((double) DelayLine::interpolationMagnitude (d, (float) w), -w * (double) d);
    };
    auto respond = [&] (double w)
    {
        const cd z1 = std::polar (1.0, -w), z2 = z1 * z1;
        cd filters = (1.0 - (double) v.loopLP.p) / (1.0 - (double) v.loopLP.p * z1);
        for (const auto& ap : v.disp) filters *= ((double) ap.a + z1) / (1.0 + (double) ap.a * z1);
        if (v.scramble > 0.0f)
            for (const auto& s : v.scramblers)
                filters *= ((double) s.a2 + (double) s.a1 * z1 + z2) / (1.0 + (double) s.a1 * z1 + (double) s.a2 * z2);
        if (v.satDrive > 1.0f)
            filters *= (double) v.satBoost * (1.0 - z1) / (1.0 - (double) v.chaosHp.r * z1);

        const cd bore = delay (v.dA, w);
        Response r;
        cd out;
        if (single)
        {
            cd back = (double) (v.reflSign * v.loopGain) * bore * filters;
            if (v.useLoopDc) back *= (1.0 - z1) / (1.0 - (double) v.loopDc.r * z1);
            r.loop = back;
            out = v.resonator == Resonator::Horn ? bore - back : bore;
            if (combDelay > 0) out *= 1.0 - std::polar (1.0, -w * (double) combDelay);
        }
        else
        {
            const cd far = -(double) v.loopGain * bore * filters, near = -delay (v.dB, w);
            r.loop = far * near;
            out = v.resonator == Resonator::String ? far * (1.0 + near) : (1.0 + near) * (1.0 + far);
        }
        r.level = std::abs (out) / std::max (1.0e-4, 1.0 - std::abs (r.loop));
        return r;
    };

    const double w0 = 2.0 * (double) kPi * (double) data.noteHz / fs;
    const double step = w0 / 32.0, end = std::min ((double) ModelViewData::kMaxRatio * w0, 0.9 * (double) kPi);
    double w = 0.3 * w0;
    cd previous = respond (w).loop;
    double strongest = 1.0e-9;
    while (w + step <= end)
    {
        const cd next = respond (w + step).loop;
        const double before = std::arg (previous), turned = std::arg (next / previous);
        if (before > 0.0 && before + turned <= 0.0 && turned < 0.0)   // passed a whole turn
        {
            double lo = w, hi = w + step;
            for (int i = 0; i < 20; ++i)
            {
                const double mid = 0.5 * (lo + hi);
                (std::arg (respond (mid).loop) > 0.0 ? lo : hi) = mid;
            }
            const auto at = respond (lo);
            const double trip = -std::arg (respond (lo + 1.0e-3 * w0).loop / at.loop) / (1.0e-3 * w0);   // samples
            const double gain = std::abs (at.loop);
            Partial part;
            part.ratio = (float) (lo / w0);
            part.level = (float) at.level;
            part.ring  = gain >= 1.0 ? Partial::kEndless
                                     : (float) std::min ((double) Partial::kEndless, 6.9078 * std::max (1.0, trip) / (-std::log (std::max (1.0e-9, gain)) * fs));
            data.partials.push_back (part);
            strongest = std::max (strongest, at.level);
        }
        previous = next;
        w += step;
    }
    for (auto& part : data.partials)
        part.level = std::min (0.0f, 20.0f * (float) std::log10 (std::max (1.0e-9, (double) part.level) / strongest));
}

void ModelView::findSpectrum (int start)
{
    fft.assign ((size_t) kFftSize, {});
    for (int i = 0; i < kFftSize; ++i)
        fft[(size_t) i] = output[(size_t) (start + i)] * (0.5f - 0.5f * std::cos (kTwoPi * (float) i / (float) kFftSize));
    transform (fft);

    auto& s = data.spectrum;
    s.assign ((size_t) ModelViewData::kSpectrumPoints, 0.0f);
    const double binsPerPoint = (double) ModelViewData::kMaxRatio * data.noteHz / fs * kFftSize / ModelViewData::kSpectrumPoints;
    float top = 1.0e-9f;
    for (size_t k = 0; k < s.size(); ++k)
    {
        // a little wider than the point itself, so narrow peaks stay visible
        const int from = std::max (0, (int) std::floor (((double) k - 0.75) * binsPerPoint)), to = std::max (from + 1, (int) std::ceil (((double) k + 1.75) * binsPerPoint));
        for (int b = from; b < std::min (to, kFftSize / 2); ++b) s[k] = std::max (s[k], std::abs (fft[(size_t) b]));
        top = std::max (top, s[k]);
    }
    for (auto& x : s) x = std::max (ModelViewData::kFloorDb, 20.0f * std::log10 (std::max (1.0e-9f, x / top)));
}

} // namespace filament
