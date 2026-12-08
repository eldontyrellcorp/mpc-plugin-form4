# Form-4: design

A compact analogue-style polysynth for MPC standalone, modelled on the feature set of a 2025
four-voice, Pro-One-panelled analogue poly (two oscillators per voice, a 4-pole ladder with
feedback, two ADSRs, one LFO, a two-bus modulation section, poly aftertouch, a "vintage"
instability control, arpeggiator and step sequencer). Original code and sound; no maker's
name, artwork or factory patches are used.

Instrument, 0 in / 2 out, MIDI in. Manufacturer "Stephane Schmitz", name "Form-4", uid `Szpm`.

## 1. Voice

```
OSC A  saw + pulse (any combination), PW, hard sync to B ─┐
OSC B  saw + tri + pulse, PW, fine, Lo Freq, Keyboard ────┼─► MIXER ─► (+ FEEDBACK) ─► LADDER 24 dB ─► VCA ─► out
NOISE  white / pink / violet ─────────────────────────────┘     ▲                      │
                                                                 └── drive ◄─ tanh ◄────┘
FILTER ENV (ADSR) ─► cutoff (amount, velocity)      AMP ENV (ADSR) ─► VCA (velocity)
```

- **Oscillators**: one phase accumulator each; the selected waves are summed (PolyBLEP saw and
  pulse, PolyBLAMP triangle), so any combination sounds like the panel switches. Osc A can be hard
  synced to Osc B (phase reset with a BLEP correction of the saw/pulse step). Osc B **Lo Freq**
  drops it ~7 octaves (≈0.1–30 Hz) so it works as a per-voice LFO; **Keyboard** off makes Osc B
  ignore the key (drone / fixed-rate LFO).
- **Mixer**: Osc A, Osc B and Noise levels. Noise colour: white, pink (Kellet), violet
  (differentiated white).
- **Feedback**: the filter output, through a `tanh` drive stage, is added back into the filter
  input. Low settings thicken, middle settings growl, high settings break up and squeal, like
  the feedback paths on modern Prophet-lineage instruments.
