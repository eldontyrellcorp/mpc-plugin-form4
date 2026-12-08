#!/usr/bin/env python3
"""make_presets.py - Form-4's programs.

    python3 tools/make_presets.py          (after a native build: it reads build/params.json)

Writes src/presets_gen.h: for each program, (parameter name, plain value) pairs applied on top of the
defaults. Choices are written by name here and turned into indices from build/params.json, so a
typo fails loudly.

Levels: if build/levels.json exists (written by tests/preset_render), each program's Volume is
corrected towards a common loudness and away from clipping. tests/balance.sh runs
build → render → regenerate → rebuild.

Categories (2-letter prefix): BA bass, LD lead, PD pad, KY keys, PL pluck, BR brass, ST strings,
AR arpeggio, SQ sequence, FX effects, PC percussion.

The modulation section works like the panel: each source (FEnv, OscB, LFO) has an amount and
picks a bus; each bus (Wheel, Direct) has its own destination switches, shared by the sources on it.
"""

import json
import os
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

params = json.load(open(os.path.join(ROOT, "build", "params.json")))["params"]
BY_NAME = {p["name"]: p for p in params if p["name"]}
assert len(BY_NAME) == len(params), "parameter names must be unique"
DESTS = ["A Freq", "B Freq", "A PW", "B PW", "Cutoff", "Amp", "LFO Rate", "LFO Amt"]
AT_DESTS = ["A Freq", "B Freq", "Cutoff", "Amp", "LFO Rate", "LFO Amt"]


def plain(name, value):
    if name not in BY_NAME:
        raise SystemExit("unknown parameter %r" % name)
    p = BY_NAME[name]
    if isinstance(value, bool):
        return 1.0 if value else 0.0
    if isinstance(value, str):
        ch = p.get("choices") or []
        if value not in ch:
            raise SystemExit("%s: %r is not one of %r" % (name, value, ch))
        return float(ch.index(value))
    return float(value)


class Patch:
    def __init__(self, name):
        assert len(name) <= 16, name
        self.name = name
        self.v = {}
        PRESETS.append(self)

    def set(self, **kw):
        for k, val in kw.items():
            self.v[k.replace("_", " ")] = val
        return self

    def __setitem__(self, k, val):
        self.v[k] = val

    def osc_a(self, freq=None, saw=None, pulse=None, pw=None, sync=None, level=None):
        for k, val in (("A Freq", freq), ("A Saw", saw), ("A Pulse", pulse), ("A PW", pw), ("A Sync", sync), ("A Level", level)):
            if val is not None:
                self[k] = val
        return self

    def osc_b(self, freq=None, fine=None, saw=None, tri=None, pulse=None, pw=None, lo=None, key=None, level=None):
        for k, val in (("B Freq", freq), ("B Fine", fine), ("B Saw", saw), ("B Tri", tri), ("B Pulse", pulse), ("B PW", pw),
                       ("B Lo Freq", lo), ("B Keyboard", key), ("B Level", level)):
            if val is not None:
                self[k] = val
        return self

    def mix(self, noise=None, kind=None, fb=None):
        for k, val in (("Noise", noise), ("Noise Type", kind), ("Feedback", fb)):
            if val is not None:
                self[k] = val
        return self

    def filt(self, cut, res=None, env=None, key=None, vel=None):
        self["Cutoff"] = cut
        for k, val in (("Resonance", res), ("Filter Env", env), ("Key Track", key), ("Filter Vel", vel)):
            if val is not None:
                self[k] = val
        return self

    def fenv(self, a, d, s, r):
        self.set(Flt_Attack=a, Flt_Decay=d, Flt_Sustain=s, Flt_Release=r)
        return self

    def amp(self, a, d, s, r, vel=None):
        self.set(Amp_Attack=a, Amp_Decay=d, Amp_Sustain=s, Amp_Release=r)
        if vel is not None:
            self["Amp Vel"] = vel
        return self

    def lfo(self, shape, rate=None, sync=None, retrig=None):
        self["LFO Shape"] = shape
        for k, val in (("LFO Rate", rate), ("LFO Sync", sync), ("LFO Retrig", retrig)):
            if val is not None:
                self[k] = val
        return self

    def src(self, source, amt, bus):
        """source: FEnv / OscB / LFO; bus: Wheel / Direct."""
        self["%s Amount" % source] = amt
        self["%s Bus" % source] = bus
        return self

    def bus(self, which, dests):
        pre = {"Wheel": "W", "Direct": "D"}[which]
        for d in DESTS:
            self["%s %s" % (pre, d)] = d in dests
        return self

    def at(self, amt, dests, mode=None):
        self["AT Amount"] = amt
        for d in AT_DESTS:
            self["AT %s" % d] = d in dests
        if mode:
            self["AT Mode"] = mode
        return self

    def voice(self, mode=None, voices=None, uni=None, detune=None, glide=None, vintage=None, chord=None, bend=None):
        for k, val in (("Voice Mode", mode), ("Voices", voices), ("Uni Voices", uni), ("Uni Detune", detune),
                       ("Glide", glide), ("Vintage", vintage), ("Chord", chord), ("Bend Range", bend)):
            if val is not None:
                self[k] = val
        return self

    def arp(self, mode="Up", rate="1/16", octaves=1, repeats=1, gate=50, swing=0, hold="Off"):
        self.set(Arp=True, Arp_Mode=mode, Arp_Rate=rate, Arp_Octaves=octaves, Arp_Repeats=repeats, Arp_Gate=gate,
                 Arp_Swing=swing, Arp_Hold=hold)
        return self

    def seq(self, pattern, mode="Retrigger", rate="1/16", gate=60, dest="Notes", depth=100, latch=False, swing=0):
        self.set(Seq=True, Seq_Pattern=pattern, Seq_Mode=mode, Seq_Rate=rate, Seq_Gate=gate, Seq_Dest=dest,
                 Seq_Depth=depth, Seq_Latch=latch, Seq_Swing=swing)
        return self

    def vol(self, db):
        self["Volume"] = db
        return self


