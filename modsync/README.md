# Robotmakers ModSync: Cubase → modular sync for the Moon 568 / Q960 rig

ModSync is a VST3 instrument that makes Cubase the clock for the modular. It sends
clock, reset and gates as **sample-accurate pulses on audio outputs**, so nothing goes
through MIDI. It also listens to what comes back from the modular and works out the
timing offsets for you.

It covers the three problems:

| Problem | Cause | Fix |
|---|---|---|
| 1. Latency and jitter | MIDI clock → 553 adds USB/MIDI jitter (~1 ms) and a latency nobody compensates | Clock is an audio pulse, accurate to the sample. Cubase delay compensation plus a **calibrated Advance** puts the modular's sound on the grid |
| 2. First step skipped on start | The sequencer is sitting on step 1 and the first clock moves it to step 2. Or a stale state is left over from the last stop | Every start, and every cycle-loop jump, sends a **Reset a few ms before the first clock**. That clock then plays step 1. Starting in mid-pattern works too: the plugin either chases or waits for the next pattern start |
| 3. Q960 CV still moving when the gate opens | The 568 row that shifts the Q960 and the rows that gate the voices fire together. The Q960 needs a few ms to change and settle, but the envelope opens at once | Put the voice gates through the **511AC gate delay** so they open a few ms later. Calibration measures, from a VCO's pitch, when each note is in tune and tells you how much delay to set |

**Full user manual (setup with a UAD Apollo, patching, calibration, reference):
[docs/ModSync-Manual.html](docs/ModSync-Manual.html)**: download it and open it in a browser.

![ModSync editor](docs/editor.png)

---

## The window

