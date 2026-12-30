// Filament - small FFT for the displays (not used for the sound)
#pragma once

#include "DspUtils.h"

#include <complex>
#include <vector>

namespace filament
{

// In-place radix-2 FFT; the size must be a power of two.
inline void fftInPlace (std::vector<std::complex<float>>& x)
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
            std::complex<double> w (1.0, 0.0);
            for (size_t k = 0; k < len / 2; ++k, w *= step)
            {
                const auto a = x[i + k], b = x[i + k + len / 2] * std::complex<float> (w);
                x[i + k] = a + b;
                x[i + k + len / 2] = a - b;
            }
        }
    }
}

} // namespace filament
