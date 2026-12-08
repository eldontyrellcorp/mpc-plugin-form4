# Form-4

A compact analogue-style polysynth for Akai MPC standalone hardware (MPC OS 3.10.1 or later), by
Stephane Schmitz, built with the MPC Plugin SDK. Instrument, 0 in / 2 out (mono voice summed to
both), MIDI in. Manufacturer "Stephane Schmitz", name "Form-4", uid `Szpm`.

Form-4 is modelled on the **Sequential Fourm** (2025), a four-voice analogue poly with a
Pro-One-style panel. It has the Fourm's main features:

- two oscillators per voice: saw and pulse on A with hard sync; saw, triangle and pulse on B with
  Lo Freq;
- noise and filter feedback with drive, into a 4-pole resonant low-pass filter with bass
  compensation;
- two ADSRs and one LFO;
- a modulation section with a wheel bus and a direct bus. Its sources are the filter envelope,
  Osc B, the LFO and poly aftertouch;
- a Vintage control that makes the voices differ slightly, as analogue voices do;
- unison, chord memory, an arpeggiator and a 64-step polyphonic sequencer.

On the MPC, Form-4 adds up to 8 voices and built-in sequencer patterns.
The original's multi-wave LFO, microtonal tunings and pedal settings are not modelled (see
below).

The DSP, the drawings, the lettering and the name are original: no Sequential code, patches or
artwork are used. Sequential and Fourm are trademarks of Sequential LLC; this plug-in is not
affiliated with Sequential.

## Screens

| | |
|---|---|
| ![PLAY · PERFORM: the controls played most](preview/01_PERFORM.png) | ![OSC · OSCILLATORS](preview/03_OSCILLATORS.png) |
| ![FILTER · FILTER AMP: the filter and the two envelopes](preview/05_FILTER_AMP.png) | ![MOD · SOURCES: the LFO, the source amounts and buses](preview/06_SOURCES.png) |
| ![MOD · BUSES: the Wheel and Direct destinations](preview/07_BUSES.png) | ![SEQ · SEQUENCER: the step sequencer](preview/10_SEQUENCER.png) |

Every page is in [`preview/`](preview/).

**Version 0.3.0 = phases 1–3**: the complete voice, the modulation section, unison, chord,
vintage, the arpeggiator (phase 1); a 64-step polyphonic step sequencer (phase 2); a panel-style
touch UI and 105 levelled programs (phase 3; 40 more in 0.3.1).

## What works

- **Osc A**: Saw and Pulse switches (both at once is allowed), PW, Freq ±24 st, **Sync** (hard sync to Osc B).
- **Osc B**: Saw, Tri and Pulse switches (any combination), PW, Freq ±24 st, Fine ±50 ct,
  **Lo Freq** (6 octaves down: a per-voice LFO), **Keyboard** (off = fixed pitch, C3 + Freq).
- **Mixer**: A Level, B Level, Noise (White / Pink / Violet).
- **Feedback**: filter output → drive → filter input. Low settings fatten the sound, middle settings
  growl, high settings break up.
- **Filter**: 4-pole ladder, Cutoff, Resonance up to self-oscillation, with bass compensation.
  Filter Env (bipolar), Key Track (Off, ¼, ½, Full), Filter Vel.
- **Envelopes**: Flt and Amp ADSR (1 ms – 10 s), Amp Vel.
- **LFO**: Triangle, Sine, Saw Up, Saw Down, Square, S&H, Smooth Rnd, Noise, DC. Rate 0.05–50 Hz or
  LFO Sync to the MPC tempo (1/32 … 4 bars), LFO Retrig (restart on each note). Each voice has its own LFO.
- **Modulation section**: three sources (FEnv, OscB, LFO), each with a bipolar Amount and a Bus.
  - The **Wheel** bus is scaled by the mod wheel; the **Direct** bus is always on.
  - Each bus has eight destination switches (`W …` / `D …`): A Freq, B Freq, A PW, B PW, Cutoff,
    Amp, LFO Rate, LFO Amt. Osc B reaches the audio destinations every sample, so FM, cross-mod
    and AM all work.
  - **Aftertouch** (`AT Amount`) is always direct, with six switches: A Freq, B Freq, Cutoff, Amp,
    LFO Rate, LFO Amt.
  - `AT Mode` Poly reads the MPC pads' per-note pressure. Channel pressure from a keyboard still
    reaches every voice.
  - Routing a source to **LFO Amt** makes it the LFO's depth (e.g. AT → LFO Amt with LFO → A Freq
    gives vibrato on pressure).
  - By default the LFO (30 %) is on the Wheel bus to A and B Freq, so the mod wheel gives vibrato.