The window shows **ROBOTMAKERS MODSYNC** with indicator lights along the top (CLOCK,
RESET, RUN, BAR, RHYTHM, CHASE, WAIT), the current **pattern step**, a **Moon 568 preset** button
and a **MIDI lanes…** button that opens the lane settings in their own small window.
Below are panels of knobs (double-click for the default) for Timing, Sequencer and
Outputs, a Groove & Rhythm panel (swing, the rhythm menu and the pattern's cells), the
Q960 graph and the calibration panel. The status line shows Cubase's time signature and
the pattern length.

## Swing, shuffle and groove

The **Swing** knob (50 % = straight, 66.7 % = triplet feel, 75 % max) delays every
second clock pulse; **Swing On** picks 1/16 or 1/8. Everything the 568 does follows its
clock, so the voices and the Q960 swing together, and the Advance keeps them on the swung
grid. Beats and pattern starts never move, so resets, the home step and the Q960's stage
9 work as before. It can be automated in Cubase. MIDI lanes follow Cubase's own timing.

**Groove templates** add a timing feel on top: Samba, Bossa nova lilt, Viennese waltz,
Habanera / tango lilt, Notes inégales (and a light version), MPC funk, Laid-back
backbeat, Pushed offbeats, Compound lilt (6/8) and Triplet lilt (12/8). Each moves the
positions of a short cycle by its own small amount (the first position never moves), and
**Amount** scales it from straight (0 %) to 150 %. The 568, the Q960 and the Rhythm
output all follow it.

## Rhythm output (568 row C / voice 2)

A ninth output, **Rhythm**, goes to the 568's **SHIFT IN 3**, so Row C steps on its own
clock. With all 32 steps of Row C switched on, voice 2 plays exactly the chosen rhythm
while rows A, B and D stay on the main clock. **Off** sends a copy of the clock (chase
clocks included), so the 568 works as before.

* **Library (56 patterns):** basics; Latin (son and rumba claves, bossa, samba, baião,
  tresillo, cinquillo, habanera, tango, 6/8 bell); dances (waltz, minuet, sarabande,
  polonaise, mazurka, siciliana, gigue, tarantella, march); Indian talas (claps of
  Teentaal, Jhaptaal, Ektaal, Rupak, Dadra, Keherwa); Berlin School (gallop, reverse
  gallop, 7/13/15-step phase figures, ratchets, 32nds, mutating lines); Euclidean.
* Hits use the clock's timing and swing; ratchets are never closer than the Chase
  Interval (10 ms, what the 568 needs). **Rhythm Phase** restarts the figure every
  pattern, or lets it run free from bar 1 so odd lengths drift against the pattern.
  Mutating patterns depend only on the song position, so takes repeat exactly.
* If the 568's shift inputs are normalled in a chain, patching SHIFT IN 3 can take row D
  off the clock too: then patch the clock into SHIFT IN 4 as well.

**Time signature:** ModSync reads Cubase's time signature. Set **Bars** (1–16) and the
pattern length follows it (2 bars of 3/4 at 1/16 = 24 steps); "use steps" keeps the
Pattern Length knob. Program the 568 to the same length (music from step 2, Reset Every
Pattern on).

## 1. The patch

```
 PC / Cubase ── DC-coupled audio interface (ES-8/ES-9/ES-6 class is ideal)
   OUT 1  Clock ── STG Active Multiples mult 1 ─┬─► 568  SHIFT IN 1
                                                └─► IN 1   (loopback reference)
   OUT 2  Reset ── STG Active Multiples mult 2 ─┬─► 568  RESET ALL
                                                └─► Q960 STAGE 9 (Stop) trigger input
   OUT 3  Run   ── optional (scope, a VCA "mute when stopped", other modules' run input)
   OUT 4  Bar   ── optional (pulse at each pattern start)
   OUT 9  Rhythm ─────────────────────────────────► 568  SHIFT IN 3 (row C, all steps on)

 568 row A (the "shift row") ──────────────────► Q960 SHIFT IN
 568 row B ──► 511AC in 1 ──► 511AC out 1 ──┬──► Voice 1 ADSR gate
                                            └──► IN 4   (calibration: gate timing)
 568 row C ──► 511AC in 2 ──► 511AC out 2 ─────► Voice 2 ADSR gate
 568 row D ──► 511AC in 3 ──► 511AC out 3 ─────► Voice 3 ADSR gate

 Q960 row 1 CV ────► Voice 1 VCO 1V/oct
 Voice 1 VCO audio out ──► IN 3 (calibration: pitch, lowest note >= 800 Hz, no filter/VCA)
 Q960 row 2 CV ────► Voice 2 VCO 1V/oct
 Q960 row 3 CV ────► Voice 3 VCO 1V/oct

 Voice mix out ────► IN 2   (voice audio: calibration + your recording)
```

How it plays:

* **One clock, one master.** Cubase → ModSync → 568 clock. Everything else follows
  the 568. The Q960's own oscillator stays stopped: the 568 shift row steps it.
* **Q960 = the notes, 568 = the rhythm.** On each step where the shift row has a
  trigger, the Q960 moves to its next stage. Its three rows give the pitches for
  voices 1–3 (melody, harmony, bass, or a chord), and 568 rows B–D decide which
  voices sound on that step. Put a shift trigger on every step where *any* voice plays a
  new note. If one voice should hold its pitch while another moves, give the held
  voice's row the same value on both stages.
* **The 511AC is the timing fix.** Its four channels delay rows B–D (one spare) by a
  few ms. The Q960 has then finished moving before the envelopes open. Start at about
  5 ms and let calibration set the exact amount. The 511AC handles roughly 1 ms to
  20 s, so you need the low end of the knob. The calibration readout makes that easy
  to set.
* **Reset to the Q960's stage 9.** Stage 9 is its special *Stop* stage: the row
  outputs are 0 V, and the next shift goes to stage 1. The reset parks the Q960 there,
  so the very first shift (step 1 of the 568) lands on stage 1, on the same step as
  the first voice gate, however many stages you use. Stage 9's mode switch must be on
  normal, not skip: a trigger into a skipped stage resets to stage 1, and the first
  note would be lost again.
* **553:** off clock duty. Its MIDI-clock path is what caused problem 1. Keep it for
  other jobs or as a spare.
* **567:** keep using it to store and recall your 568 setups. ModSync doesn't need it.

### Interface notes

* Outputs must reach **≥ 3 V with a fast rise** for the Q960's shift/trigger inputs
  (Q960 datasheet). At *Output Level* 100 % a DC-coupled modular interface gives
  +10 V. Most line outputs give about 5–8 V at full scale, which is enough.
* **AC-coupled interfaces** (e.g. the original silver Apollo) still pass the short
  Clock, Reset and Bar pulses. Set *Interface Outputs* to *AC-coupled (pulses only)*,
  which is the default: *Run* then becomes a start trigger, every MIDI lane sends
  triggers, and chase bursts use short pulses so the coupling can't sag them below
  the threshold. Choose *DC-coupled* only for DC-coupled outputs, which allow
  real gates.
* The **pitch input (IN 3)** takes a VCO's *audio*, so any (AC-coupled) audio input
  works: ModSync tracks the oscillator's pitch cycle by cycle and measures the Q960's
  settling in cents.

---

## 2. Cubase setup

1. Add **ModSync** on an instrument track. The track's own Output carries only the first
   output, *Clock*. Click ModSync's **Activate Outputs** button in the VST Instruments
   window (F11) and tick *Reset* and *Rhythm* (and *Run*, *Bar*, *Lane 1–4* if used). Each one then gets
   its own MixConsole channel (e.g. "ModSync – Reset") to route separately.
2. In *Studio → Audio Connections → Outputs*, make a mono output bus for each interface
   output you patched. Route each ModSync output channel straight to its bus, with the
   fader at 0 dB and no inserts. Keep them out of your main mix.
3. Return tracks: one stereo audio track with input = interface IN 1/IN 2 → send it
   to ModSync's side-chain **Return A** (left = loopback, right = voice). If you patched
   IN 3/IN 4, make a second one for **Return B** (left = VCO pitch, right = gate). Turn
   on *Monitor* on these tracks so they reach the plugin while stopped. Your normal
   recording track for the modular can use IN 2 as usual.
4. Optional: put MIDI parts on channels 1–4 of the ModSync track to drive
   Lanes 1–4 (outputs 5–8) straight from the DAW (see §5).
5. Keep *Constrain Delay Compensation* off while playing back.

**About the latency:** ModSync reports a fixed latency (the *Latency Budget*, 100 ms by
default) so that it can send things *before* their time. Cubase compensates by
pre-reading playback, so tracks don't sound later. You only change the budget while
stopped: the new value takes effect at the next stop.

---

## 3. Calibration

1. Stop the transport. Set the 511AC to about 5 ms. Set the voice envelopes to a
   fairly short release so each note ends within about 100 ms.
2. Press **Calibrate**. ModSync sends 24 clock pulses, 250 ms apart. The 568 steps
   through its pattern and the voices play whichever steps are set.
3. Read the result:
   * **Loopback / voice:** the round trip of each, with its spread. A spread over 1 ms
     on the voice means the 568 is catching the clock unreliably. Check the pulse width
     and level.
   * **Advance:** press **Apply Advance**. This is how early the clock has to leave so
     the voice sounds on the grid. It covers the 568's response, the 511AC delay, the
     envelope attack, and any interface latency the driver doesn't report.
   * **Pitch at the gate:** how many cents each note is still off its new pitch when its
     gate opens, and the margin to the 20-cent and 5-cent points. If it says *"The gate
     opens before the note is in tune"*, turn the 511AC up by the amount shown and
     **calibrate again**. More gate delay also means more Advance. For this, patch the
     audio of a VCO following Q960 row 1 (lowest note 800 Hz or more, straight to
     the interface, no filter or VCA) into IN 3.
4. Press Play once. The start reset puts the 568 and the Q960 back on step 1.

*Host Round Trip* (optional): enter the input + output latency shown under
*Studio Setup → Audio System*. ModSync then also measures the latency your driver does
*not* report and adds it to the Advance. Your recordings then land on the grid, not
just what you hear. Leave it at "unknown" and only the modular's own delay is used:
what you hear is in time, and recordings can be off by whatever the driver
mis-reports.

To calibrate the MIDI lanes instead, set *Calibrate Through* to *Lane 1* and patch
Lane 1 to a voice gate. The result goes to *Lane Advance*.

---

### MIDI latency (e.g. Encore Expressionist)

Gates from a MIDI-to-CV converter come through the MIDI path, which has a delay and some
jitter. Patch one converter gate to *Return B right* (or pick another return with *MIDI
Gate Input*). Play a part with one short note per beat to the converter (track Delay at
0, cycle off), press **Measure MIDI**, then Play. ModSync places each gate edge where
Cubase would record it and compares it with the nearest beat. It reports the median
delay and the jitter, and the value to enter as the MIDI track's *Delay* in the Inspector.
It needs *Host Round Trip* or a calibration loopback to know where recordings land.

## 4. What happens on start, stop and loop

| Situation | What ModSync sends |
|---|---|
| Play from a pattern start (e.g. bar 1) | Reset (`Reset Lead` before the clock, 10 ms), then the clock: step 1 plays on the downbeat |
| Play from mid-pattern, *Chase* | Reset, then a burst of fast clocks (every `Chase Interval`, 10 ms) up to the right step, then the clock on time. The shift row chases the Q960 along with it. Voices can give a short blip during the burst |
| Play from mid-pattern, *Wait* | Holds the clock until the next pattern start, then starts cleanly |
| Cycle loop jumps back | Same as a start at the loop's start. The reset is placed *before* the jump using the latency budget, so the loop's first step is never late |
| Stop | Clock stops and Run goes low. With *Reset On Stop*, also a reset |
| *Reset Every Pattern* | Also re-sends the reset before every pattern start, so a missed clock can never leave the rig out of step for more than one pattern |

* *Pattern Length* is counted from bar 1 at the *Clock Resolution* (16 × 1/16 = one
  bar). Set it to the 568 row length you use (up to 32). It only matters for
  mid-pattern starts, loops that don't start on a pattern boundary, and the Bar output.
  With rows of different lengths, start from bar 1 or use *Wait*.
* **The Moon 568 (confirmed on the rig):** a reset (Reset All or the 568A row resets)
  parks every row *on* step 1 without playing it; the next clock goes to step 2. Step 1
  only sounds when a clock wraps onto it. So on the 568 **the music starts on step 2**:
  step 1 is a "home" step, like the Q960's stage 9 (for 32-step patterns it holds the
  last step, which plays on the wrap just before each reset). It also needs about 10 ms
  after a reset and clocks about 10 ms apart. The **Moon 568 preset** button sets: 1/16,
  Pattern Length 32, *Reset, then clock plays step 1*, Chase, Reset Lead 10 ms, Chase
  Interval 10 ms, Reset Every Pattern on, Reset On Stop off. *Set Reset Pos* on the 568
  sets where a row loops, not where the reset sends it; leave it cleared.