PRESETS = []
P = Patch
VIB = dict()   # default: the LFO on the Wheel bus to A/B Freq (vibrato from the mod wheel)

# ================================================================================== BASS (10)
P("BA Rubber").voice("Unison", uni=2, detune=12, glide=60).osc_a(saw=False, pulse=True, pw=30).osc_b(freq=-12, level=80) \
    .filt(180, 35, 50, "1/4").fenv(1, 250, 0, 120).amp(1, 400, 70, 80)
P("BA Four Pole").osc_a(saw=True).osc_b(freq=-12, fine=4, level=70).filt(140, 20, 60, "1/2", 40) \
    .fenv(1, 320, 10, 150).amp(1, 800, 80, 120).voice(vintage=25)
P("BA Sync Grit").voice("Unison", uni=2, detune=6).osc_a(freq=12, sync=True).osc_b(freq=-12, level=50) \
    .filt(900, 25, 35, "1/2").fenv(1, 300, 20, 100).amp(1, 500, 80, 80).src("FEnv", 35, "Direct").bus("Direct", ["A Freq"]) \
    .mix(fb=20)
P("BA Square Sub").osc_a(saw=False, pulse=True, pw=50).osc_b(freq=-12, saw=False, pulse=True, pw=50, level=85) \
    .filt(400, 10, 30, "Full").fenv(1, 200, 30, 120).amp(1, 600, 90, 90)
P("BA Acid Glide").voice("Unison", uni=2, detune=4, glide=45).osc_a(saw=True).osc_b(level=0) \
    .filt(220, 78, 60, "1/2", 50).fenv(1, 180, 0, 80).amp(1, 300, 70, 60).mix(fb=30)
P("BA Growler").voice("Unison", uni=2, detune=8, glide=30).osc_b(freq=-12).mix(fb=65) \
    .filt(500, 30, 40, "1/2").fenv(2, 600, 30, 200).amp(1, 600, 100, 120)
P("BA Wobble").osc_a(saw=False, pulse=True).osc_b(freq=-12, level=70).filt(300, 45, 15, "1/2") \
    .lfo("Triangle", sync="1/8", retrig=True).src("LFO", 60, "Wheel").bus("Wheel", ["Cutoff"]).amp(1, 400, 100, 100)
P("BA Pluck Low").osc_a(saw=True).osc_b(freq=-12, fine=-5, level=70).filt(160, 15, 70, "1/2", 60) \
    .fenv(1, 140, 0, 120).amp(1, 900, 0, 200, vel=60)
P("BA Cross Mod").osc_b(freq=-5, tri=True, saw=False, level=0).src("OscB", 25, "Direct").bus("Direct", ["A Freq"]) \
    .osc_a(saw=True).filt(600, 20, 45, "1/2").fenv(1, 300, 10, 100).amp(1, 500, 80, 100).voice("Unison", uni=2, detune=5)
P("BA Thick Eight").voice("Unison", uni=8, detune=30, glide=20).osc_a(pulse=True).osc_b(freq=-12, level=60) \
    .filt(250, 20, 50, "1/2").fenv(1, 400, 20, 150).amp(1, 700, 90, 150).voice(vintage=40)

# ================================================================================== LEAD (8)
P("LD Sync Sweep").osc_a(sync=True, freq=7).osc_b(level=20).filt(3500, 20, 20).fenv(5, 900, 20, 300) \
    .src("FEnv", 55, "Direct").bus("Direct", ["A Freq"]).amp(1, 400, 90, 250).voice(glide=40)
P("LD Wheel Lead").voice("Unison", uni=3, detune=18, glide=90).osc_b(freq=12).filt(1800, 30, 35).fenv(1, 500, 40, 300) \
    .amp(1, 300, 100, 250).lfo("Triangle", 5.8).src("LFO", 20, "Wheel").at(35, ["Cutoff"])
