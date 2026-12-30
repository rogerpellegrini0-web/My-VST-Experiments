// Filament - waveguide physical modeling synth
// Sampled exciters ("commuted synthesis"): a short recorded-style excitation - a pick
// scrape, a felt hammer, the knock of an instrument body, a breath chiff - is fed into the
// resonator at the start of each note. The waveguide then carries the note, so it stays
// tunable and playable. With an instrument body's impulse response as the excitation, the
// body is "commuted" into the start of the note (Smith / Karjalainen), which is one of the
// most effective ways to make a plucked or struck model sound real.
//
// The built-in excitations are synthesised once, deterministically, at the engine's sample
// rate (no audio files are shipped). A user sample (a WAV loaded in the plugin) can be added.
#pragma once

#include "DspUtils.h"

#include <array>
#include <vector>

namespace filament
{

enum class ExSample : int
{
    Off = 0,
    Pick,             // plectrum click and string scrape
    Finger,           // soft flesh pluck
    FeltHammer,       // piano hammer: a rounded, compressive thump
    WoodMallet,       // marimba-like wooden knock
    MetalTap,         // inharmonic metal ring
    GuitarBody,       // pick through an acoustic guitar body (commuted body)
    ViolinBody,       // tap on a violin body (commuted body)
    Soundboard,       // hammer through a piano soundboard (commuted body)
    BreathChiff,      // breathy onset of a flute / pipe
    BowScrape,        // the grainy catch of a bow
    TongueSlap,       // saxophone slap-tongue pop
    User,             // a loaded sample
    Live,             // no sample: another track, live (Engine::setLiveInput)
    Count
};

constexpr int kNumExSamples = (int) ExSample::Count;

// A view of one excitation: mono, at the engine's sample rate, peak about 1.
struct SampleRef
{
    const float* data = nullptr;
    int length = 0;
    bool valid() const noexcept { return data != nullptr && length > 0; }
};

class ExciterSampleLibrary
{
public:
    void build (double sampleRate);   // allocates: call from prepare
    SampleRef get (ExSample s) const noexcept;
    // The user sample's data is owned by the caller and must stay valid while set.
    void setUser (const float* data, int length) noexcept { user = { data, length }; }
    bool built() const noexcept { return builtRate > 0.0; }

private:
    double builtRate = 0.0;
    std::array<std::vector<float>, kNumExSamples> tables;
    SampleRef user;
};

} // namespace filament