* *Start Behaviour*: the default (*Reset, then clock plays step 1*) suits the 568 with
  its home step. *Reset plays step 1* and *Reset, one silent clock, then step 1* are for
  sequencers that behave differently. Test with an uneven pattern (a single trigger):
  an every-other-step pattern can't show whether things are a step early or late.
* *Chase Interval* / *Reset Lead* default to 10 ms. With the 100 ms Latency Budget that
  chases up to about 8 steps; deeper starts wait for the next pattern start. The status
  line shows where each start landed and whether ModSync chased.
* The reset pulse is kept shorter than `Reset Lead`, so it is over before the first
  clock arrives. Many sequencers ignore clocks while reset is held high.

---

## 5. The MIDI lanes (the DAW-driven option)

Lanes 1–4 (outputs 5–8) turn notes on MIDI channels 1–4 into gates or triggers. Each
lane has its own *Trim*, and *Lane Advance* applies to all of them. You can use them
for extra voices programmed in Cubase. They also give you a way to drive the Q960
without the 568: Lane 1 in *Trigger* mode → Q960 shift with *Lane 1 Trim* = +6 ms,
and Lanes 2–4 as gates. The shift then leaves 6 ms ahead of the gates and the 511AC
isn't needed. With overlapping notes the gate drops for the *Retrigger Gap* so that
envelopes retrigger.