- **Voices** 1–8 (4 by default). **Voice Mode** Poly / Unison (Uni Voices 2–8, Uni Detune).
  Unison has last-note priority and returns legato to a held key.
- **Chord** (chord memory): every key plays Octave, Fifth, Oct+5th, Major, Minor, Sus2, Sus4,
  Maj7, Min7, Dom7 or Min9. Poly mode only; it also works with the arp.
- **Glide** (polyphonic), **Bend Range** 1–12, sustain pedal (CC 64), mod wheel (CC 1).
- **Vintage**: per-voice detune of each oscillator, slow pitch drift, cutoff offset and envelope
  time scatter. 0 = identical voices.
- **Arpeggiator**: Up, Down, Up-Down, Random, Played, Chord. Arp Rate 1/4 … 1/32 (with
  triplets), in time with the MPC (on its grid when the transport runs). Octaves 1–3, Repeats 1–4,
  Gate, Swing. Hold: Off / Latch (keys add to the set) / Relatch (a new chord replaces it).
  Poly aftertouch on a held key accents that key's notes.

## Step sequencer (SEQ page)

- **Seq** on: the keys play the pattern instead of notes (it replaces the arpeggiator). The key you
  hold transposes the pattern relative to its first note.
- **Seq Pattern**: *User* (your recording) or a built-in pattern: Acid Line, Octave Bass, Minor Arp,
  Chord Pulse, Berlin, Offbeat, Stab Riff, Rise.
- **Seq Mode**:
  - *Retrigger*: every new key restarts the pattern.
  - *Continue*: new keys only transpose it.
  - *One Shot*: plays the pattern once.
  - *Step*: each key plays the next step.
- **Seq Rate**, **Seq Gate**, **Seq Swing**. With the MPC transport running, the pattern starts on
  the grid.
- **Seq Latch**: the pattern keeps running after you release the keys.
- **Seq Dest**:
  - *Notes*: the pattern plays notes.
  - *A Freq*, *B Freq*, *Cutoff*, *LFO Rate*, *A PW*, *B PW* or *Feedback*: the keys play normally
    and the pattern's pitches modulate that destination. 1 semitone of the pattern = 1 semitone
    (or 1/12 octave of LFO rate) at 100 % **Seq Depth**.
- **Recording**:
  1. Turn **Seq Rec** on. The User pattern is cleared, and the keys sound while you record.
  2. Play one step per key or chord. Keys that start within 80 ms of each other become one step
     (up to 4 notes). A key pressed while the previous key is still held makes a **glide** step: the
     notes slide without retriggering, acid-style.
  3. Flip **Seq Rest** or **Seq Tie** (either direction) to add a rest or a tie.
  4. Turn **Seq Rec** off. Set **Seq Pattern** to *User* and turn **Seq** on to play it.
  5. **Seq Clear** (any flip) empties the User pattern.
- Up to 64 steps. The User pattern is saved with the MPC project.

## Programs

105 programs in 11 categories: BA bass (16), LD lead (14), PD pad (14), KY keys and PL pluck (14),
BR brass and ST strings (10), AR arpeggio (10), SQ sequence (13), FX (8), PC percussion (5), plus
Init. They are defined in `tools/make_presets.py`. Some show off particular features:

- **BA Step Tapper**: Step mode, so each pad you hit plays the next step.
- **SQ LFO Steps**, **SQ PW Steps** and **SQ Feedback Hit**: the sequencer drives the LFO rate,
  the pulse width or the feedback while you hold a note.
- **LD Tri Flute** and **LD Wah Press**: pressure gives vibrato or opens the filter.
- **PD Fifth Drone**, **KY Major Stab** and **LD Octave Lead**: chord memory.

`tests/balance.sh` renders each program and levels its Volume to about the same loudness (−17 dB
RMS on the loudest 300 ms, at least 3 dB of peak headroom). Some programs sit lower:

- **Short plucks and stabs** sit 2–6 dB lower, because they reach the 3 dB peak headroom first.
- **A few sparse arp and sequence programs, and the hi-hat,** sit up to 4 dB lower: they are at the
  +6 dB Volume limit.
- **BA Step Tapper** plays one step per key, so the test chord under-measures it.

## Touch UI

