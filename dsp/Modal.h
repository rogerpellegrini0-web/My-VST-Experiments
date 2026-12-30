// Filament - waveguide physical modeling synth
// Drum, Bell and Gong. A string or a tube is one-dimensional: a delay loop gives all its
// partials at once. A drumhead, a bell and a plate vibrate in two dimensions, their partials
// follow no simple series, and so each is modelled as a bank of vibrating modes.
//
// It connects to the exciters like the waveguides do: `velocity()` is the wave arriving at the
// contact point, the exciter answers with an injection d, and each mode takes its share of it.
// The shares add up to at most 1, which keeps the junction passive with any exciter.
#pragma once

#include "DspUtils.h"

#include <array>

namespace filament
{

enum class ModalShape : int { Drum = 0, Bell = 1, Gong = 2 };

// What is fixed about each instrument: tuned once, shared by all voices.
struct ModeTable
{
    static constexpr int kModes = 48;
    static constexpr int kPositions = 33;
    std::array<float, kModes> ratio {};      // frequency / the note's
    std::array<float, kModes> driven {};     // weight when bowed or blown
    std::array<float, kModes> weight {};     // relative strength
    std::array<float, kModes> radiate {};    // output level and sign
    std::array<std::array<float, kPositions>, kModes> shape {};   // response at each strike position, squared

    static const ModeTable& get (ModalShape) noexcept;   // built on first use: call from prepare()
};

class ModalBank
{
public:
    static constexpr int kModes = ModeTable::kModes;

    struct Settings
    {
        ModalShape shape = ModalShape::Drum;
        float f = 100.0f;           // Hz
        float t60 = 1.0f;           // seconds, at ratio 1
        float damping = 0.5f;       // 0..1: how much faster high modes die
        float position = 0.5f;      // 0..1
        float stretch = 0.0f;       // 0..1: extra stiffness
        float scatter = 0.0f;       // 0..1: modes thrown off their places (Strange)
        bool  driven = false;       // bowed or blown: favour the mode that carries the pitch
        float wobble = 0.0f;        // phase of the slow shimmer that goes with it
    };

    void reset() noexcept { re.fill (0.0f); im.fill (0.0f); }
    void setup (const Settings&, double sampleRate) noexcept;

    // The three steps of one sample
    float velocity() noexcept;              // advance, and return the motion at the contact point
    void  inject (float d) noexcept;
    float output() const noexcept;

    // Gong: energy of the big slow modes spills into the many small ones
    float bigModes() const noexcept { float s = 0.0f; for (int k = 0; k < 8; ++k) s += re[(size_t) k]; return s; }
    void  injectSmallModes (float d) noexcept { for (int k = 12; k < kModes; ++k) re[(size_t) k] += w[(size_t) k] * d; }

    // for the display
    struct Mode { float ratio, level, ring; };
    Mode mode (int k) const noexcept;       // level is linear; ring in seconds; ratio 0 = unused

private:
    double fs = 48000.0;
    float baseHz = 100.0f;
    alignas (32) std::array<float, kModes> re {}, im {}, c {}, s {}, w {}, a {};
    std::array<float, kModes> loss {}, hz {};
};

} // namespace filament
