#include "Modal.h"

#include <algorithm>
#include <vector>

namespace filament
{

namespace
{
    constexpr double pi = 3.14159265358979323846;

    double besselJ (int m, double x)   // the integral form; the trapezoidal rule is exact enough at 128 points
    {
        double sum = 0.0;
        for (int i = 0; i < 128; ++i)
        {
            const double t = pi * (i + 0.5) / 128.0;
            sum += std::cos (m * t - x * std::sin (t));
        }
        return sum / 128.0;
    }

    // a repeatable -1..1 per mode
    float scatterOf (int k) noexcept
    {
        const float x = std::sin ((float) (k + 1) * 78.233f) * 437.5453f;
        return 2.0f * (x - std::floor (x)) - 1.0f;
    }

    // relative response of a circular mode with m nodal diameters at radius r (0 centre, 1 rim)
    void fillShape (std::array<float, ModeTable::kPositions>& out, int m, double z)
    {
        double mean = 1.0e-9;
        std::array<double, ModeTable::kPositions> v;
        for (int i = 0; i < ModeTable::kPositions; ++i)
        {
            const double position = (double) i / (ModeTable::kPositions - 1);
            const double r = 0.93 * (1.0 - position);   // 0: beside the rim, 1: dead centre
            const double j = besselJ (m, z * r);
            v[(size_t) i] = j * j;
        }
        for (int i = 0; i < 64; ++i) { const double r = (i + 0.5) / 64.0, j = besselJ (m, z * r); mean += 2.0 * r * j * j / 64.0; }
        for (int i = 0; i < ModeTable::kPositions; ++i) out[(size_t) i] = (float) std::min (6.0, v[(size_t) i] / mean);
    }

    ModeTable buildDrum()
    {
        // an ideal round membrane: the zeros of the Bessel functions
        struct Zero { double z; int m; };
        std::vector<Zero> zeros;
        for (int m = 0; m < 16; ++m)
        {
            double last = besselJ (m, m + 0.5);
            for (double x = m + 0.6; x < 26.0; x += 0.1)
            {
                const double now = besselJ (m, x);
                if (last * now < 0.0)
                {
                    double lo = x - 0.1, hi = x;
                    for (int i = 0; i < 40; ++i) { const double mid = 0.5 * (lo + hi); (besselJ (m, mid) * last > 0.0 ? lo : hi) = mid; }
                    zeros.push_back ({ lo, m });
                }
                last = now;
            }
        }
        std::sort (zeros.begin(), zeros.end(), [] (const Zero& x, const Zero& y) { return x.z < y.z; });
        ModeTable t;
        for (int k = 0; k < ModeTable::kModes; ++k)
        {
            const auto& zero = zeros[(size_t) k];
            t.ratio[(size_t) k] = (float) (zero.z / zeros[0].z);
            t.weight[(size_t) k] = 1.0f;
            // modes with many nodal lines push the air less
            t.radiate[(size_t) k] = (k % 2 ? -1.0f : 1.0f) / (1.0f + 0.18f * (float) zero.m);
            fillShape (t.shape[(size_t) k], zero.m, zero.z);
        }
        return t;
    }

