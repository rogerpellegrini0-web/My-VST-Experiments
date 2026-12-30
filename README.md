# Filament: waveguide physical modeling synth

Filament is a polyphonic VST3 instrument that builds its sounds from digital waveguides.
These are small simulations of vibrating strings and air columns, not samples or
oscillators. It's built with [JUCE](https://juce.com) and tested with Cubase on Windows in mind.

## How it works: exciter + resonator

Every sound is an **exciter** (what sets things vibrating) driving a **resonator**
(what vibrates and sets the pitch). The two are joined at a scattering junction,
the way the driver/pipe split works in 1990s "virtual acoustic" synthesizers.
Any exciter can drive any resonator, which gives 40 combinations.

| Exciter | How it works | Main controls |
|---|---|---|
| **Pluck** | Shaped pick/mallet burst (smooth pulse + noise, hardness lowpass) | Hardness, Pick Noise |
| **Bow** | Stick-slip friction junction | Bow Speed, Rosin, Bow Force, Attack, Bite |
| **Reed** | Pressure-controlled reed valve (reflection table) | Aperture, Reed Stiffness, Breath, Tongue |
| **Lips** | Outward-striking lip valve: a damped mass-spring pushed open by mouth pressure, with the flow solved exactly every sample | Lip Tension, Lip Opening, Breath, Tongue |
| **Air Jet** | Jet delay with a cubic edge nonlinearity | Jet Reflect, Jet Length, Breath, Chiff |

**Bite / Tongue / Chiff** shapes how notes start. It adds a short burst of extra breath or
bow force and a small pulse that kicks the tube or string straight into its mode, as a
player's tongue or a firm bow stroke does. On bowed strings the extra force produces the
scratchy multiple-slip "bite" of a strong stroke, with a prominent 3rd harmonic (an octave
and a fifth up). On brass it gives the characteristic attack blip.

The **Horn** gets brighter the harder it is blown, like real brass: mellow at low breath
pressure, brassy and blazing at high pressure (velocity, aftertouch and bite all count).

| Resonator | How it works |
|---|---|
| **String** | Two waveguide segments either side of the excitation point; loss filter + stiffness (dispersion) allpasses |
| **Cylindrical Tube** | Closed at the driver, open at the far end: odd harmonics (clarinet-like) |
| **Conical Tube** | Driven near the narrow end: all harmonics (sax/oboe-like) |
| **Open Tube** | Open at both ends: all harmonics (flute-like) |
| **Horn** | Flared bore. With Lips it is two periods long, so its modes sit at every half-harmonic and lip tension chooses between them, bugle-style |
| **Drum** | Round membrane. A hard hit starts sharp and falls in pitch, like a tom. *Buzz* becomes *Snares* |
| **Bell** | Church bell: hum, prime, tierce, quint, nominal and up, each a pair that beats slowly |
| **Gong** | Round plate. *Stiffness* becomes *Bloom*: the big modes break up into a crash that swells after the hit, more than in proportion to how hard you play |

Drum, Bell and Gong vibrate in two dimensions, so they are modelled as banks of 48 modes
instead of delay lines. All the exciters work on them. Position is where you strike: the rim
at 0 %, the centre (or the crown of the bell) at 100 %.

Classic pairings: Pluck/Bow + String, Reed + Cylindrical or Conical Tube, Lips + Horn,
Air Jet + Open Tube. The other pairings are there for experimenting (bowed cone,
plucked horn, reed-driven string...).

All pairings share these stages:
- an instrument body resonator: a bank of body modes, slightly detuned between left and right for stereo width
- vibrato with a delayed onset
- velocity response
- a soft-clipping output stage

## Presets

The preset menu at the top of the window (with ◀ ▶ to step through) has 67 factory sounds.
A `*` after the name means you've changed something since loading it. Your own
sounds are saved with the Cubase project, and you can store them with Cubase's own preset
save (the disk icon in the plugin window), which writes a `.vstpreset` file.

