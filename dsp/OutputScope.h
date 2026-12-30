// Filament - waveguide physical modeling synth
// The live output display: the audio thread drops the finished sound into a ring buffer
// (wait-free, nothing is allocated or locked); the editor turns the latest stretch into a
// steady waveform, a spectrum and a level.
#pragma once

#include "Fft.h"

#include <array>
#include <atomic>
#include <cstdint>
#include <vector>

namespace filament
{

class OutputScope
{
public:
    static constexpr int kWavePoints = 256;       // kCycles cycles of the note
    static constexpr int kCycles = 4;
    static constexpr int kBands = 160;            // log-spaced, kLowHz .. kHighHz
    static constexpr float kLowHz = 30.0f, kHighHz = 18000.0f;
    static constexpr float kFloorDb = -90.0f;

    // --- audio thread
    void setSampleRate (double rate) noexcept { sampleRate.store (rate, std::memory_order_relaxed); }
    void push (const float* left, const float* right, int n) noexcept;

    // --- editor: only while someone is watching is anything written
    void watch (bool on) noexcept { watchers.fetch_add (on ? 1 : -1, std::memory_order_relaxed); }

private:
    friend class ScopeReader;
    static constexpr int kSize = 1 << 16;         // 0.3 s even at 192 kHz
    std::array<std::atomic<float>, kSize> ring {};
    std::array<std::atomic<float>, kSize> peaks {};   // the louder channel, for the level
    std::atomic<uint32_t> written { 0 };
    std::atomic<int> watchers { 0 };
    std::atomic<double> sampleRate { 48000.0 };
};

// Message-thread side, one per open editor.
class ScopeReader
{
public:
    ScopeReader();

    struct Frame
    {
        std::array<float, OutputScope::kWavePoints> wave {};   // -1..1 full scale
        std::array<float, OutputScope::kBands> bands {};       // dBFS, falls back slowly
        float peakDb = OutputScope::kFloorDb;                  // since the last frame, falls back slowly
        bool  silent = true;                                   // nothing left to draw
    };

    // Call about 30 times a second. `noteHz` sets the length of the waveform shown.
    const Frame& update (const OutputScope& source, float noteHz);

    static float bandHz (float band) noexcept
    {
        return OutputScope::kLowHz * std::pow (OutputScope::kHighHz / OutputScope::kLowHz, band / (float) (OutputScope::kBands - 1));
    }

private:
    static constexpr int kFftSize = 4096;
    Frame frame;
    std::vector<float> recent;
    std::vector<std::complex<float>> fft;
    uint32_t lastWritten = 0;
    int   idle = 10;      // updates since the last new sound
    float lastHz = 0.0f;
    bool first = true, aligned = false;
};

} // namespace filament
