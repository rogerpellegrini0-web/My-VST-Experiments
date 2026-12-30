// Filament - waveguide physical modeling synth
// Factory presets. Each preset starts from the default Params and changes only what it
// needs, so every parameter (voice mode, expression, Strange...) is always fully defined.
#pragma once

#include "Params.h"

#include <string>
#include <vector>

namespace filament
{

struct Preset
{
    const char* category;   // "Realistic", "Hybrid", "Strange"
    const char* name;
    Params params;
};

inline std::vector<Preset> factoryPresets()
{
    std::vector<Preset> list;
    auto add = [&list] (const char* category, const char* name, auto&& edit)
    {
        Params p;
        edit (p);
        list.push_back ({ category, name, p });
    };

    using E = Exciter;
    using R = Resonator;
    using M = VoiceMode;

    // ------------------------------------------------------------------ Realistic
    add ("Realistic", "Init", [] (Params&) {});

    add ("Realistic", "Nylon Guitar", [] (Params& p) {
        p.exciter = E::Pluck; p.resonator = R::String;
        p.tone = 0.38f; p.noise = 0.12f; p.position = 0.55f;
        p.decay = 3.5f; p.damping = 0.58f; p.stiffness = 0.05f; p.release = 0.35f;
        p.vibratoDepth = 0.05f; p.bodyMix = 0.6f; p.bodySize = 0.55f; });

    add ("Realistic", "Steel Guitar", [] (Params& p) {
        p.exciter = E::Pluck; p.resonator = R::String;
        p.tone = 0.72f; p.noise = 0.18f; p.position = 0.4f;
        p.decay = 5.0f; p.damping = 0.35f; p.stiffness = 0.18f; p.release = 0.4f;
        p.vibratoDepth = 0.0f; p.bodyMix = 0.5f; p.bodySize = 0.42f; p.levelDb = -1.0f; });

    add ("Realistic", "Concert Harp", [] (Params& p) {
        p.exciter = E::Pluck; p.resonator = R::String;
        p.tone = 0.42f; p.noise = 0.08f; p.position = 0.7f;
        p.decay = 6.5f; p.damping = 0.45f; p.stiffness = 0.12f; p.release = 1.2f;
        p.vibratoDepth = 0.0f; p.bodyMix = 0.3f; p.bodySize = 0.75f; p.polyVoices = 32;
        });

    add ("Realistic", "Hammered Dulcimer", [] (Params& p) {
        p.exciter = E::Pluck; p.resonator = R::String;
        p.tone = 0.85f; p.noise = 0.05f; p.position = 0.3f;
        p.decay = 7.0f; p.damping = 0.3f; p.stiffness = 0.25f; p.release = 1.5f;
        p.vibratoDepth = 0.0f; p.bodyMix = 0.35f; p.bodySize = 0.6f; p.levelDb = 3.0f; });

    add ("Realistic", "Cello", [] (Params& p) {
        p.exciter = E::Bow; p.resonator = R::String;
        p.tone = 0.5f; p.shape = 0.5f; p.pressure = 0.75f; p.noise = 0.15f; p.attack = 0.03f;
        p.position = 0.5f; p.decay = 4.0f; p.damping = 0.55f; p.stiffness = 0.08f; p.release = 0.5f;
        p.vibratoRate = 5.2f; p.vibratoDepth = 0.35f; p.atToBreath = 0.35f;
        p.bodyMix = 0.55f; p.bodySize = 0.78f; p.bite = 0.9f; p.velToBite = 0.65f;
        });

    add ("Realistic", "Violin", [] (Params& p) {
        p.exciter = E::Bow; p.resonator = R::String;
        p.tone = 0.55f; p.shape = 0.5f; p.pressure = 0.8f; p.noise = 0.18f; p.attack = 0.02f;
        p.position = 0.42f; p.decay = 3.5f; p.damping = 0.5f; p.stiffness = 0.06f; p.release = 0.4f;
        p.vibratoRate = 5.8f; p.vibratoDepth = 0.4f; p.atToBreath = 0.35f;
        p.bodyMix = 0.55f; p.bodySize = 0.32f; p.bite = 1.0f; p.velToBite = 0.65f;
        });

    add ("Realistic", "Clarinet", [] (Params& p) {
        p.exciter = E::Reed; p.resonator = R::CylindricalTube;
        p.tone = 0.5f; p.shape = 0.5f; p.pressure = 0.55f; p.noise = 0.12f; p.attack = 0.02f;
        p.damping = 0.45f; p.release = 0.15f;
        p.vibratoDepth = 0.08f; p.voiceMode = M::Legato; p.glide = 0.03f; p.atToBreath = 0.35f;
        p.bodyMix = 0.05f; p.bite = 0.7f; p.velToBite = 0.65f;
        });

    add ("Realistic", "Alto Sax", [] (Params& p) {
        p.exciter = E::Reed; p.resonator = R::ConicalTube;
        p.tone = 0.55f; p.shape = 0.45f; p.pressure = 0.6f; p.noise = 0.2f; p.attack = 0.02f;
        p.damping = 0.5f; p.release = 0.15f;
        p.vibratoRate = 5.0f; p.vibratoDepth = 0.25f; p.voiceMode = M::Legato; p.glide = 0.04f;
        p.atToBreath = 0.35f; p.growl = 0.08f; p.bodyMix = 0.05f; p.bite = 0.7f; p.velToBite = 0.65f;
        });

    add ("Realistic", "Oboe", [] (Params& p) {
        p.exciter = E::Reed; p.resonator = R::ConicalTube;
        p.tone = 0.42f; p.shape = 0.6f; p.pressure = 0.55f; p.noise = 0.1f; p.attack = 0.02f;
        p.position = 0.7f; p.damping = 0.3f; p.release = 0.12f;
        p.vibratoRate = 5.5f; p.vibratoDepth = 0.2f; p.voiceMode = M::Legato; p.glide = 0.02f;
        p.atToBreath = 0.35f; p.bodyMix = 0.0f; p.bite = 0.6f; p.velToBite = 0.65f;
        });

    add ("Realistic", "Trumpet", [] (Params& p) {
        p.exciter = E::Lips; p.resonator = R::Horn;
        p.tone = 0.6f; p.shape = 0.45f; p.pressure = 0.65f; p.noise = 0.1f; p.attack = 0.02f;
        p.damping = 0.3f; p.release = 0.12f;
        p.vibratoDepth = 0.12f; p.voiceMode = M::Legato; p.glide = 0.03f; p.atToBreath = 0.3f;
        p.bodyMix = 0.0f; p.bite = 0.8f; p.velToBite = 0.65f;
        });

    add ("Realistic", "French Horn", [] (Params& p) {
        p.exciter = E::Lips; p.resonator = R::Horn;
        p.tone = 0.4f; p.shape = 0.55f; p.pressure = 0.45f; p.noise = 0.06f; p.attack = 0.04f;
        p.damping = 0.6f; p.release = 0.25f;
        p.vibratoDepth = 0.08f; p.voiceMode = M::Legato; p.glide = 0.05f; p.atToBreath = 0.35f;
        p.bodyMix = 0.2f; p.bodySize = 0.85f; p.bite = 0.5f; p.velToBite = 0.65f;
        });

    add ("Realistic", "Flute", [] (Params& p) {
        p.exciter = E::Jet; p.resonator = R::OpenTube;
        p.tone = 0.5f; p.shape = 0.5f; p.pressure = 0.55f; p.noise = 0.3f; p.attack = 0.04f;
        p.damping = 0.5f; p.release = 0.15f;
        p.vibratoRate = 5.0f; p.vibratoDepth = 0.35f; p.voiceMode = M::Legato; p.glide = 0.03f;
        p.atToBreath = 0.35f; p.bodyMix = 0.0f; p.bite = 0.6f; p.velToBite = 0.65f;
        });

    add ("Realistic", "Pan Pipe", [] (Params& p) {
        p.exciter = E::Jet; p.resonator = R::OpenTube;
        p.tone = 0.42f; p.shape = 0.45f; p.pressure = 0.5f; p.noise = 0.55f; p.attack = 0.04f;
        p.damping = 0.65f; p.release = 0.25f;
        p.vibratoDepth = 0.0f; p.atToBreath = 0.3f; p.bodyMix = 0.0f; p.bite = 0.8f; p.velToBite = 0.65f;
        });

    // Instruments built on bridge buzz and sympathetic strings. The Sympathetic Key
    // defaults to C: set it to the key (or drone) of the music.
    add ("Realistic", "Sitar", [] (Params& p) {
        p.exciter = E::Pluck; p.resonator = R::String;
        p.tone = 0.75f; p.noise = 0.1f; p.position = 0.3f;
        p.decay = 6.0f; p.damping = 0.2f; p.stiffness = 0.1f; p.buzz = 0.7f; p.release = 1.5f;
        p.vibratoDepth = 0.0f; p.voiceMode = M::Legato; p.glide = 0.08f; p.bendRange = 4.0f;
        p.symMix = 0.45f; p.symTuning = 2; p.symDecay = 8.0f;
        p.bodyMix = 0.45f; p.bodySize = 0.6f; p.levelDb = 0.0f; });

    add ("Realistic", "Tanpura", [] (Params& p) {
        p.exciter = E::Pluck; p.resonator = R::String;
        p.tone = 0.45f; p.noise = 0.08f; p.position = 0.5f;
        p.decay = 12.0f; p.damping = 0.15f; p.stiffness = 0.05f; p.buzz = 0.9f; p.release = 3.0f;
        p.vibratoDepth = 0.0f; p.bodyMix = 0.5f; p.bodySize = 0.75f; p.polyVoices = 32;
        });

    add ("Realistic", "Sarangi", [] (Params& p) {
        p.exciter = E::Bow; p.resonator = R::String;
        p.tone = 0.5f; p.pressure = 0.7f; p.noise = 0.2f; p.attack = 0.04f;
        p.position = 0.45f; p.decay = 4.0f; p.damping = 0.5f; p.buzz = 0.25f; p.release = 0.5f;
        p.vibratoRate = 5.5f; p.vibratoDepth = 0.35f; p.voiceMode = M::Legato; p.glide = 0.06f;
        p.atToBreath = 0.35f; p.symMix = 0.5f; p.symTuning = 1; p.symDecay = 6.0f;
        p.bodyMix = 0.5f; p.bodySize = 0.55f; p.bite = 0.8f; p.velToBite = 0.65f;
        });

    add ("Realistic", "Santoor", [] (Params& p) {
        p.exciter = E::Pluck; p.resonator = R::String;
        p.tone = 0.85f; p.noise = 0.05f; p.position = 0.25f;
        p.decay = 4.0f; p.damping = 0.35f; p.stiffness = 0.15f; p.release = 2.0f;
        p.vibratoDepth = 0.0f; p.symMix = 0.35f; p.symTuning = 0; p.symDecay = 5.0f;
        p.bodyMix = 0.4f; p.bodySize = 0.65f; p.levelDb = 3.0f; p.polyVoices = 32;
        });

    add ("Realistic", "Dizi", [] (Params& p) {
        p.exciter = E::Jet; p.resonator = R::OpenTube;
        p.tone = 0.5f; p.shape = 0.5f; p.pressure = 0.55f; p.noise = 0.25f; p.attack = 0.03f;
        p.damping = 0.4f; p.buzz = 0.4f; p.release = 0.15f;
        p.vibratoRate = 5.5f; p.vibratoDepth = 0.3f; p.voiceMode = M::Legato; p.glide = 0.03f;
        p.atToBreath = 0.35f; p.bodyMix = 0.0f; p.bite = 0.6f; p.velToBite = 0.65f;
        });

    // a modest amount of Drift on every realistic preset; Init stays perfectly steady
    for (auto& preset : list)
        if (std::string (preset.name) != "Init")
            preset.params.drift = 0.3f;

    // ------------------------------------------------------------------ Hybrid
    add ("Hybrid", "Bowed Cone", [] (Params& p) {
        p.exciter = E::Bow; p.resonator = R::ConicalTube;
        p.tone = 0.5f; p.pressure = 0.5f; p.noise = 0.2f; p.attack = 0.25f;
        p.damping = 0.4f; p.release = 0.6f; p.vibratoDepth = 0.25f; p.atToBreath = 0.5f;
        p.bodyMix = 0.3f; p.bodySize = 0.6f; });

    add ("Hybrid", "Reed Fiddle", [] (Params& p) {
        p.exciter = E::Reed; p.resonator = R::String;
        p.tone = 0.5f; p.shape = 0.45f; p.pressure = 0.55f; p.noise = 0.15f; p.attack = 0.06f;
        p.position = 0.4f; p.decay = 3.0f; p.damping = 0.55f; p.release = 0.3f;
        p.vibratoDepth = 0.3f; p.voiceMode = M::Legato; p.glide = 0.04f; p.atToBreath = 0.5f;
        p.bodyMix = 0.5f; p.bodySize = 0.45f; });

    add ("Hybrid", "Plucked Horn", [] (Params& p) {
        p.exciter = E::Pluck; p.resonator = R::Horn;
        p.tone = 0.6f; p.noise = 0.1f; p.position = 0.35f;
        p.decay = 4.0f; p.damping = 0.35f; p.stiffness = 0.15f; p.release = 0.8f;
        p.vibratoDepth = 0.0f; p.bodyMix = 0.3f; p.bodySize = 0.8f; });

    add ("Hybrid", "Brass Strings", [] (Params& p) {
        p.exciter = E::Lips; p.resonator = R::String;
        p.tone = 0.5f; p.shape = 0.5f; p.pressure = 0.5f; p.attack = 0.06f;
        p.decay = 3.0f; p.damping = 0.6f; p.release = 0.3f;
        p.vibratoDepth = 0.15f; p.voiceMode = M::Legato; p.glide = 0.04f; p.atToBreath = 0.6f;
        p.bodyMix = 0.45f; p.bodySize = 0.5f; });

    add ("Hybrid", "Air Clarinet", [] (Params& p) {
        p.exciter = E::Jet; p.resonator = R::CylindricalTube;
        p.tone = 0.5f; p.shape = 0.5f; p.pressure = 0.55f; p.noise = 0.35f; p.attack = 0.06f;
        p.damping = 0.5f; p.release = 0.2f; p.vibratoDepth = 0.25f;
        p.voiceMode = M::Legato; p.glide = 0.03f; p.atToBreath = 0.6f; p.bodyMix = 0.0f; });

    add ("Hybrid", "Kazoo Reed", [] (Params& p) {
        p.exciter = E::Reed; p.resonator = R::ConicalTube;
        p.tone = 0.55f; p.pressure = 0.6f; p.noise = 0.15f; p.attack = 0.02f;
        p.damping = 0.5f; p.buzz = 0.5f; p.release = 0.15f;
        p.vibratoDepth = 0.2f; p.voiceMode = M::Legato; p.glide = 0.04f; p.atToBreath = 0.35f;
        p.bodyMix = 0.05f; p.bite = 0.6f; p.velToBite = 0.65f;
        });

    // ------------------------------------------------------------------ Strange
    add ("Strange", "Bell Garden", [] (Params& p) {
        p.exciter = E::Pluck; p.resonator = R::String;
        p.tone = 0.8f; p.noise = 0.05f; p.position = 0.35f;
        p.decay = 8.0f; p.damping = 0.3f; p.stiffness = 0.3f; p.release = 2.5f;
        p.vibratoDepth = 0.0f; p.bodyMix = 0.2f; p.bodySize = 0.7f; p.strange = 0.5f; p.levelDb = -2.0f; p.polyVoices = 32;
        });

    add ("Strange", "Gong Bloom", [] (Params& p) {
        p.exciter = E::Pluck; p.resonator = R::Horn;
        p.tone = 0.55f; p.noise = 0.2f; p.position = 0.3f;
        p.decay = 12.0f; p.damping = 0.3f; p.stiffness = 0.4f; p.release = 2.5f;
        p.vibratoDepth = 0.0f; p.bodyMix = 0.4f; p.bodySize = 0.95f; p.strange = 0.6f; p.polyVoices = 32;
        });

    add ("Strange", "Underwater Plates", [] (Params& p) {
        p.exciter = E::Pluck; p.resonator = R::ConicalTube;
        p.tone = 0.65f; p.noise = 0.1f;
        p.decay = 10.0f; p.damping = 0.35f; p.release = 3.0f;
        p.vibratoRate = 0.8f; p.vibratoDepth = 0.2f; p.bodyMix = 0.3f; p.bodySize = 0.8f; p.strange = 0.65f; p.levelDb = -2.0f; });

    add ("Strange", "Glass Bow", [] (Params& p) {
        p.exciter = E::Bow; p.resonator = R::ConicalTube;
        p.tone = 0.45f; p.pressure = 0.45f; p.noise = 0.1f; p.attack = 0.35f;
        p.damping = 0.3f; p.release = 1.0f; p.vibratoDepth = 0.15f; p.atToBreath = 0.5f;
        p.bodyMix = 0.25f; p.bodySize = 0.3f; p.strange = 0.45f; });

    add ("Strange", "Bowed Metal", [] (Params& p) {
        p.exciter = E::Bow; p.resonator = R::String;
        p.tone = 0.6f; p.pressure = 0.6f; p.noise = 0.2f; p.attack = 0.2f;
        p.decay = 6.0f; p.damping = 0.4f; p.stiffness = 0.6f; p.release = 1.5f;
        p.vibratoDepth = 0.1f; p.atToBreath = 0.5f; p.atToStrange = 0.4f;
        p.bodyMix = 0.3f; p.bodySize = 0.9f; p.strange = 0.55f; });

    add ("Strange", "E-Bow Drone", [] (Params& p) {
        p.exciter = E::Pluck; p.resonator = R::String;
        p.tone = 0.5f; p.noise = 0.1f; p.position = 0.45f;
        p.decay = 8.0f; p.damping = 0.45f; p.stiffness = 0.1f; p.release = 1.5f;
        p.vibratoDepth = 0.1f; p.bodyMix = 0.4f; p.bodySize = 0.6f; p.strange = 0.82f; });

    add ("Strange", "Brass Scream", [] (Params& p) {
        p.exciter = E::Lips; p.resonator = R::Horn;
        p.tone = 0.55f; p.shape = 0.5f; p.pressure = 0.6f; p.noise = 0.12f; p.attack = 0.02f;
        p.damping = 0.4f; p.release = 0.15f;
        p.vibratoDepth = 0.15f; p.voiceMode = M::Legato; p.glide = 0.05f;
        p.atToBreath = 0.35f; p.atToStrange = 0.9f; p.exprCurve = -0.3f; p.growl = 0.15f; p.bodyMix = 0.1f; p.bite = 0.8f; p.velToBite = 0.65f;
        });

    add ("Strange", "Sax Growler", [] (Params& p) {
        p.exciter = E::Reed; p.resonator = R::ConicalTube;
        p.tone = 0.55f; p.shape = 0.45f; p.pressure = 0.6f; p.noise = 0.25f; p.attack = 0.02f;
        p.damping = 0.5f; p.release = 0.15f;
        p.vibratoDepth = 0.2f; p.voiceMode = M::Legato; p.glide = 0.04f;
        p.atToBreath = 0.35f; p.atToStrange = 0.6f; p.growl = 0.45f; p.strange = 0.15f; p.bodyMix = 0.05f; p.bite = 0.7f; p.velToBite = 0.65f;
        });

    add ("Strange", "Broken Bugle", [] (Params& p) {
        p.exciter = E::Lips; p.resonator = R::Horn;
        p.tone = 0.6f; p.pressure = 0.55f; p.attack = 0.05f; p.damping = 0.5f; p.release = 0.2f;
        p.vibratoDepth = 0.1f; p.voiceMode = M::Mono; p.atToBreath = 0.5f;
        p.bodyMix = 0.15f; p.strange = 0.9f; });

    add ("Strange", "Chaos Choir", [] (Params& p) {
        p.exciter = E::Jet; p.resonator = R::CylindricalTube;
        p.tone = 0.5f; p.shape = 0.5f; p.pressure = 0.6f; p.noise = 0.4f; p.attack = 0.3f;
        p.damping = 0.45f; p.release = 0.8f; p.vibratoRate = 4.0f; p.vibratoDepth = 0.45f;
        p.atToBreath = 0.4f; p.bodyMix = 0.3f; p.bodySize = 0.8f; p.strange = 0.7f; });

    add ("Strange", "Jawari Halo", [] (Params& p) {
        p.exciter = E::Pluck; p.resonator = R::String;
        p.tone = 0.6f; p.noise = 0.1f; p.position = 0.35f;
        p.decay = 10.0f; p.damping = 0.2f; p.stiffness = 0.2f; p.buzz = 1.0f; p.release = 1.5f;
        p.vibratoDepth = 0.0f; p.symMix = 0.8f; p.symTuning = 4; p.symDecay = 12.0f;
        p.bodyMix = 0.3f; p.bodySize = 0.8f; p.strange = 0.45f; p.polyVoices = 32;
        });

    add ("Strange", "Buzz Reed Drone", [] (Params& p) {
        p.exciter = E::Reed; p.resonator = R::CylindricalTube;
        p.tone = 0.6f; p.shape = 0.5f; p.pressure = 0.6f; p.noise = 0.15f; p.attack = 0.15f;
        p.damping = 0.4f; p.release = 0.6f; p.vibratoDepth = 0.05f;
        p.atToBreath = 0.4f; p.atToStrange = 0.3f; p.bodyMix = 0.2f; p.strange = 0.85f; });

    // ------------------------------------------------------------------ Sampled exciters
    // (added at the end so older presets keep their Program Change numbers)
    add ("Sampled", "Commuted Guitar", [] (Params& p) {
        p.exciter = E::Pluck; p.resonator = R::String;
        p.tone = 0.45f; p.noise = 0.1f; p.position = 0.55f;
        p.decay = 3.5f; p.damping = 0.55f; p.stiffness = 0.05f; p.release = 0.35f; p.vibratoDepth = 0.05f;
        p.exSample = 6; p.exSampleLevel = 1.0f;          // guitar body (the body is in the excitation)
        p.bodyMix = 0.15f; p.bodySize = 0.55f; });

    add ("Sampled", "Felt Piano", [] (Params& p) {
        p.exciter = E::Pluck; p.resonator = R::String;
        p.tone = 0.45f; p.noise = 0.0f; p.position = 0.12f;
        p.decay = 9.0f; p.damping = 0.4f; p.stiffness = 0.3f; p.release = 0.35f; p.vibratoDepth = 0.0f;
        p.exSample = 8; p.exSampleLevel = 1.0f;          // hammer through the soundboard
        p.symMix = 0.25f; p.symTuning = 0; p.symDecay = 5.0f;
        p.bodyMix = 0.1f; p.bodySize = 0.8f; p.polyVoices = 32; });

    add ("Sampled", "Rosin Violin", [] (Params& p) {
        p.exciter = E::Bow; p.resonator = R::String;
        p.tone = 0.55f; p.shape = 0.5f; p.pressure = 0.7f; p.noise = 0.12f; p.attack = 0.03f;
        p.position = 0.45f; p.decay = 4.0f; p.damping = 0.5f; p.stiffness = 0.08f; p.release = 0.4f;
        p.vibratoRate = 5.6f; p.vibratoDepth = 0.35f; p.atToBreath = 0.35f;
        p.exSample = 10; p.exSampleLevel = 0.8f;         // the bow's grainy catch
        p.bodyMix = 0.55f; p.bodySize = 0.45f; p.bite = 0.7f; p.velToBite = 0.5f; });

    add ("Sampled", "Slap Sax", [] (Params& p) {
        p.exciter = E::Reed; p.resonator = R::ConicalTube;
        p.tone = 0.55f; p.shape = 0.45f; p.pressure = 0.6f; p.noise = 0.2f; p.attack = 0.02f;
        p.damping = 0.5f; p.release = 0.15f;
        p.vibratoRate = 5.0f; p.vibratoDepth = 0.25f; p.voiceMode = M::Legato; p.glide = 0.04f;
        p.atToBreath = 0.35f; p.growl = 0.08f; p.bite = 0.6f; p.velToBite = 0.65f;
        p.exSample = 11; p.exSampleLevel = 1.0f;         // slap tongue
        p.bodyMix = 0.05f; });

    add ("Sampled", "Chiff Flute", [] (Params& p) {
        p.exciter = E::Jet; p.resonator = R::OpenTube;
        p.tone = 0.5f; p.shape = 0.5f; p.pressure = 0.55f; p.noise = 0.25f; p.attack = 0.04f;
        p.damping = 0.5f; p.release = 0.15f;
        p.vibratoRate = 5.0f; p.vibratoDepth = 0.35f; p.voiceMode = M::Legato; p.glide = 0.03f;
        p.atToBreath = 0.35f; p.bite = 0.5f; p.velToBite = 0.65f;
        p.exSample = 9; p.exSampleLevel = 0.9f;          // breath chiff
        p.bodyMix = 0.0f; });

    add ("Sampled", "Mallet Pipes", [] (Params& p) {
        p.exciter = E::Pluck; p.resonator = R::OpenTube;
        p.tone = 0.6f; p.noise = 0.0f; p.position = 0.5f;
        p.decay = 1.6f; p.damping = 0.45f; p.release = 0.6f; p.vibratoDepth = 0.0f;
        p.exSample = 4; p.exSampleLevel = 1.0f;          // wooden mallet
        p.bodyMix = 0.3f; p.bodySize = 0.4f; p.levelDb = 2.0f; });

    add ("Sampled", "Tin Harp", [] (Params& p) {
        p.exciter = E::Pluck; p.resonator = R::String;
        p.tone = 0.7f; p.noise = 0.0f; p.position = 0.25f;
        p.decay = 6.0f; p.damping = 0.3f; p.stiffness = 0.15f; p.release = 1.0f; p.vibratoDepth = 0.0f;
        p.exSample = 5; p.exSampleLevel = 0.8f;          // metal tap
        p.strange = 0.2f; p.symMix = 0.4f; p.symTuning = 2; p.symDecay = 8.0f;
        p.bodyMix = 0.25f; p.bodySize = 0.6f; });

    // ------------------------------------------------------------------ Living
    // Realistic presets with Drift: layer two or more copies for a natural ensemble.
    auto living = [&list] (const char* base, const char* name, float drift, float rate)
    {
        for (size_t i = 0; i < list.size(); ++i)
            if (std::string (list[i].name) == base)
            {
                Params p = list[i].params;
                p.drift = drift; p.driftRate = rate;
                list.push_back ({ "Living", name, p });
                return;
            }
    };
    living ("Commuted Guitar", "Living Guitar", 0.55f, 0.45f);
    living ("Violin",          "Living Violin", 0.6f,  0.55f);
    living ("Cello",           "Living Cello",  0.6f,  0.5f);
    living ("Flute",           "Living Flute",  0.6f,  0.55f);
    living ("Alto Sax",        "Living Sax",    0.55f, 0.5f);
    living ("French Horn",     "Living Horn",   0.5f,  0.4f);

    // ------------------------------------------------------------------ Percussion
    // Drum, Bell and Gong. They ring on after the key is released, like the real thing.
    add ("Percussion", "Concert Tom", [] (Params& p) {
        p.exciter = E::Pluck; p.resonator = R::Drum;
        p.tone = 0.5f; p.noise = 0.15f; p.position = 0.45f; p.decay = 0.9f; p.release = 0.9f; p.damping = 0.5f; p.stiffness = 0.1f;
        p.vibratoDepth = 0.0f; p.bodyMix = 0.3f; p.bodySize = 0.75f; p.levelDb = -3.0f; p.velocitySens = 0.85f; p.drift = 0.3f; });

    add ("Percussion", "Snare Drum", [] (Params& p) {
        p.exciter = E::Pluck; p.resonator = R::Drum;
        p.tone = 0.8f; p.noise = 0.3f; p.position = 0.55f; p.decay = 0.35f; p.release = 0.35f; p.damping = 0.5f; p.stiffness = 0.3f;
        p.buzz = 0.75f; p.vibratoDepth = 0.0f; p.bodyMix = 0.2f; p.bodySize = 0.4f; p.levelDb = 0.0f; p.velocitySens = 0.85f; p.drift = 0.3f; });

    add ("Percussion", "Deep Drum", [] (Params& p) {
        p.exciter = E::Pluck; p.resonator = R::Drum;
        p.tone = 0.25f; p.noise = 0.1f; p.position = 0.75f; p.decay = 1.8f; p.release = 1.8f; p.damping = 0.62f; p.stiffness = 0.05f;
        p.vibratoDepth = 0.0f; p.bodyMix = 0.45f; p.bodySize = 1.0f; p.levelDb = -7.0f; p.velocitySens = 0.8f; p.drift = 0.3f; });

    add ("Percussion", "Hand Drum", [] (Params& p) {
        p.exciter = E::Pluck; p.resonator = R::Drum;
        p.exSample = (int) ExSample::Finger; p.exSampleLevel = 0.6f;
        p.tone = 0.6f; p.noise = 0.25f; p.position = 0.2f; p.decay = 0.6f; p.release = 0.6f; p.damping = 0.35f; p.stiffness = 0.2f;
        p.vibratoDepth = 0.0f; p.bodyMix = 0.35f; p.bodySize = 0.5f; p.levelDb = 3.0f; p.velocitySens = 0.85f; p.bendRange = 7.0f; p.drift = 0.35f; });

    add ("Percussion", "Church Bell", [] (Params& p) {
        p.exciter = E::Pluck; p.resonator = R::Bell;
        p.tone = 0.75f; p.noise = 0.05f; p.position = 0.1f; p.decay = 12.0f; p.release = 5.0f; p.damping = 0.45f; p.stiffness = 0.0f;
        p.vibratoDepth = 0.0f; p.bodyMix = 0.1f; p.levelDb = -4.0f; p.polyVoices = 32; p.drift = 0.15f; });

    add ("Percussion", "Hand Bells", [] (Params& p) {
        p.exciter = E::Pluck; p.resonator = R::Bell;
        p.tone = 0.55f; p.noise = 0.03f; p.position = 0.5f; p.decay = 5.0f; p.release = 0.6f; p.damping = 0.7f; p.stiffness = 0.0f;
        p.vibratoDepth = 0.0f; p.bodyMix = 0.1f; p.levelDb = -2.0f; p.polyVoices = 32; p.drift = 0.2f; });

    add ("Percussion", "Singing Bowl", [] (Params& p) {
        p.exciter = E::Bow; p.resonator = R::Bell;
        p.tone = 0.5f; p.shape = 0.5f; p.pressure = 0.6f; p.noise = 0.1f; p.attack = 0.4f; p.bite = 0.3f;
        p.position = 0.3f; p.decay = 9.0f; p.release = 5.0f; p.damping = 0.5f; p.stiffness = 0.0f;
        p.vibratoRate = 3.0f; p.vibratoDepth = 0.05f; p.atToBreath = 0.35f; p.bodyMix = 0.1f; p.levelDb = -4.0f; p.drift = 0.4f; });

    add ("Percussion", "Temple Gong", [] (Params& p) {
        p.exciter = E::Pluck; p.resonator = R::Gong;
        p.tone = 0.3f; p.noise = 0.1f; p.position = 0.8f; p.decay = 9.0f; p.release = 5.0f; p.damping = 0.6f; p.stiffness = 0.15f;
        p.vibratoDepth = 0.0f; p.bodyMix = 0.2f; p.bodySize = 0.9f; p.levelDb = -12.0f; p.polyVoices = 32; p.drift = 0.25f; });

    add ("Percussion", "Crash Gong", [] (Params& p) {
        p.exciter = E::Pluck; p.resonator = R::Gong;
        p.tone = 0.45f; p.noise = 0.2f; p.position = 0.35f; p.decay = 7.0f; p.release = 5.0f; p.damping = 0.25f; p.stiffness = 0.9f;
        p.vibratoDepth = 0.0f; p.bodyMix = 0.1f; p.bodySize = 0.8f; p.levelDb = -7.0f; p.velocitySens = 0.9f; p.polyVoices = 32; p.drift = 0.25f; });

    add ("Percussion", "Bowed Gong", [] (Params& p) {
        p.exciter = E::Bow; p.resonator = R::Gong;
        p.tone = 0.55f; p.pressure = 0.6f; p.noise = 0.25f; p.attack = 0.5f; p.bite = 0.4f;
        p.position = 0.4f; p.decay = 6.0f; p.release = 4.0f; p.damping = 0.4f; p.stiffness = 0.6f;
        p.vibratoDepth = 0.05f; p.atToBreath = 0.4f; p.atToStrange = 0.35f; p.bodyMix = 0.2f; p.bodySize = 0.8f; p.levelDb = -3.0f; p.drift = 0.45f; });

    add ("Percussion", "Drum Horn", [] (Params& p) {
        p.exciter = E::Lips; p.resonator = R::Drum;
        p.tone = 0.5f; p.pressure = 0.55f; p.noise = 0.2f; p.attack = 0.05f; p.bite = 0.6f;
        p.position = 0.5f; p.decay = 0.8f; p.release = 0.3f; p.damping = 0.4f; p.growl = 0.15f;
        p.vibratoDepth = 0.1f; p.atToBreath = 0.4f; p.voiceMode = M::Legato; p.glide = 0.06f; p.bodyMix = 0.4f; p.bodySize = 0.8f; p.levelDb = -3.0f; p.drift = 0.35f; });

    add ("Percussion", "Shattered Bell", [] (Params& p) {
        p.exciter = E::Pluck; p.resonator = R::Bell;
        p.tone = 0.7f; p.noise = 0.1f; p.position = 0.2f; p.decay = 6.0f; p.release = 5.0f; p.damping = 0.4f; p.stiffness = 0.2f; p.strange = 0.65f;
        p.atToStrange = 0.35f; p.vibratoDepth = 0.0f; p.bodyMix = 0.2f; p.levelDb = -6.0f; p.polyVoices = 32; p.drift = 0.3f; });

    // ------------------------------------------------------------------ Live Input
    // Another track is the exciter (silent until one is connected to the side-chain).
    auto live = [&add] (const char* name, R resonator, auto&& edit)
    {
        add ("Live Input", name, [&] (Params& p) {
            p.exciter = E::Pluck; p.resonator = resonator;
            p.exSample = (int) ExSample::Live; p.exSampleLevel = 1.0f;
            p.vibratoDepth = 0.0f; p.velocitySens = 0.4f; p.drift = 0.25f; p.levelDb = -9.0f;
            edit (p); });
    };
    live ("Live String", R::String, [] (Params& p) {
        p.position = 0.3f; p.decay = 3.0f; p.damping = 0.35f; p.release = 0.6f; p.bodyMix = 0.35f; p.bodySize = 0.55f; });
    live ("Live Horn", R::Horn, [] (Params& p) {
        p.position = 0.3f; p.decay = 1.2f; p.damping = 0.3f; p.release = 0.25f; p.bodyMix = 0.15f; p.levelDb = -2.0f; });
    live ("Live Bell", R::Bell, [] (Params& p) {
        p.position = 0.35f; p.decay = 7.0f; p.damping = 0.4f; p.stiffness = 0.0f; p.release = 3.0f; p.bodyMix = 0.1f; });
    live ("Live Gong", R::Gong, [] (Params& p) {
        p.position = 0.4f; p.decay = 6.0f; p.damping = 0.3f; p.stiffness = 0.45f; p.release = 3.0f; p.bodyMix = 0.15f; p.bodySize = 0.8f; });
    live ("Live Drone", R::String, [] (Params& p) {   // stays open: play a chord once, then only the other track
        p.liveAlways = true;
        p.position = 0.22f; p.decay = 9.0f; p.damping = 0.25f; p.stiffness = 0.15f; p.release = 2.0f; p.strange = 0.12f;
        p.symMix = 0.35f; p.symDecay = 8.0f; p.symTuning = 1; p.bodyMix = 0.25f; p.bodySize = 0.7f; p.levelDb = -10.0f; });

    return list;
}

} // namespace filament