| Category | Presets |
|---|---|
| **Realistic** | Init, Nylon Guitar, Steel Guitar, Concert Harp, Hammered Dulcimer, Cello, Violin, Clarinet, Alto Sax, Oboe, Trumpet, French Horn, Flute, Pan Pipe, Sitar, Tanpura, Sarangi, Santoor, Dizi |
| **Hybrid** | Bowed Cone, Reed Fiddle, Plucked Horn, Brass Strings, Air Clarinet, Kazoo Reed |
| **Strange** | Bell Garden, Gong Bloom, Underwater Plates, Glass Bow, Bowed Metal, E-Bow Drone, Brass Scream, Sax Growler, Broken Bugle, Chaos Choir, Jawari Halo, Buzz Reed Drone |
| **Sampled** | Commuted Guitar, Felt Piano, Rosin Violin, Slap Sax, Chiff Flute, Mallet Pipes, Tin Harp (see *Sampled exciters* below) |
| **Living** | Living Guitar, Living Violin, Living Cello, Living Flute, Living Sax, Living Horn (see *Drift* below) |
| **Percussion** | Concert Tom, Snare Drum, Deep Drum, Hand Drum, Church Bell, Hand Bells, Singing Bowl, Temple Gong, Crash Gong, Bowed Gong, Drum Horn, Shattered Bell |
| **Live Input** | Live String, Live Horn, Live Bell, Live Gong, Live Drone (silent until another track is connected: see *Live Input* below) |

The Sitar, Sarangi and Santoor use sympathetic strings tuned to C. Set *Key* to the key
of your music. The Sitar plays in Legato mode, so overlapping notes slide (meend).

The wind, brass and bowed presets are set up for a keyboard with aftertouch: they sound
full without pressing, and key pressure swells them further (*AT → Breath* about 30–35 %). Wind and brass
presets use Legato mode, so overlapping notes slur. *Brass Scream* and *Sax Growler* also
push into the Strange knob as you press harder.

Every preset is checked by the test suite: stable, releases cleanly, sensible level with
and without aftertouch, and the realistic and hybrid ones in tune.

### Selecting presets with MIDI Program Change

The presets are also published as programs, so a Program Change from your keyboard (or a
program-change event in a Cubase part) selects them. Program 1 is Init, 2 is Nylon Guitar,
and so on. This uses the 1–128 numbering most keyboards display. If yours counts from 0,
subtract one. Program numbers beyond the list are ignored. In Cubase the presets also
appear in the instrument track's *Programs* field in the Inspector.

Re-sending the program that's already loaded does nothing, so Cubase re-sending the saved
program when a project opens never wipes your edits.

*Technical note:* JUCE 8.0.10 answers the VST3 host's MIDI-mapping question for Program
Change incorrectly (it reads past the end of its controller table), so Cubase sent Program
Change to the wrong parameter. `patches/juce-vst3-program-change.patch` fixes this, and the
build applies it automatically.

| # | Preset | # | Preset | # | Preset |
|---|---|---|---|---|---|
| 1 | Init | 24 | Air Clarinet | 47 | Living Cello |
| 2 | Nylon Guitar | 25 | Kazoo Reed | 48 | Living Flute |
| 3 | Steel Guitar | 26 | Bell Garden | 49 | Living Sax |
| 4 | Concert Harp | 27 | Gong Bloom | 50 | Living Horn |
| 5 | Hammered Dulcimer | 28 | Underwater Plates | 51 | Concert Tom |
| 6 | Cello | 29 | Glass Bow | 52 | Snare Drum |
| 7 | Violin | 30 | Bowed Metal | 53 | Deep Drum |
| 8 | Clarinet | 31 | E-Bow Drone | 54 | Hand Drum |
| 9 | Alto Sax | 32 | Brass Scream | 55 | Church Bell |
| 10 | Oboe | 33 | Sax Growler | 56 | Hand Bells |
| 11 | Trumpet | 34 | Broken Bugle | 57 | Singing Bowl |
| 12 | French Horn | 35 | Chaos Choir | 58 | Temple Gong |
| 13 | Flute | 36 | Jawari Halo | 59 | Crash Gong |
| 14 | Pan Pipe | 37 | Buzz Reed Drone | 60 | Bowed Gong |
| 15 | Sitar | 38 | Commuted Guitar | 61 | Drum Horn |
| 16 | Tanpura | 39 | Felt Piano | 62 | Shattered Bell |
| 17 | Sarangi | 40 | Rosin Violin | 63 | Live String |
| 18 | Santoor | 41 | Slap Sax | 64 | Live Horn |
| 19 | Dizi | 42 | Chiff Flute | 65 | Live Bell |
| 20 | Bowed Cone | 43 | Mallet Pipes | 66 | Live Gong |
| 21 | Reed Fiddle | 44 | Tin Harp | 67 | Live Drone |
| 22 | Plucked Horn | 45 | Living Guitar |  |  |
| 23 | Brass Strings | 46 | Living Violin |  |  |