P("LD Pressure Vib").voice("Unison", uni=2, detune=10, glide=60).osc_a(pulse=True, saw=True, pw=40).osc_b(fine=8) \
    .filt(2500, 25, 20).amp(10, 300, 100, 300).lfo("Sine", 5.5).src("LFO", 25, "Direct").bus("Direct", ["A Freq", "B Freq"]) \
    .at(70, ["LFO Amt", "Cutoff"])
P("LD Solo Square").voice("Unison", uni=2, detune=6, glide=70).osc_a(saw=False, pulse=True, pw=45).osc_b(saw=False, pulse=True, pw=20, fine=5) \
    .filt(3000, 15, 15).amp(3, 300, 100, 200).at(40, ["Cutoff", "Amp"])
P("LD Screamer").voice("Unison", uni=4, detune=20, glide=50).osc_a(sync=True, freq=12).mix(fb=45).filt(2200, 40, 25) \
    .fenv(1, 700, 30, 300).src("FEnv", 30, "Direct").bus("Direct", ["A Freq"]).amp(1, 300, 100, 200).at(50, ["A Freq"])
P("LD Fifths").voice("Unison", uni=2, detune=8, glide=40).osc_b(freq=7, fine=3).filt(2000, 20, 30).fenv(1, 500, 50, 300) \
    .amp(5, 300, 100, 300)
P("LD Thin Pulse").osc_a(saw=False, pulse=True, pw=12).osc_b(level=0).voice("Unison", uni=2, detune=5, glide=30) \
    .filt(4000, 10, 10).amp(2, 300, 100, 250).lfo("Triangle", 0.6).src("LFO", 40, "Direct").bus("Direct", ["A PW"])
P("LD Bender").voice("Unison", uni=3, detune=14, bend=12).osc_b(freq=-12, fine=5).filt(2400, 35, 30).fenv(1, 600, 40, 300) \
    .amp(1, 300, 100, 300).at(45, ["A Freq", "B Freq"])

# ================================================================================== PAD (8)
P("PD Silk").osc_a(saw=False, pulse=True, pw=35).osc_b(saw=False, pulse=True, pw=60, fine=-6).filt(1400, 10, 25) \
    .fenv(1500, 3000, 50, 2500).amp(900, 1500, 100, 2500, vel=20).lfo("Triangle", 0.4) \
    .src("LFO", 45, "Direct").bus("Direct", ["A PW", "B PW"]).bus("Wheel", []).voice(vintage=40)
P("PD Warm Saw").osc_b(fine=9).filt(1100, 8, 20).fenv(1200, 2500, 60, 2000).amp(700, 1500, 100, 2000, vel=15) \
    .voice(vintage=55, voices=8)
P("PD Breathing").osc_a(pulse=True).osc_b(fine=-7).mix(noise=12, kind="Pink").filt(700, 30, 15).lfo("Sine", 0.15) \
    .src("LFO", 50, "Direct").bus("Direct", ["Cutoff"]).bus("Wheel", []).amp(1500, 2000, 100, 3000, vel=10).voice(voices=8)
P("PD Glass").osc_a(saw=False, pulse=True, pw=20).osc_b(freq=12, tri=True, saw=False, fine=4, level=50).filt(3500, 40, 10) \
    .amp(400, 2000, 80, 2500, vel=25).at(40, ["Cutoff"]).voice(vintage=20)
P("PD Press Bloom").osc_b(fine=8).filt(500, 25, 10).amp(600, 1000, 100, 2000).at(80, ["Cutoff", "Amp"]).voice(voices=8)
P("PD Dark Drift").osc_b(freq=-12, fine=6).filt(450, 20, 25).fenv(3000, 4000, 40, 3000).amp(2000, 2000, 100, 4000) \
    .voice(vintage=85, voices=8)
P("PD Chord Fifths").voice(chord="Oct+5th", voices=8, vintage=40).osc_b(fine=5).filt(900, 10, 25) \
    .fenv(800, 2500, 40, 2000).amp(500, 1500, 100, 2000)
P("PD Wide Unison").voice("Unison", uni=8, detune=35, vintage=50).osc_a(pulse=True).filt(1600, 10, 20) \
    .fenv(1000, 2000, 60, 2000).amp(600, 1000, 100, 2000)

# ================================================================================== KEYS / PLUCK (8)
P("KY Poly Pluck").osc_b(fine=5).filt(300, 25, 65, vel=60).fenv(1, 220, 0, 250).amp(1, 700, 0, 400)
P("KY Clav Pulse").osc_a(saw=False, pulse=True, pw=20).osc_b(level=0).filt(900, 20, 50, "Full", 70).fenv(1, 250, 0, 120) \
    .amp(1, 800, 0, 150, vel=70)