---

## 6. Things to check on your rig

The behaviour above is what the plugin does. I could not confirm these hardware
details from the manuals, so check them once:

* Whether the **568 plays step 1 on the first clock after a reset** (default setting)
  or on the reset itself. Press Play at bar 1 and listen for whether step 1 is there.
* Confirmed: a reset parks the 568 on step 1 silently (Reset All and the 568A row
  resets alike), hence the home step above. The 568A's per-row resets stay free.
* Whether the **511AC delays the end of the gate as well as the start**. If it only
  delays the start, gates get shorter by the delay, which doesn't matter at a few ms.
* How the **568's SHIFT IN 2–4 are normalled** (each to IN 1, or in a chain): it decides
  whether row D needs its own clock cable once SHIFT IN 3 carries the Rhythm output.
* Confirmed: the 568 needs clocks about 10 ms apart (5 ms is unreliable). If chasing is
  unreliable, raise *Chase Interval* or use *Wait*.

---

## 7. Code and tests

```
modsync/core/SyncEngine.*   transport → pulses/gates; delay-compensation scheduling
modsync/core/Calibrator.*   test pulses, onset detection, pitch tracking, suggestions
modsync/core/MidiLatencyMeter.*  MIDI-converter gate timing vs. the grid
modsync/core/RhythmLibrary.*     the Rhythm output's pattern library
modsync/plugin/             JUCE VST3 wrapper and editor
modsync/tests/              behavioural model of the rig + tests
```