## Playing it from a keyboard

- **Mode:** *Poly 16 / Poly 32 / Poly 64* (that many voices), *Mono* (one voice, every note re-articulates) or
  *Legato* (one voice; overlapping notes slur without a new attack, so the string
  or air column keeps vibrating and only its length changes). In Mono and Legato the
  last note pressed sounds, and releasing it falls back to a key still held.
  A legato *pluck* is a hammer-on / pull-off.
- **Glide:** portamento time in Mono and Legato.
- **Vel → Bite:** how much velocity controls Bite and the attack time. At 0 % Bite is
  the same for every note. At 100 % the Bite knob is the maximum, reached at full velocity:
  soft notes are breathed or bowed in gently, hard notes are tongued or bitten and start
  faster (the attack time shortens by up to half). Re-articulated notes in Mono mode get a
  fresh bite. Legato slurs get none, as on the real instrument.
- **AT → Breath:** how much aftertouch (channel or polyphonic) controls the drive of
  the sustained exciters: breath for reed, lips and jet, bow speed for the bow.
  At 0 % the drive is fixed. At 100 % you play the dynamics entirely with key
  pressure, starting from silence, as with a wind controller. Values in between
  let velocity start the note and pressure swell it. A breath controller (CC2)
  works the same way.
- **Wheel → Breath / Wheel → Vib:** the same for the mod wheel, plus how much the
  wheel adds vibrato.
- **Curve:** response of those controllers, from *Firm* (needs more pressure) to
  *Light* (responds to a light touch).
- **Growl:** an irregular 25–40 Hz throat flutter on the breath or bow, from a subtle
  edge to a full growl.

- **AT → Strange:** how far key pressure pushes the Strange amount (see below), so
  digging into a note can make it break up or scream.

Driving a model harder doesn't just make it louder. It changes the physics: brass
gets brassier, reeds buzz, the bow digs in, and past a point reeds choke and
flutes overblow, as the real instruments do.

Other MIDI: pitch bend (range adjustable) and the sustain pedal.

## Buzz and sympathetic strings

**Buzz** (Resonator section) adds a buzzing bridge or membrane:

- On **plucked and bowed** sounds it models a sitar's *jawari* bridge. The string wraps
  onto a wide, curved bridge whenever it swings past it, which momentarily shortens it.
  That lossless length modulation keeps pumping energy into high partials, so the
  note blooms with buzz as it rings. The bridge sits at a fixed height, so loud notes
  buzz more than soft ones. The pitch is compensated and stays in tune.
- On **blown** sounds (reed, lips, air jet) it is a buzzing membrane that slaps against
  the air column, as on a Chinese dizi flute or a kazoo. It adds the rattle without
  disturbing the oscillation or the pitch.

**Sympathetic** strings are 12 undriven strings shared by all voices, like a sitar's taraf
strings or the open strings of a harp or a pedalled piano. Everything you play excites them,
and they ring on wherever their tuning matches the music, leaving a shimmering halo, laid
out low strings left to high strings right.

- **Key** and **Tuning** (chromatic, drone on tonic and fifth, major, minor, pentatonic)
  set what they're tuned to. Set the key to the key of the music.
- **Mix** sets how loud the halo is (0 % = off), and **Decay** how long it rings.

## Displays

The displays at the top show what the model is really doing, not an illustration. The first
two follow the controls, the last note you played and how hard you played it.