    ModeTable buildBell()
    {
        // hum, prime, tierce, quint, nominal ... of a church bell. Each is a pair, very
        // slightly apart (no bell is perfectly round): the slow beating of a ringing bell.
        static constexpr float kRatio[24] = { 0.5f, 1.0f, 1.183f, 1.506f, 2.0f, 2.514f, 2.662f, 3.011f, 4.166f, 5.433f, 6.796f, 8.215f,
                                              9.685f, 11.18f, 12.72f, 14.31f, 15.94f, 17.62f, 19.33f, 21.09f, 22.88f, 24.71f, 26.57f, 28.47f };
        static constexpr float kLevel[24] = { 0.25f, 1.3f, 0.9f, 0.4f, 1.1f, 0.35f, 0.5f, 0.7f, 0.8f, 0.7f, 0.6f, 0.5f,
                                              0.45f, 0.4f, 0.35f, 0.32f, 0.3f, 0.27f, 0.25f, 0.23f, 0.2f, 0.18f, 0.16f, 0.15f };
        // how the strike height changes each partial: number of nodal rings between lip and crown
        static constexpr float kRings[24] = { 0, 1, 1, 1, 0, 2, 1, 0.5f, 0.6f, 0.7f, 0.8f, 0.9f, 1, 1.1f, 1.2f, 1.3f, 1.4f, 1.5f, 1.6f, 1.7f, 1.8f, 1.9f, 2, 2.1f };
        ModeTable t;
        for (int k = 0; k < ModeTable::kModes; ++k)
        {
            const int i = k / 2;
            const float split = i == 1 ? 0.0006f : 0.0012f + 0.0006f * scatterOf (i);
            t.ratio[(size_t) k] = kRatio[i] * (1.0f + (k % 2 ? 0.5f : -0.5f) * split);
            t.weight[(size_t) k] = kLevel[i] * (k % 2 ? 0.35f : 0.65f);
            t.radiate[(size_t) k] = i % 2 ? -1.0f : 1.0f;
            for (int j = 0; j < ModeTable::kPositions; ++j)
            {
                const float height = (float) j / (float) (ModeTable::kPositions - 1);
                const float cs = std::cos (kPi * 0.5f * height * (kRings[i] + 0.5f));
                t.shape[(size_t) k][(size_t) j] = 0.12f + 1.4f * cs * cs;
            }
        }
        return t;
    }