The tests drive the engine from a simulated Cubase and audio interface (with
output/input latency and an under-reporting driver), plus a model of the 568, a Q960
with a slow CV, the 511AC and the voices. They check:

* calibration recovers the modular's delay and any latency the driver doesn't report
* after calibration, recorded gates land within 0.3 ms of the grid
* the first step played is step 1, and the Q960 is on stage 1 at the first gate
* the pitch measurement matches the simulated Q960 + VCO to about 0.1 ms, through
  DC- and AC-coupled (one- and two-stage) inputs, with noise, sine or saw oscillators
* the margin check flags a 1 ms gate delay and clears a 12 ms one
* through AC-coupled outputs (2–10 Hz high-pass), resets, chases and loops still land
* starts in mid-pattern work in both Chase and Wait modes
* cycle loops (aligned and not) never double or drop a clock
* sequencers that play step 1 on the reset, or that need a silent clock after it, are
  handled (starts, chases, loops and per-pattern resets)
* a sequencer that misses clocks under 3 ms apart ends up one step off with 2 ms chase
  clocks and right with longer ones
* with a 568 that parks on step 1 after a reset, the home-step layout puts the music's
  step 1 on every downbeat (the first included) and step 32 on the last 16th
* random block sizes and tempo changes keep every clock to the sample
* MIDI lanes handle advance, retrigger and note-off
* swung clocks land exactly on their swung positions (1/16 and 1/8, 60–75 %), beats and
  pattern starts don't move, and chased starts, loops and per-pattern resets stay right
* the Rhythm output with Rhythm Off copies the clock exactly (chase clocks and resyncs
  included); claves land on the clock's 16ths; a 3/4 waltz, 13-step figures (restarted
  and free-running), chased and waiting starts, ratchets (spaced at least the Chase
  Interval) and swing put every hit in place; mutation is the same from any start
* groove templates put every clock where the template says (full and half Amount,
  interpolated between template positions); the Rhythm output and chased starts follow
* changing the rhythm, Rhythm Phase or Clock Resolution while playing carries on from
  the current position, without silence or a burst
* the MIDI meter finds a simulated converter's delay and jitter (also with AC inputs,
  mid-bar starts, other tempos, and no host MIDI delay compensation)

```
cmake -B build -DFILAMENT_BUILD_PLUGIN=OFF && cmake --build build && ctest --test-dir build
```

The Windows VST3 comes from the GitHub Actions build (`ModSync-Windows-x64` artifact).