- **Into the resonator** is the signal the exciter feeds into the string or tube.
  - For plucks and sampled exciters it is the whole burst. Hardness, Pick Noise and the
    sample's Level, Pitch and Length all change it. The time scale is at the bottom right.
  - For bow, reed, lips and air jet it is the attack (with Bite), then four cycles of the held
    note, enlarged.
- **Partials** has one bar for each frequency at which the resonator rings.
  - **Height** is how strongly it resonates, and **brightness** is how long it rings.
  - The vertical lines are the exact harmonics. Stiffness and Strange push the bars off them,
    Position removes some of them, and Damping shortens and dims the high ones.
  - The **thin outline** is the spectrum of the note itself, so it also shows Buzz, breath
    noise and the exciter's brightness.
  - Point at a bar to see its frequency, its distance from the nearest harmonic, and how long
    it rings.

The first two leave out Drift, vibrato, aftertouch, the mod wheel, sympathetic strings and
body, so the picture stays still.

- **Output** is live: the finished sound, with everything included.
  - Above is the waveform, four cycles of the last note played. It is held in place, so you can
    watch it change shape. Quiet notes are enlarged. Chords move, because their notes have
    different cycle lengths.
  - Below is the spectrum, from 30 Hz to 18 kHz.
  - The number is the peak level. **MAX** means the output has reached full scale: turn Level down.

## Drift

A real player and a real instrument are never perfectly steady. The **DRIFT** panel adds
small, smooth random movement: a slow wander, a medium wobble and a tiny fast flutter. The
timing is irregular, so it never repeats the way an LFO does.

| Control | What it does |
|---|---|
| **Drift** | The amount. Around 30 % is subtle, 50–60 % is lively, 100 % is loose and wayward. At 0 Filament is perfectly steady |
| **Rate** | From four times slower (sleepy) to four times faster (nervous) |

- **Within a note**, the pitch wanders by a few cents, along with brightness, bow or breath
  pressure, bow position, level, and the speed and depth of the vibrato. The body
  resonances move separately on the left and right.
- **From note to note**, tuning, brightness, playing position and strength vary slightly, so
  repeated notes are never identical.
- The **Realistic** presets use a modest 30 % (except Init, which is perfectly steady); the
  **Living** presets use 50–60 %. **Percussion** has 15–45 %, **Live Input** 25 %. The other categories have Drift at 0.
- **Every copy of Filament moves differently.** Give two or more tracks the same part and
  they beat and chorus like separate players. Pan them apart for a wide ensemble.

With Drift above 0, every playback and every export is slightly different, like another take.
Freeze or bounce the track to keep one. The random movement isn't saved with the project.

The air jet on a string or conical tube sits between several overtones, and Drift can tip a
long note from one to another.

## Sampled exciters

The **SAMPLED EXCITER** panel feeds a short sampled sound into the resonator at the start
of each note. That sound can be a pick scrape, a felt hammer, the knock of an instrument
body or a breath chiff. The waveguide then carries the note, so it stays in tune, follows
pitch bend and responds to every other control. This technique is known as *commuted
synthesis*. Its trick is to put an instrument body's impulse response into the excitation,
so the whole body is heard at the start of each note. It's one of the most effective ways
to make a plucked or struck model sound real.

| Sample | Character |
|---|---|
| **Pick, Finger** | Plectrum click and string scrape; a soft fleshy pluck |
| **Felt Hammer, Wood Mallet, Metal Tap** | Piano-hammer thump; marimba-like knock; inharmonic metal ring |
| **Guitar Body, Violin Body, Soundboard** | Commuted bodies: a strike through the body modes of an acoustic guitar, a violin, and a piano soundboard |
| **Breath Chiff, Bow Scrape, Tongue Slap** | Onsets for the sustained exciters: a flute's chiff, a bow's grainy catch, a sax slap-tongue pop |
| **User Sample** | Your own sound: click **Load...** and pick a WAV, AIFF or FLAC file |

| Control | What it does |
|---|---|
| **Level** | How hard the sample drives the resonator. With the *Pluck* exciter it crossfades: at 100 % the sample replaces the pick burst completely (pure commuted synthesis) |
| **Pitch** | Playback speed of the sample, ±24 semitones: lower is darker and longer, higher is brighter and shorter |
| **Length** | Fades the sample out after this time, to use only its start |