P("KY Electric").osc_a(saw=False, pulse=True, pw=45).osc_b(freq=12, tri=True, saw=False, level=40).filt(1500, 10, 30, vel=50) \
    .fenv(1, 800, 20, 400).amp(1, 2000, 30, 500, vel=60).lfo("Sine", 4.5).src("LFO", 15, "Wheel").bus("Wheel", ["Amp"])
P("KY Hollow Organ").osc_a(saw=False, pulse=True, pw=50).osc_b(freq=12, saw=False, pulse=True, pw=50, level=50) \
    .filt(3000, 0, 0).amp(5, 100, 100, 80).lfo("Sine", 6.2).src("LFO", 10, "Wheel")
P("PL Cross Bell").osc_b(saw=False, tri=True, freq=19, level=0).src("OscB", 40, "Direct").bus("Direct", ["A Freq"]) \
    .filt(5000, 0, 30).fenv(1, 1800, 0, 1500).amp(1, 2600, 0, 1800, vel=70)
P("PL Mallet").osc_a(saw=False, pulse=True, pw=50).osc_b(freq=24, tri=True, saw=False, level=30).filt(800, 30, 60, "Full", 70) \
    .fenv(1, 180, 0, 200).amp(1, 600, 0, 400, vel=70)
P("PL Harp Saw").osc_b(fine=4).filt(600, 15, 55, "1/2", 50).fenv(1, 600, 0, 900).amp(1, 1500, 0, 1200, vel=50) \
    .voice(voices=8, vintage=30)
P("PL Minor Stab").voice(chord="Min7", voices=8).osc_b(fine=8).filt(900, 15, 45).fenv(1, 300, 10, 200).amp(1, 450, 0, 300)

# ================================================================================== BRASS / STRINGS (6)
P("BR Four Brass").osc_b(fine=7).filt(600, 10, 55).fenv(60, 700, 45, 300).amp(25, 600, 85, 300).voice(vintage=30)
P("BR Soft Horns").osc_a(pulse=True, pw=40).osc_b(fine=-5).filt(500, 5, 45, vel=50).fenv(150, 900, 50, 400) \
    .amp(90, 600, 90, 400, vel=40).voice(vintage=35)
P("BR Stab Section").osc_b(fine=10).filt(700, 15, 60, vel=60).fenv(5, 350, 25, 200).amp(5, 400, 70, 250).voice(chord="Major", voices=8)
P("ST Old Strings").osc_b(fine=12).filt(2200, 5, 10).amp(400, 1000, 100, 1200, vel=25).voice(vintage=75) \
    .lfo("Triangle", 5.5).src("LFO", 8, "Direct").bus("Direct", ["A Freq"]).bus("Wheel", [])
P("ST Pulse Ensmbl").osc_a(saw=False, pulse=True, pw=30).osc_b(saw=False, pulse=True, pw=70, fine=9).filt(1800, 8, 10) \
    .amp(500, 1000, 100, 1500).lfo("Sine", 0.7).src("LFO", 35, "Direct").bus("Direct", ["A PW", "B PW"]).bus("Wheel", []) \
    .voice(voices=8, vintage=45)
P("ST Swell").osc_b(fine=6).filt(400, 15, 50).fenv(1800, 2000, 70, 1500).amp(1500, 1000, 100, 1500).at(50, ["Cutoff"]) \
    .voice(voices=8, vintage=50)

# ================================================================================== ARP (6)
P("AR Acid Steps").arp("Up-Down", "1/16", 2, gate=60).osc_b(level=0).filt(280, 75, 55).fenv(1, 180, 0, 80) \
    .amp(1, 300, 40, 60).mix(fb=25).at(50, ["Cutoff"])
P("AR Crystal").arp("Up", "1/16", 3, gate=40).osc_a(saw=False, pulse=True, pw=25).osc_b(freq=12, tri=True, saw=False, level=40) \
    .filt(2500, 20, 30).fenv(1, 200, 10, 200).amp(1, 400, 30, 300)
P("AR Random Pulse").arp("Random", "1/16", 2, gate=35).osc_a(pulse=True, saw=False, pw=40).filt(1200, 40, 40, "1/2") \
    .fenv(1, 160, 0, 100).amp(1, 250, 30, 150).lfo("S&H", sync="1/16").src("LFO", 30, "Direct").bus("Direct", ["Cutoff"]).bus("Wheel", [])
P("AR Repeat Bass").arp("Played", "1/16", 1, repeats=2, gate=55).voice("Unison", uni=2, detune=6).osc_b(freq=-12) \
    .filt(350, 40, 50).fenv(1, 200, 0, 100).amp(1, 300, 50, 80)
P("AR Triplet Bells").arp("Up", "1/8T", 2, gate=50).osc_b(saw=False, tri=True, freq=12, level=0).src("OscB", 30, "Direct") \
    .bus("Direct", ["A Freq"]).filt(4000, 0, 20).amp(1, 900, 0, 600)
P("AR Latch Chords").arp("Chord", "1/8", 1, gate=30, hold="Relatch").filt(800, 25, 50).fenv(1, 250, 0, 200) \
    .amp(1, 300, 20, 200).voice(voices=8)