- **Filter**: 4-pole ZDF ladder (from Chimera's `ladder.h`) with resonance up to
  self-oscillation and **bass compensation** (passband gain restored as resonance rises).
  Key tracking Off / ¼ / ½ / Full. Envelope amount is bipolar; Filter Vel scales it by velocity.
- **Envelopes**: two ADSRs with analogue-style exponential segments (Chimera's envelope with
  curve 0). Amp Vel scales the VCA by velocity.

## 2. Modulation (the panel section, not a matrix)

Four **sources**: Filter Env, Osc B, LFO (one per voice, so per-voice sources can change its rate
and depth), Aftertouch.

- Filter Env, Osc B and LFO each have a bipolar **Amount** and a **Bus**: *Wheel* (multiplied
  by the mod wheel) or *Direct*.
- Each bus has eight **destination switches**: A Freq, B Freq, A PW, B PW, Cutoff, Amp,
  LFO Rate, LFO Amt. A destination can be on both buses.
- **Aftertouch** always runs direct, with its own six switches: A Freq, B Freq, Cutoff, Amp,
  LFO Rate, LFO Amt (no PW, as on the hardware). **AT Mode**: Off / Channel / Poly. Poly uses the
  MPC pads' per-note pressure, and channel pressure from a keyboard still reaches every voice.

Scaling at 100 % (amounts are squared-with-sign, so small settings are fine-grained):

| Destination | 100 % |
|---|---|
| A Freq / B Freq | ±48 semitones (exponential) |
| A PW / B PW | ±45 % width |
| Cutoff | ±6 octaves |
| Amp | ±100 % (gain 0–2) |
| LFO Rate | ±4 octaves |
| LFO Amt | sets the LFO's depth (0–1); while any source is routed here, the LFO is silent until modulated (aftertouch vibrato) |

Osc B and noise-LFO modulation of A Freq, B Freq, PW and Cutoff is applied **every sample**
(cross-mod/FM sounds); everything else at a 16-sample control rate with per-sample ramps.

**LFO**: Triangle, Sine, Saw Up, Saw Down, Square, S&H, Smooth Random, Noise, DC. Rate 0.05–50 Hz
or tempo sync, key retrigger. DC is a constant +1, so the wheel bus or aftertouch can push
several destinations by a fixed amount.

## 3. Performance

- **Voices** 1–8 (4 by default, as on the hardware). Oldest-released stealing.
- **Voice Mode**: Poly or Unison (2–8 voices stacked on the last note, Uni Detune spread).
- **Chord** (the MPC version of chord memory): Off, Octave, Fifth, Oct+5th, Major, Minor, Sus2,
  Sus4, Maj7, Min7, Dom7, Min9. Each key plays the chord in Poly mode.
- **Glide**: polyphonic portamento, time in ms.
- **Bend Range** 1–12 semitones.
- **Vintage** 0–100: per-voice static detune of each oscillator (±12 cents at 100), slow
  per-voice pitch drift (±6 cents), cutoff offset (±⅓ octave) and envelope-time scatter (±15 %),
  re-rolled at every program change / reset. 0 = perfectly matched voices.

## 4. Arpeggiator

Up, Down, Up-Down, Random, Played (key order), Chord. Rate in note divisions at the MPC's tempo
(1/4 … 1/32, triplets). Octaves 1–3, Repeats 1–4 (each note played n times), Gate, Swing.
Hold: Off / Latch (new keys add to the held set) / Relatch (the next chord after all keys were
released replaces the set). Poly aftertouch on a held key accents that note in the pattern.

## 5. Sequencer (phase 2)

Built-in patterns: Acid Line, Octave Bass, Minor Arp, Chord Pulse, Berlin, Offbeat, Stab Riff,
Rise (text in `src/seq.h`). A key joins the current step when it starts within 80 ms of the step's
first key; a key pressed while an earlier one is held starts a glide step.

64-step polyphonic sequence (up to 4 notes per step, ties, rests, per-step glide) recorded from
the pads/keyboard with parameter buttons Rec / Rest / Tie / Clear (they reset themselves). Stored
in the project (extra state). Playback modes: Retrigger, Continue, One Shot, Step (each key
advances one step). The key pressed transposes the sequence relative to its first note.
Destination: Notes, or a modulation destination (A Freq, B Freq, Cutoff, LFO Rate, A PW, B PW,
Feedback), with the step's pitch as the level, as on the hardware.

## 6. CPU

Per voice: 2 phase accumulators with up to 5 BLEP'd waves, one noise source, one ladder (one
`fastTanh`), one feedback `fastTanh`, two envelopes, one LFO. The ladder coefficient is computed
at control rate with a Padé tangent, and per sample only when audio-rate modulation reaches the
cutoff. Target: 8 voices well under 15 % of one A55 core.

## 7. Parameters

Parameter 0 = Volume. IDs and order are permanent; later phases only append; choice lists only
grow at the end. Indices in `src/params.h`.

- Phase 1 (0.1.0): global 10, Osc A 6, Osc B 9, mixer 3, filter 5, envelopes 9, LFO 4, mod
  section 29, arp 8 → 83 parameters.
- Phase 2 (0.2.0): sequencer 13 (Seq, Pattern, Mode, Rate, Gate, Latch, Dest, Depth, Rec, Rest,
  Tie, Clear, Swing) → 96 parameters.
- Phase 3 (0.3.0): no new parameters.

## 8. Phases

1. **Core** (0.1.0, done): everything in §1–4, 16 programs, SDK-kit `ui.json`, offline tests.
2. **Sequencer** (0.2.0, done): §5 in `src/seq.h`. Rest / Tie / Clear act on every flip of their
   switch (the plugin never writes parameters back to the host); the switch positions are
   re-read after a program change or project load so loading never triggers them. Recording
   happens on the audio thread; `saveExtraState` copies the User pattern under a version counter.
   Eight built-in patterns let programs carry a sequence.
3. **Polish** (0.3.0, done): skin from `tools/make_skin.py` (10 pages under 5 page buttons, each control on one page only
   except PERFORM; graphite panel, walnut
   cheeks, silkscreen sections of four = Q-Link rows, film-strip knobs with an amber arc, LED
   buttons, LED selector lists for 2–4-way choices, amber windows with a menu for longer lists),
   65 programs from `tools/make_presets.py` levelled by `tests/balance.sh` (0.3.1: 105).
   Still open: CPU reading on the MPC (its CPU meter; the tools cannot read it).
