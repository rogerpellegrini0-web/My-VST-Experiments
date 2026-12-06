# Robotmakers VeloJump: velocity-triggered harmonic jumps

VeloJump is a MIDI processor for Cubase. It reads the velocity of each note you play. When
the velocity lands inside one of four windows, it moves the note up by that window's jump.
For example, hit a note harder and it sounds an octave higher. Each window can also keep
the original note under the jump, make the jumped ("harmonic") note softer or louder, send
a controller (CC) while it sounds, and send it on a different MIDI channel.

![VeloJump: window 2 lit after a note at velocity 108, keeping the original and sending CC 74 on channel 5; window 4 switched off](docs/screenshot.png)

## The four windows

Each window has:

| Control | What it does |
|---|---|
| **On / Off** | Switches the window on or off |
| **Trigger Vel** | The velocity at the centre of the window (1–127) |
| **Window ±** | How far either side of the trigger still counts (0–63). Trigger 96, ±4 covers velocities 92–100. The covered range is shown under the knobs |
| **Jump** | Semitones added to the note (−48 to +48). The interval is named underneath. **H***n* means the jump lands on the *n*th harmonic of the played note |
| **Indicator** | Lights while a note this window has transposed is held. Even a very short note lights it for a moment |

Under **Harmonic note**, these controls shape the transposed note:

| Control | What it does |
|---|---|
| **Keep Original** | **Off** (the default): the harmonic note replaces the note you played. **On**: the note you played sounds as well, unchanged (same pitch, velocity and channel, no CC), with the harmonic note layered on top. Both end when you release the key |
| **Vel Offset** | Added to the played velocity (−126 to +126). Negative makes the harmonic note softer, positive louder. The result stays within 1–127. Default −20, so a note hit at 96 sounds at 76 |
| **Channel** | MIDI channel for the harmonic note: **Same** (the channel you played on) or **Ch 1–16** |
| **CC Number** | A controller (CC 0–119) to send with the harmonic note, or **Off** (the default) |
| **CC Value** | The value that controller is set to just **before** the harmonic note starts. It goes back to **0** just **after** the note ends (its note-off) |

Default settings (harder playing reaches higher harmonics):

| Window | Velocities | Jump |
|---|---|---|
| 1 | 96 ± 4 (92–100) | +12, octave (H2) |
| 2 | 106 ± 4 (102–110) | +19, octave + 5th (H3) |
| 3 | 115 ± 3 (112–118) | +24, two octaves (H4) |
| 4 | 123 ± 4 (119–127) | +28, two octaves + major 3rd (H5) |

Velocities below 92 (and the gaps 101 and 111) play untransposed. Every window starts with
Keep Original Off, Vel Offset −20, CC Off and Channel Same.

The strip at the top shows the four windows on the velocity scale. A white line marks the
last velocity you played, and the header names the window it triggered.

### Details

- **Overlapping windows:** if a velocity falls into more than one window, the
  lowest-numbered window wins.
- **Held notes keep their jump.** Every note-off goes to the same note as its note-on,
  even if you change a window while the note is held. No notes hang.
- **Keep Original + Channel:** keep the original on your main sound and send the harmonic
  note to another channel, and the jumps can play on a different instrument layered over what you play.
- **Settings are fixed when the note starts.** Whether the original is kept, and the harmonic note's channel and CC, are
  remembered, so its note-off and its CC reset go where the note-on went, even if you
  change a window while the note is held.
- **Shared CCs:** if several harmonic notes on the same channel use the same CC, it returns
  to 0 when the *last* of them ends. That way a note that is still sounding doesn't have
  its CC pulled out from under it.
- The CC is sent on the harmonic note's channel. Pick a CC your synth responds to (CC 74
  brightness or CC 1 mod wheel, say) or one you've mapped to a parameter.
- **Out of range:** if a jump would go past MIDI note 127 (or below 0), the note plays
  untransposed, once, with no velocity offset, CC or channel change.
- **All Notes Off / All Sound Off** ends every held note, including harmonic notes on other
  channels, and returns their CCs to 0.
- **Everything else passes through** on its own channel: sustain pedal, mod wheel, pitch
  bend, channel aftertouch and other controllers. Polyphonic aftertouch follows its
  transposed note (and the kept original). If you send harmonic notes to another channel, keep in mind that the
  sustain pedal and pitch bend are **not** copied to that channel.
- Each MIDI channel is handled separately, so it works with MPE and split setups too.
- All settings can be automated, and they're saved with the project.

## Using it in Cubase

Cubase's **MIDI Insert** slots can only hold Steinberg's own MIDI plug-ins. Third-party
plug-ins can't go there. VeloJump therefore loads as an **instrument with a MIDI output**,
the same way as other MIDI tools like chord generators. It makes no sound itself. You route its MIDI output to
the instrument you want to play.

1. **Add an instrument track with VeloJump** (it's listed under *My VST Experiments*).
   Set its MIDI input to your keyboard (or *All MIDI Inputs*). Turn on *Monitor* or
   record-enable it so it receives what you play.
2. **Add the track for the sound you want to play**: an instrument track with your synth, or a
   MIDI track routed to one. In the Inspector, set its **MIDI input** to **VeloJump**.
   Cubase lists plug-in MIDI outputs in that menu by plug-in name. Turn on *Monitor* or
   record-enable this track too.
3. Play. Notes in a window come out transposed, and the window's indicator lights.

Tips:
- Make sure the second track gets its MIDI **only** from VeloJump, not from *All MIDI
  Inputs*. Otherwise you'll hear every note twice.
- To **record**, record on the VeloJump track. That keeps your original playing editable,
  and the jumps are applied on playback. To print the transposed notes instead, record on the
  second track.
- **Harmonic notes on another channel:** set the receiving track's MIDI channel to **Any**.
  A track set to a specific channel moves every note onto that channel. To play the
  harmonic notes on a separate instrument, give that instrument its own track with MIDI
  input **VeloJump**, and use the track's *Input Transformer* (Inspector) to let through
  only the harmonic channel. Filter the first track the same way to keep out that channel.
- *MIDI Thru Active* must be on (Studio → Studio Setup → MIDI). It is on by default.

## Installing on Windows

1. On GitHub, go to **Actions → Build**, open the latest successful run and download the
   **VeloJump-Windows-x64** artifact.
2. Unzip it. Copy the whole **`VeloJump.vst3`** folder to `C:\Program Files\Common Files\VST3\`.
3. In Cubase, open **Studio → VST Plug-in Manager** and click *Rescan*, or restart Cubase.

## Building and testing

VeloJump builds alongside Filament (see the main README):

```bash
cmake -B build
cmake --build build --config Release --target VeloJump_VST3
```

The note logic has no JUCE dependency and has its own tests:

```bash
cmake -B build -DFILAMENT_BUILD_PLUGIN=OFF
cmake --build build --target velojump_test
ctest --test-dir build -R velojump --output-on-failure
```

```
velojump/core/     window matching, note tracking, interval names (no JUCE)
velojump/plugin/   JUCE wrapper: parameters, MIDI in/out, editor UI
velojump/tests/    unit tests for the core
```