# ================================================================================== SEQUENCE (8)
P("SQ Acid Line").seq("Acid Line", gate=55).voice("Unison", uni=2, detune=4).osc_b(level=0).filt(260, 78, 60, "1/2") \
    .fenv(1, 170, 0, 80).amp(1, 300, 60, 60).mix(fb=30).at(50, ["Cutoff"])
P("SQ Octave Bass").seq("Octave Bass", gate=50).osc_b(freq=-12, fine=4, level=60).filt(300, 30, 45, "1/2") \
    .fenv(1, 200, 0, 100).amp(1, 300, 60, 80)
P("SQ Minor Arp").seq("Minor Arp", gate=40, latch=True).osc_a(pulse=True, saw=False, pw=35).filt(1500, 25, 35) \
    .fenv(1, 200, 10, 200).amp(1, 300, 30, 300)
P("SQ Chord Pulse").seq("Chord Pulse", "Continue", gate=70, swing=20).voice(voices=8).osc_b(fine=7).filt(900, 15, 40) \
    .fenv(1, 300, 20, 200).amp(1, 300, 60, 150)
P("SQ Berlin").seq("Berlin", gate=45).osc_b(fine=6).filt(500, 45, 50, "1/2").fenv(1, 220, 0, 150).amp(1, 300, 40, 150) \
    .lfo("Triangle", 0.07).src("LFO", 35, "Direct").bus("Direct", ["Cutoff"]).bus("Wheel", [])
P("SQ Offbeat Stab").seq("Offbeat", rate="1/8", gate=40).voice(chord="Min7", voices=8).filt(1100, 20, 45) \
    .fenv(1, 250, 0, 150).amp(1, 300, 20, 150)
P("SQ Filter Steps").seq("Berlin", dest="Cutoff", depth=100, latch=True).osc_a(pulse=True).filt(400, 55, 10) \
    .amp(5, 300, 100, 300)
P("SQ Rise Shot").seq("Rise", "One Shot", rate="1/32", gate=80).osc_a(sync=True, freq=5).filt(2500, 20, 20) \
    .amp(1, 200, 90, 200)

# ================================================================================== FX (6)
P("FX Noise Sweep").osc_a(level=0).osc_b(level=0).mix(noise=100, kind="Pink").filt(200, 80, 70, "Full") \
    .fenv(2500, 3000, 0, 2000).amp(50, 1000, 100, 2000)
P("FX LoFreq Wobble").osc_b(lo=True, key=False, saw=False, tri=True, level=0).src("OscB", 55, "Direct").bus("Direct", ["Cutoff"]) \
    .osc_a(pulse=True).filt(600, 45, 10).amp(1, 400, 100, 300)
P("FX Laser Drop").osc_a(sync=True, freq=12).filt(5000, 30, 0).fenv(1, 400, 0, 300).src("FEnv", 80, "Direct") \
    .bus("Direct", ["A Freq", "B Freq"]).amp(1, 500, 0, 300)
P("FX Feedback Howl").mix(fb=100).filt(1200, 70, 20).lfo("Smooth Rnd", 0.8).src("LFO", 40, "Direct").bus("Direct", ["Cutoff"]) \
    .bus("Wheel", []).amp(400, 1000, 100, 1500)
P("FX Ring Clang").osc_b(freq=17, fine=13, saw=False, pulse=True, level=0).src("OscB", 60, "Direct").bus("Direct", ["Amp", "A Freq"]) \
    .filt(6000, 10, 0).amp(1, 1500, 0, 1200, vel=60)
P("FX Sample Hold").lfo("S&H", sync="1/16").src("LFO", 70, "Direct").bus("Direct", ["Cutoff", "A Freq"]).bus("Wheel", []) \
    .filt(900, 60, 0).osc_a(pulse=True).amp(5, 300, 100, 500)

# ================================================================================== PERCUSSION (4)
P("PC Analog Kick").osc_a(saw=False, pulse=False, level=0).osc_b(saw=False, tri=True, freq=-24, level=100) \
    .filt(20000, 0, 0).fenv(1, 120, 0, 100).src("FEnv", 70, "Direct").bus("Direct", ["B Freq"]).amp(1, 350, 0, 200, vel=50)
P("PC Noise Snare").osc_a(level=0).osc_b(tri=True, saw=False, freq=0, level=40).mix(noise=90, kind="White") \
    .filt(4000, 20, 30).fenv(1, 150, 0, 120).amp(1, 220, 0, 160, vel=60)
P("PC Hat Tick").osc_a(level=0).osc_b(level=0).mix(noise=100, kind="Violet").filt(9000, 40, 0, "Off").amp(1, 70, 0, 60, vel=70)
P("PC Tom Zap").osc_b(saw=False, tri=True, level=100).osc_a(level=0).filt(20000, 0, 0).fenv(1, 250, 0, 200) \
    .src("FEnv", 45, "Direct").bus("Direct", ["B Freq"]).amp(1, 500, 0, 300)