    ModeTable buildGong()
    {
        // a round plate: the first modes are known, above them they crowd ever more irregularly.
        // The pitch is that of the mode without nodal lines through the centre, the loudest one.
        struct Known { float ratio; int m; };
        static constexpr Known kKnown[12] = { { 0.578f, 2 }, { 1.0f, 0 }, { 1.347f, 3 }, { 2.26f, 1 }, { 2.376f, 4 }, { 3.642f, 5 },
                                              { 3.879f, 2 }, { 4.243f, 0 }, { 5.156f, 6 }, { 5.821f, 3 }, { 6.59f, 1 }, { 7.4f, 7 } };
        ModeTable t;
        for (int k = 0; k < ModeTable::kModes; ++k)
        {
            const float up = (float) (k - 11) / (float) (ModeTable::kModes - 12);
            const float ratio = k < 12 ? kKnown[k].ratio : 7.4f * std::pow (9.0f, up) * (1.0f + 0.035f * scatterOf (k));
            const int m = k < 12 ? kKnown[k].m : (k * 5) % 9;
            t.ratio[(size_t) k] = ratio;
            t.weight[(size_t) k] = k == 1 ? 1.5f : (k < 12 ? 1.0f : 1.6f);   // the crowd stands for many more modes
            t.radiate[(size_t) k] = (k % 2 ? -1.0f : 1.0f);
            // a plate's wavelength shrinks with the square root of frequency
            fillShape (t.shape[(size_t) k], m, 3.0 * std::sqrt ((double) ratio));
            for (auto& v : t.shape[(size_t) k]) v = 0.08f + 0.92f * v;
        }
        return t;
    }
}

const ModeTable& ModeTable::get (ModalShape shape) noexcept
{
    static const auto tables = []
    {
        std::array<ModeTable, 3> all { buildDrum(), buildBell(), buildGong() };
        for (auto& t : all)
            for (size_t k = 0; k < (size_t) kModes; ++k)
            {
                // A bow or a reed settles on whichever mode answers best. Left alone that is often
                // a high one, so lean towards the mode at the note's own pitch.
                const float r = t.ratio[k];
                const bool carrier = std::fabs (r - 1.0f) < 0.01f;
                t.driven[k] = t.weight[k] * (carrier ? 2.0f : (r < 1.0f ? 0.15f : 0.25f * std::pow (r, -1.3f)));
            }
        return all;
    }();
    return tables[(size_t) shape];
}

void ModalBank::setup (const Settings& p, double sampleRate) noexcept
{
    const ModeTable& t = ModeTable::get (p.shape);
    fs = sampleRate;
    baseHz = p.f;

    static constexpr float kSlope[3][3] = { { 0.35f, 1.0f, 2.4f }, { 0.25f, 0.75f, 1.9f }, { 0.1f, 0.45f, 1.5f } };
    const auto& slopes = kSlope[(int) p.shape];
    const float slope = p.damping < 0.5f ? lerpf (slopes[0], slopes[1], 2.0f * p.damping) : lerpf (slopes[1], slopes[2], 2.0f * p.damping - 1.0f);

    const float pos = clampf (p.position, 0.0f, 1.0f) * (float) (ModeTable::kPositions - 1);
    const int   i   = std::min (ModeTable::kPositions - 2, (int) pos);
    const float fr  = pos - (float) i;

    const float b = 0.02f * p.stretch * p.stretch;
    // a mode's share: like the partials of a string of the same pitch
    // A bow or reed touches lightly, or its grip would pull the pitch in between the modes; a
    // bell, ringing longest, needs a firmer touch to start in reasonable time.
    static constexpr float kTouch[3] = { 0.12f, 0.5f, 0.12f };
    const float share = (p.driven ? 4.0f * kTouch[(int) p.shape] : 4.0f) * p.f / (float) fs;
    const float top = 0.42f * (float) fs;

    float total = 0.0f;
    for (int k = 0; k < kModes; ++k)
    {
        const auto n = (size_t) k;
        float r = t.ratio[n];
        if (b > 0.0f) r *= std::sqrt ((1.0f + b * r * r) / (1.0f + b));
        if (p.scatter > 0.0f)
            r *= std::exp2 (p.scatter * ((k < 2 ? 0.05f : 0.32f) * scatterOf (k) + 0.02f * std::sin (p.wobble + 1.7f * (float) k)));
        hz[n] = r * p.f;
        if (hz[n] >= top || hz[n] < 10.0f)
        {
            w[n] = 0.0f; hz[n] = 0.0f;
            c[n] = 0.0f; s[n] = 0.0f;
            continue;
        }
        const float t60 = std::max (0.004f, p.t60 * std::pow (r, -slope));
        const float gain = std::max (0.0f, 1.0f - 6.9078f / (t60 * (float) fs));
        const float th = kTwoPi * hz[n] / (float) fs;
        loss[n] = 1.0f - gain;
        c[n] = gain * std::cos (th);
        s[n] = gain * std::sin (th);
        w[n] = share * (p.driven ? t.driven[n] : t.weight[n]) * (t.shape[n][(size_t) i] + fr * (t.shape[n][(size_t) i + 1] - t.shape[n][(size_t) i]));
        a[n] = t.radiate[n];
        total += w[n];
    }
    if (total > 1.0f)
        for (auto& x : w) x /= total;
}

float ModalBank::velocity() noexcept
{
    float s0 = 0.0f, s1 = 0.0f, s2 = 0.0f, s3 = 0.0f;
    for (size_t k = 0; k < (size_t) kModes; ++k)
    {
        const float x = re[k] * c[k] - im[k] * s[k];
        im[k] = re[k] * s[k] + im[k] * c[k];
        re[k] = x;
    }
    for (size_t k = 0; k < (size_t) kModes; k += 4) { s0 += re[k]; s1 += re[k + 1]; s2 += re[k + 2]; s3 += re[k + 3]; }
    return (s0 + s1) + (s2 + s3);
}

void ModalBank::inject (float d) noexcept
{
    for (size_t k = 0; k < (size_t) kModes; ++k) re[k] += w[k] * d;
}

float ModalBank::output() const noexcept
{
    float s0 = 0.0f, s1 = 0.0f, s2 = 0.0f, s3 = 0.0f;
    for (size_t k = 0; k < (size_t) kModes; k += 4)
    {
        s0 += a[k] * im[k]; s1 += a[k + 1] * im[k + 1]; s2 += a[k + 2] * im[k + 2]; s3 += a[k + 3] * im[k + 3];
    }
    return (s0 + s1) + (s2 + s3);
}

ModalBank::Mode ModalBank::mode (int k) const noexcept
{
    const auto n = (size_t) k;
    if (hz[n] <= 0.0f || w[n] <= 0.0f) return { 0.0f, 0.0f, 0.0f };
    return { hz[n] / baseHz, w[n] * std::fabs (a[n]) / std::max (1.0e-7f, loss[n]), 6.9078f / (std::max (1.0e-7f, loss[n]) * (float) fs) };
}

} // namespace filament