- **Velocity** also makes the sample brighter for harder notes (scaled by *Vel Sens*).
- On the bowed and blown exciters the sample adds to the attack; the sustained tone is unchanged.
- The built-in samples are synthesised by Filament itself, so the plugin ships no audio files.

Your loaded sample is **saved inside the Cubase project** (up to 4 seconds, mono), so the
project still works if the original file moves. Leading silence is trimmed and the level
is normalised. When you use a body sample, turn **Body Mix** down: the body is already in
the excitation.

## Live Input: another track as the exciter

Choose **Live Input** (the last entry of the *Sample* menu) and another Cubase track drives
the string, tube, bell or gong while you play: a modular synth, a drum loop, a guitar, a voice.
It doesn't pass through a filter; it makes the resonator vibrate, as a bow or a breath does.

**In Cubase** (9 or later, VST3 only):

1. Load Filament and choose one of the **Live Input** presets, or set *Sample* to *Live Input*.
2. Turn on **Side-Chain** in the frame at the top of Filament's window, and choose the other
   track as its source. You can also open that track's *Sends* and pick Filament's side-chain
   as the destination. If you want to hear only the hybrid, route the track's *output* there.
3. Play Filament. To play both tracks from one keyboard, record-enable or monitor both, or copy
   the MIDI part. The **LIVE INPUT** display shows the signal arriving.

| Control | What it does |
|---|---|
| **Level** | How hard the track drives the resonator. With *Pluck* it crossfades: at 100 % only the other track is heard. With the other exciters it is added to the bow or breath |
| **Input** | Trim, ±24 dB. The input is levelled automatically, so the track's fader hardly matters; its accents, envelopes and filter sweeps come through |
| **Opens** | *With Keys*: a key lets the track into its note. *Always*: the last notes or chord stay open after you let go, until you play again |

- **The same notes** on both tracks ring strongest. **Different notes** leave only the partials the
  two have in common. Bell, Gong and Strange make the most of that.
- The side-chain is one mixed signal: in a chord every Filament note hears all of it.
- The standalone version has no Live Input.

## The Strange knob

One knob that takes any model from realistic to inharmonic and chaotic. It does this
by bending the physics, not by adding an effect afterwards, so a strange sound still
responds to velocity, pressure, legato and pitch bend.

| Strange | What changes in the model | What you hear |
|---|---|---|
| 0 % | nothing | the realistic instrument |
| ~5–45 % | extra stiffness: the loop's dispersion pulls the partials apart | piano-like stretch, then bell / gong partials |
| ~30–75 % | lossless "partial scrambler": resonant allpasses tuned to bell/plate mode ratios (2.76, 5.40, 8.93 x the note), slowly wobbling | clangy, metallic, shimmering inharmonic tones |
| ~65–100 % | strings and reeds: saturation and extra gain in the loop (self-sustaining while held). Lips: over-blow up the horn's modes. All: pitch that rises with loudness (tension modulation) and an over-driven exciter | drones, buzz, growls, multiphonics, screams |

The fundamental stays in tune through the first stages, a level guard keeps the
loudness roughly steady as the knob moves, and every exciter/resonator pairing has
been tested at every 10 % step for stability.

The **Stiffness** knob uses the same dispersion: 0–10 % is clean, 30–50 % is
piano-like, and towards 100 % it becomes bell-like.

Tuning is computed rather than approximated. Each loop's length is the note's period minus
the phase delay of every filter inside the loop. Where a nonlinear exciter pulls the pitch
(lips, air jet, bow), measured corrections are applied. The test suite checks that the
classic pairings stay within a few cents across the keyboard at 44.1, 48 and 96 kHz,
that all 25 pairings are stable, level-matched and release cleanly, and it renders demo WAVs.

Projects saved with version 0.1 (single "Model" menu) load with the matching exciter and resonator.

## Filament Sympathetic (effect)

A second plugin, **Filament Sympathetic**, puts the sympathetic strings on any audio track
as an insert or send effect. Whatever you feed it excites a bank of undriven strings, and
the ones tuned to the music ring on as a shimmering halo.