# ================================================================================== MORE (0.3.1: 40 programs)
# Note: the sources on one bus share its destination switches. A program that sends two sources to
# different destinations puts them on different buses.

# --- bass (6)
P("BA Round Tri").osc_a(level=0).osc_b(freq=-12, saw=False, tri=True, level=100).filt(900, 0, 10, "1/2") \
    .amp(1, 600, 90, 120).voice("Unison", uni=2, detune=3, glide=40)
P("BA Reese").voice("Unison", uni=4, detune=25, vintage=30).osc_b(fine=15).filt(600, 10, 15, "1/2") \
    .fenv(5, 800, 60, 300).amp(1, 400, 100, 150)
P("BA Velo Funk").osc_a(saw=False, pulse=True, pw=35).osc_b(freq=-12, level=50).filt(250, 30, 70, "1/2", 80) \
    .fenv(1, 180, 0, 100).amp(1, 400, 60, 80, vel=60)
P("BA Step Tapper").seq("Octave Bass", "Step", gate=70).osc_b(freq=-12, fine=3, level=70).filt(350, 35, 45, "1/2") \
    .fenv(1, 220, 0, 120).amp(1, 350, 60, 100)
P("BA Sync Press").voice("Unison", uni=2, detune=5).osc_a(sync=True, freq=5).osc_b(freq=-12, level=40) \
    .filt(1400, 20, 25, "1/2").fenv(1, 400, 30, 150).amp(1, 500, 90, 100).at(60, ["A Freq"])
P("BA Noise Punch").osc_b(freq=-12, level=70).mix(noise=30, kind="White").filt(200, 40, 60, "1/2", 50) \
    .fenv(1, 120, 0, 80).amp(1, 350, 50, 80, vel=50)

# --- lead (6)
P("LD Saw Glide").voice("Unison", uni=3, detune=12, glide=120).osc_b(fine=-6).filt(2600, 25, 25) \
    .fenv(1, 600, 50, 300).amp(2, 300, 100, 250).at(40, ["Cutoff"])
P("LD Tri Flute").osc_a(level=0).osc_b(saw=False, tri=True, level=100).mix(noise=8, kind="Pink").filt(3000, 5, 0) \
    .amp(40, 300, 100, 200).voice("Unison", uni=2, detune=4, glide=50).lfo("Sine", 5.0) \
    .src("LFO", 15, "Direct").bus("Direct", ["A Freq", "B Freq"]).bus("Wheel", []).at(50, ["LFO Amt", "Cutoff"])
P("LD Sync Scream").voice("Unison", uni=2, detune=8, glide=40).osc_a(sync=True, freq=12).osc_b(level=15) \
    .mix(fb=30).filt(3000, 30, 20).fenv(1, 900, 30, 300).src("FEnv", 45, "Direct").bus("Direct", ["A Freq"]) \
    .amp(1, 300, 100, 250)
P("LD Octave Lead").voice(chord="Octave", voices=8, glide=30).osc_b(fine=6).filt(2200, 20, 30) \
    .fenv(1, 500, 40, 250).amp(2, 300, 100, 250)
P("LD Square Glide").voice("Unison", uni=2, detune=6, glide=80).osc_a(saw=False, pulse=True, pw=50) \
    .osc_b(freq=12, saw=False, pulse=True, pw=50, level=40).filt(2800, 15, 15).amp(3, 300, 100, 200)
P("LD Wah Press").voice("Unison", uni=2, detune=7).osc_a(pulse=True, pw=30).filt(300, 60, 10) \
    .amp(5, 300, 100, 250).at(90, ["Cutoff"])

# --- pad (6)
P("PD Slow Sweep").osc_b(fine=7).filt(300, 25, 50).fenv(4000, 5000, 30, 4000).amp(2000, 2000, 100, 4000) \
    .voice(voices=8, vintage=45)
P("PD Pink Air").osc_b(fine=-8).mix(noise=25, kind="Pink").filt(900, 30, 20).lfo("Smooth Rnd", 0.3) \
    .src("LFO", 40, "Direct").bus("Direct", ["Cutoff"]).bus("Wheel", []).amp(1200, 1500, 100, 3000).voice(voices=8)
P("PD Pulse Choir").osc_a(saw=False, pulse=True, pw=15).osc_b(saw=False, pulse=True, pw=85, fine=6).filt(1300, 15, 15) \
    .lfo("Triangle", 0.25).src("LFO", 45, "Direct").bus("Direct", ["A PW", "B PW"]).bus("Wheel", []) \
    .amp(800, 1500, 100, 2500).voice(voices=8, vintage=40)
P("PD Fifth Drone").voice(chord="Fifth", voices=8, vintage=70).osc_b(freq=-12, fine=4).filt(700, 20, 20) \
    .fenv(2000, 3000, 50, 3000).amp(1500, 2000, 100, 3500)