10 pages under the MPC's **five page buttons**, drawn by `tools/make_skin.py`. A button can hold
several pages: press it again to step to the next one. The title shows the button, the page and its
position (for example "MOD · PRESSURE · 3/3"), and LED dots under each button show how many pages it
holds. Each page has two bands of eight controls. Each silkscreened section of four is one Q-Link
row: top band left = row 1, top right = row 2, bottom left = row 3, bottom right = row 4.

| Button | Pages (press again for the next) |
|---|---|
| **PLAY** | PERFORM (the controls played most: filter, glide, vintage, LFO amount, volume, envelope times, arp / seq / chord / voice mode) → VOICE (voice mode, voices, unison, glide, bend range, chord, vintage, volume) |
| **OSC** | OSCILLATORS (Osc A with its sync, Osc B with Lo Freq and Keyboard, the wave switches) → MIXER (levels, noise and its type, feedback) |
| **FILTER** | FILTER AMP (filter with key track, filter ADSR, velocity, amp ADSR) |
| **MOD** | SOURCES (the LFO; each source's amount and bus) → BUSES (Wheel and Direct destinations) → PRESSURE (AT mode and amount, all six AT destinations) |
| **SEQ** | ARP → SEQUENCER |

Every control is on one page only, except PERFORM, which repeats the ones you play most so a sound
can be played from one page. Pages with fewer than 16 controls leave the rest of their Q-Links
unassigned rather than repeat controls from elsewhere.

- **Controls**: knobs with an amber position arc; rubber buttons with LEDs for switches; LED lists
  for 2–4-way choices; amber windows for longer lists (turn the Q-Link, or double-tap for the list).
- **Program-mode Q-Links**: Cutoff, Resonance, Filter Env, Feedback, Glide, Vintage, LFO Rate,
  Volume, Amp Attack, Amp Release, Flt Decay, LFO Amount, A PW, B Freq, Noise, Uni Detune.

The look is original. It uses no maker's name or artwork. `preview/` shows every page.

## Not yet implemented

- The hardware's LFO can mix several waves at once; here it plays one wave.
- Microtonal tunings, pot modes and pedal assignments of the hardware are not modelled.

## CPU

Desktop (x86) measurements from `tests/run.sh`: 0.1–1.1 % of a core per program with the 4-note
test chord; 8-voice chords and 8-voice unison are the most expensive. These numbers are for
orientation only; the MPC is much slower. The reading from the MPC's CPU meter is still to be taken.

## Build and test

```
python3 tools/build.py      # the SDK's build, then LICENSE into the plugin folder
./tests/run.sh
```

`tests/run.sh` builds `tests/preset_render.cpp` and does the following:

- renders every program, writing `build/tests/*.wav` and `build/levels.json`;
- renders a sweep of extreme settings: resonance and feedback at 100, sync + FM, unison 8, noise
  LFO, the arp and sequencer modes, and the sequencer driving modulation;
- runs a recording test: records C4, Eb4, a rest, G4 then Bb4 as a glide step, and a tie, then
  checks the project chunk and plays the pattern back;
- fails on NaN, silence or clipping;
- runs the SDK's host simulator.

`tests/balance.sh` levels the programs. After changing the parameters, run
`python3 tools/make_skin.py` (needs Pillow) to redraw the skin.

## Install

Copy `build/Stephane Schmitz - VST - Form-4/` into a folder named `VST2 Plugins` on a drive the MPC
uses. The MPC needs MPC OS 3.10.1 or later, with External plugins enabled (Preferences →
Enhancements (Beta) → Enable Enhancements and External Plugin Support).

## Files

- `src/Form4.cpp`: parameters, MIDI, voice allocation, unison / chord, arp and sequencer hookup.
- `src/seq.h`: the step sequencer (pattern data, built-in patterns, recorder, player).
- `src/presets_gen.h`: the programs, generated by `tools/make_presets.py`.
- `skins/`, `preview/`: the touch UI, generated by `tools/make_skin.py`.
- `src/engine.h`: the voice (oscillators with polyBLEP, noise, feedback, ladder, VCA, LFO, modulation).
- `src/params.h`: parameter indices (permanent) and choice lists.
- `src/envelope.h`, `src/arp.h`: from Chimera, adapted.

## Licence

GPL-3.0 (see [LICENSE](LICENSE)). All code is original to this project; the SDK framework (`math.h`,
`noise.h`, `smoother.h`) is used under its MIT licence, which is compatible with the GPL.