| Control | What it does |
|---|---|
| **Source** | *Key / Scale*: the strings are tuned to a key and scale (below). *MIDI Notes*: the notes you play tune the strings (see the next section) |
| **Key / Tuning** | What the strings are tuned to: Chromatic, Drone (tonic and fifth), Major, Minor, Pentatonic, or Harmonic Series (the overtones of the key note, good for drones) |
| **Low Octave / Range** | Where the bank starts (C1–C5) and how many octaves it spans (1–4, up to 48 strings) |
| **Decay / Damping** | How long the strings ring and how quickly their brightness fades |
| **Clang** | Inharmonicity, like Filament's Strange knob: stretched partials, then bell, gong and metal clang |
| **Shimmer** | A small fixed detune spread between strings, for a chorused, beating halo |
| **Excite** | How hard the input drives the strings |
| **Body Mix / Size** | The same instrument-body resonance as in Filament |
| **Layout / Width** | *Lo → Hi*: low strings on the left, high strings on the right (like facing a harp); *Alternate*: zig-zag across the stereo field. Width sets the spread |
| **Mix / Output** | Dry/wet balance (use 100 % on a send) and output level |

At Mix 0 the input passes through untouched.

### Playing it from a keyboard (MIDI Notes)

Set **Source** to *MIDI Notes* and the strings follow your keyboard instead of a fixed
scale. This is a keyboard-played resonator, the idea behind Yamaha's FDSP. Every note you hold
tunes a string, and the audio on the track excites those strings. A drum loop, a voice, a pad
or a noisy field recording then rings with the chords you play.

| Control | What it does |
|---|---|
| **Per Note** | Strings for each held note: *Unison* (just the note), *+ Octave*, *+ Oct + 5th* (the octave and the twelfth above), or *± Octave* (an octave below and above) |
| **Release** | How quickly the strings are damped after you let go of a key |
| **Decay / Damping, Clang, Shimmer, Body, Layout** | Work as in the Key / Scale mode |

- **Velocity** sets how strongly each note's strings pick up the input.
- The **sustain pedal** (CC64) keeps the strings ringing.
- **Pitch bend** (±2 semitones) bends them.
- Released strings stop picking up the input and fade out over the Release time.
- With no keys held, only the dry signal comes through.

To play it in **Cubase**, insert Filament Sympathetic on the audio track, then create a MIDI
track and set its **output** to *Filament Sympathetic*. Record-enable or monitor the MIDI
track and play.

## Installing on Windows (Cubase)

1. Open this repository on GitHub and go to **Actions → Build**. Pick the latest
   successful run and download the **Filament-Windows-x64** artifact (a zip).
2. Unzip it. Copy the whole **`Filament.vst3`** folder (and **`Filament Sympathetic.vst3`**
   for the effect) to `C:\Program Files\Common Files\VST3\`
3. In Cubase, open **Studio → VST Plug-in Manager** and click *Rescan*, or just restart Cubase.
4. Add an instrument track and choose **Filament** (it's listed under *My VST Experiments*).

The zip also includes `Filament.exe`, a standalone version you can play without a DAW.
The **Filament-demo-audio** artifact contains short WAV demos of each model, rendered by the test suite.

## Building it yourself

You need CMake (3.22 or newer) and a C++17 compiler. On Windows, that means Visual Studio 2022 with the
"Desktop development with C++" workload. JUCE is downloaded automatically.

```bash
cmake -B build
cmake --build build --config Release --target Filament_VST3
```

To work on the DSP alone (fast, no JUCE):

```bash
cmake -B build -DFILAMENT_BUILD_PLUGIN=OFF
cmake --build build
ctest --test-dir build --output-on-failure --parallel 4   # writes demo_*.wav into build/
```

## Layout

```
dsp/      framework-independent DSP: delay lines, filters, voices, engine, presets
plugin/   JUCE wrapper: parameters, MIDI handling, editor UI
tests/    offline renderer: tuning, stability, release, demo WAVs
```

## License note

JUCE 8 is dual-licensed (AGPLv3 or a commercial license, with a free tier for small
developers). Personal use and experimentation are fine. Check the JUCE licensing
terms before distributing or selling the plugin.