P("PD Shimmer").osc_a(saw=False, pulse=True, pw=30).osc_b(freq=12, saw=False, tri=True, level=60).filt(4000, 20, 10) \
    .lfo("Sine", 6.0).src("LFO", 30, "Direct").bus("Direct", ["Amp"]).bus("Wheel", []).amp(600, 1500, 100, 2500) \
    .voice(voices=8, vintage=30)
P("PD Dark Unison").voice("Unison", uni=8, detune=20, vintage=50).osc_b(freq=-12).filt(350, 15, 25) \
    .fenv(1500, 2000, 50, 2000).amp(1500, 1500, 100, 2500)

# --- keys and plucks (6)
P("KY Soft Poly").osc_b(fine=4).filt(800, 5, 35, "1/2", 60).fenv(1, 900, 20, 500).amp(1, 1800, 40, 500, vel=50) \
    .voice(voices=8, vintage=25)
P("KY Wurly Pulse").osc_a(saw=False, pulse=True, pw=30).osc_b(freq=12, saw=False, tri=True, level=30) \
    .filt(1200, 10, 30, "1/2", 50).fenv(1, 600, 20, 300).amp(1, 1500, 30, 400, vel=60).lfo("Sine", 5.5) \
    .src("LFO", 25, "Wheel").bus("Wheel", ["Amp"])
P("KY Major Stab").voice(chord="Major", voices=8).osc_b(fine=7).filt(1000, 15, 50, vel=50).fenv(1, 280, 10, 200) \
    .amp(1, 400, 0, 250)
P("PL Pizzicato").osc_b(fine=3).filt(500, 10, 70, "Full", 60).fenv(1, 120, 0, 150).amp(1, 300, 0, 200, vel=60) \
    .voice(voices=8)
P("PL Koto Pulse").osc_a(saw=False, pulse=True, pw=15).osc_b(level=0).filt(1500, 30, 40, "1/2").fenv(1, 400, 0, 400) \
    .src("FEnv", 10, "Direct").bus("Direct", ["A Freq"]).amp(1, 1200, 0, 800, vel=60)
P("PL Sync Pluck").osc_a(sync=True, freq=12).osc_b(level=20).filt(4000, 10, 10).fenv(1, 350, 0, 300) \
    .src("FEnv", 40, "Direct").bus("Direct", ["A Freq"]).amp(1, 500, 0, 400, vel=50)

# --- brass and strings (4)
P("BR Bright Horns").osc_b(fine=9).filt(900, 15, 60, vel=50).fenv(80, 500, 60, 300).amp(40, 500, 90, 300) \
    .voice(vintage=35)
P("BR Brass Swell").osc_b(fine=-7).filt(450, 10, 40).fenv(600, 1200, 60, 500).amp(400, 800, 100, 500) \
    .at(55, ["Cutoff"]).voice(vintage=40)
P("ST Slow Strings").osc_b(fine=11).filt(2500, 0, 10).amp(700, 1000, 100, 1800, vel=20).lfo("Triangle", 5.0) \
    .src("LFO", 6, "Direct").bus("Direct", ["A Freq"]).bus("Wheel", []).voice(voices=8, vintage=70)
P("ST Chamber Pulse").osc_a(saw=False, pulse=True, pw=40).osc_b(fine=8).filt(1600, 5, 15).amp(300, 800, 100, 1000) \
    .lfo("Sine", 0.5).src("LFO", 25, "Direct").bus("Direct", ["A PW"]).bus("Wheel", []).voice(voices=8, vintage=50)

# --- arpeggios (4)
P("AR Up Saw 8ths").arp("Up", "1/8", 2, gate=45).osc_b(fine=5).filt(900, 25, 45).fenv(1, 250, 0, 200) \
    .amp(1, 400, 20, 250)
P("AR Down Triplet").arp("Down", "1/16T", 2, gate=40).osc_a(saw=False, pulse=True, pw=30).filt(1800, 30, 30) \
    .fenv(1, 180, 0, 150).amp(1, 300, 20, 200)
P("AR Random Bells").arp("Random", "1/16", 3, repeats=2, gate=35).osc_b(saw=False, tri=True, freq=19, level=0) \
    .src("OscB", 30, "Direct").bus("Direct", ["A Freq"]).filt(5000, 0, 0).amp(1, 700, 0, 500)
P("AR Latch Pad").arp("Up-Down", "1/16", 2, gate=70, hold="Latch").osc_b(fine=7).filt(1200, 20, 20) \
    .fenv(200, 800, 50, 800).amp(30, 500, 80, 800).voice(voices=8)

# --- sequences (5)
P("SQ Stab Riff").seq("Stab Riff", gate=45).voice(voices=8).osc_b(fine=6).filt(1100, 20, 45).fenv(1, 220, 0, 150) \
    .amp(1, 300, 30, 150)
P("SQ Rise Lead").seq("Rise", "Continue", gate=80).voice("Unison", uni=2, detune=8).osc_a(sync=True, freq=7) \
    .filt(2500, 20, 20).amp(2, 300, 100, 200)
P("SQ LFO Steps").seq("Berlin", dest="LFO Rate", depth=60, latch=True).lfo("Square", 4.0).src("LFO", 50, "Direct") \
    .bus("Direct", ["Cutoff"]).bus("Wheel", []).osc_a(pulse=True).filt(700, 45, 0).amp(5, 300, 100, 300)
P("SQ PW Steps").seq("Minor Arp", dest="A PW", depth=100, latch=True).osc_a(saw=False, pulse=True, pw=50) \
    .osc_b(fine=7, level=40).filt(2000, 15, 0).amp(5, 300, 100, 300)
P("SQ Feedback Hit").seq("Offbeat", rate="1/8", dest="Feedback", depth=100, latch=True).osc_b(freq=-12) \
    .filt(600, 30, 10).amp(5, 300, 100, 300).voice("Unison", uni=2, detune=6)

# --- effects and percussion (3)
P("FX Wind").osc_a(level=0).osc_b(level=0).mix(noise=100, kind="Pink").filt(600, 70, 0, "Off").lfo("Smooth Rnd", 0.2) \
    .src("LFO", 60, "Direct").bus("Direct", ["Cutoff"]).bus("Wheel", []).amp(1500, 1000, 100, 2500)
P("FX Bubbles").osc_b(saw=False, tri=True).filt(800, 85, 0).lfo("S&H", sync="1/16").src("LFO", 60, "Direct") \
    .bus("Direct", ["Cutoff"]).bus("Wheel", []).amp(5, 300, 100, 400)
P("PC Cowbell").osc_a(saw=False, pulse=True, pw=50).osc_b(freq=7, fine=-20, saw=False, pulse=True, pw=50, level=80) \
    .filt(2500, 30, 0, "Full").amp(1, 250, 0, 200, vel=50).voice(vintage=0)

# ================================================================================== INIT
P("Init").voice(vintage=0).filt(20000, 0, 0).amp(1, 300, 100, 100).src("LFO", 0, "Wheel")

assert len({p.name for p in PRESETS}) == len(PRESETS), "duplicate names"


def main():
    levels = {}
    lp = os.path.join(ROOT, "build", "levels.json")
    if os.path.isfile(lp) and "--no-levels" not in sys.argv:
        levels = json.load(open(lp))
    out = ["// Generated by tools/make_presets.py - do not edit by hand.",
           "// %d programs: (parameter name, plain value) on top of the defaults." % len(PRESETS),
           "#pragma once", "",
           "struct PresetValue { const char* name; float value; };",
           "struct PresetDef { const char* name; int count; const PresetValue* values; };", ""]
    changed = 0
    old = {}
    gen = os.path.join(ROOT, "src", "presets_gen.h")
    if os.path.isfile(gen):   # keep the previous levelled volumes when no new levels are given
        import re
        cur = None
        for line in open(gen):
            m = re.match(r"static const PresetValue kP(\d+)", line)
            if m:
                cur = int(m.group(1))
            m = re.match(r'\s+\{ "Volume", (-?[\d.]+)f \},', line)
            if m and cur is not None and cur < len(PRESETS):
                old[cur] = float(m.group(1))
    for i, p in enumerate(PRESETS):
        vals = {k: plain(k, v) for k, v in p.v.items()}
        vol = vals.get("Volume", old.get(i, 0.0))
        lv = levels.get(p.name)
        if lv and "Volume" not in p.v:
            # loudest 300 ms of the test chord at -17 dB RMS, 3 dB of peak headroom; percussion by peak
            gain = -17.0 - lv["loud"]
            if p.name.startswith("PC "):
                gain = -6.0 - lv["peak"]
            gain = min(gain, -3.0 - lv["peak"])
            new = max(-30.0, min(6.0, round(lv["vol"] + gain, 1)))
            if new >= 6.0:
                print("  %s: at +6 dB Volume, still %.1f dB short" % (p.name, lv["vol"] + gain - 6.0))
            if abs(new - vol) > 0.05:
                changed += 1
            vol = new
        vals["Volume"] = vol
        out.append("static const PresetValue kP%03d[] = {" % i)
        for k, v in vals.items():
            out.append('    { "%s", %sf },' % (k, repr(float(v))))
        out.append("};")
    out.append("")
    out.append("static const PresetDef kPresets[] = {")
    for i, p in enumerate(PRESETS):
        out.append('    { "%s", %d, kP%03d },' % (p.name, len(p.v) + (0 if "Volume" in p.v else 1), i))
    out.append("};")
    out.append("static constexpr int kNumPresets = %d;" % len(PRESETS))
    open(gen, "w").write("\n".join(out) + "\n")
    print("wrote src/presets_gen.h: %d programs%s" % (len(PRESETS), ", %d volumes levelled" % changed if levels else ""))


if __name__ == "__main__":
    main()
