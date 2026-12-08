// Form-4 - a four-voice analogue-style polysynth for the MPC, by Stephane Schmitz.
//
// This file: parameters, MIDI, voice allocation (poly / unison / chord), arpeggiator, programs.
// The sound engine and its signal flow are in engine.h, parameter indices in params.h, the plan
// in DESIGN.md.
//
// Signal flow per voice:
//   Osc A (saw + pulse, hard sync to B) ┐
//   Osc B (saw + tri + pulse, Lo Freq)  ├─► mixer ─► + feedback (driven) ─► 4-pole ladder ─► VCA
//   Noise (white / pink / violet)       ┘
//   Filter Env → cutoff, Amp Env → VCA, one LFO per voice.
//   Modulation section: Filter Env, Osc B and LFO each go to the Wheel bus (scaled by the mod
//   wheel) or the Direct bus; each bus switches on any of A Freq, B Freq, A PW, B PW, Cutoff, Amp,
//   LFO Rate, LFO Amt. Aftertouch (poly from the MPC pads) has its own six switches.
//
// Phase 1 (0.1.0): the whole voice, modulation section, unison, chord, vintage, arpeggiator.
// Phase 2 (0.2.0): 64-step sequencer (seq.h): recording, ties, rests, glide steps, 4 play modes,
//                  note or modulation destination, 8 built-in patterns, saved in the project.
// Phase 3 (0.3.0): programs from tools/make_presets.py (src/presets_gen.h), skin from tools/make_skin.py.

#include "mpc_plugin.h"
#include "dsp/math.h"
#include "dsp/smoother.h"

#include "params.h"
#include "engine.h"
#include "arp.h"
#include "seq.h"
#include "presets_gen.h"

#include <atomic>

#include <cmath>
#include <cstring>
#include <string>
#include <vector>

using namespace form4;

class Form4 : public mpc::Plugin
{
public:
    Form4() : mpc::Plugin(makeInfo())
    {
        const std::vector<std::string> buses = { "Wheel", "Direct" };

        // ------------------------------------------------------------ global (never reorder)
        addParam(mpc::floatParam ("vol",      "Volume",     -60.0f, 6.0f, 0.0f, "dB", 1));
        addParam(mpc::intParam   ("voices",   "Voices",     1, kMaxVoices, 4));
        addParam(mpc::choiceParam("vmode",    "Voice Mode", { "Poly", "Unison" }, kPoly));
        addParam(mpc::intParam   ("univ",     "Uni Voices", 2, kMaxVoices, 4));
        addParam(mpc::floatParam ("unidet",   "Uni Detune", 0.0f, 100.0f, 25.0f, "%", 0));
        addParam(mpc::choiceParam("chord",    "Chord",      chordNames(), 0));
        addParam(mpc::floatParam ("glide",    "Glide",      0.0f, 5000.0f, 0.0f, "ms", 0, 0.3f));
        addParam(mpc::intParam   ("bend",     "Bend Range", 1, 12, 2, "st"));
        addParam(mpc::floatParam ("vintage",  "Vintage",    0.0f, 100.0f, 20.0f, "%", 0));
        addParam(mpc::choiceParam("atmode",   "AT Mode",    { "Off", "Channel", "Poly" }, kAtPoly));

        // ------------------------------------------------------------ oscillator A
        addParam(mpc::intParam   ("afreq",    "A Freq",     -24, 24, 0, "st"));
        addParam(mpc::boolParam  ("asaw",     "A Saw",      true));
        addParam(mpc::boolParam  ("apulse",   "A Pulse",    false));
        addParam(mpc::floatParam ("apw",      "A PW",       5.0f, 95.0f, 50.0f, "%", 0));
        addParam(mpc::boolParam  ("async",    "A Sync",     false));
        addParam(mpc::floatParam ("alevel",   "A Level",    0.0f, 100.0f, 80.0f, "%", 0));

        // ------------------------------------------------------------ oscillator B
        addParam(mpc::intParam   ("bfreq",    "B Freq",     -24, 24, 0, "st"));
        addParam(mpc::floatParam ("bfine",    "B Fine",     -50.0f, 50.0f, 0.0f, "ct", 0));
        addParam(mpc::boolParam  ("bsaw",     "B Saw",      true));
        addParam(mpc::boolParam  ("btri",     "B Tri",      false));
        addParam(mpc::boolParam  ("bpulse",   "B Pulse",    false));
        addParam(mpc::floatParam ("bpw",      "B PW",       5.0f, 95.0f, 50.0f, "%", 0));
        addParam(mpc::boolParam  ("blo",      "B Lo Freq",  false));
        addParam(mpc::boolParam  ("bkey",     "B Keyboard", true));
        addParam(mpc::floatParam ("blevel",   "B Level",    0.0f, 100.0f, 60.0f, "%", 0));

        // ------------------------------------------------------------ mixer
        addParam(mpc::floatParam ("noise",    "Noise",      0.0f, 100.0f, 0.0f, "%", 0));
        addParam(mpc::choiceParam("ntype",    "Noise Type", { "White", "Pink", "Violet" }, kWhite));
        addParam(mpc::floatParam ("fdbk",     "Feedback",   0.0f, 100.0f, 0.0f, "%", 0));

        // ------------------------------------------------------------ filter
        addParam(mpc::logParam   ("cutoff",   "Cutoff",     20.0f, 20000.0f, 1500.0f, "Hz", 0));
        addParam(mpc::floatParam ("reso",     "Resonance",  0.0f, 100.0f, 15.0f, "%", 0));
        addParam(mpc::floatParam ("fenv",     "Filter Env", -100.0f, 100.0f, 40.0f, "%", 0));
        addParam(mpc::choiceParam("fkey",     "Key Track",  { "Off", "1/4", "1/2", "Full" }, 2));
        addParam(mpc::floatParam ("fvel",     "Filter Vel", 0.0f, 100.0f, 30.0f, "%", 0));

        // ------------------------------------------------------------ envelopes
        addEnv("f", "Flt", 2.0f, 400.0f, 30.0f, 300.0f);
        addEnv("a", "Amp", 2.0f, 300.0f, 80.0f, 250.0f);
        addParam(mpc::floatParam ("ampvel",   "Amp Vel",    0.0f, 100.0f, 50.0f, "%", 0));

        // ------------------------------------------------------------ LFO
        addParam(mpc::choiceParam("lshape",   "LFO Shape",  lfoShapeNames(), lTri));
        addParam(mpc::logParam   ("lrate",    "LFO Rate",   0.05f, 50.0f, 5.0f, "Hz", 2));
        addParam(mpc::choiceParam("lsync",    "LFO Sync",   syncNames(), 0));
        addParam(mpc::boolParam  ("ltrig",    "LFO Retrig", false));

        // ------------------------------------------------------------ modulation section
        addParam(mpc::floatParam ("mfamt",    "FEnv Amount", -100.0f, 100.0f, 0.0f, "%", 0));
        addParam(mpc::choiceParam("mfbus",    "FEnv Bus",   buses, kBusDirect));
        addParam(mpc::floatParam ("mbamt",    "OscB Amount", -100.0f, 100.0f, 0.0f, "%", 0));
        addParam(mpc::choiceParam("mbbus",    "OscB Bus",   buses, kBusDirect));
        addParam(mpc::floatParam ("mlamt",    "LFO Amount", -100.0f, 100.0f, 30.0f, "%", 0));
        addParam(mpc::choiceParam("mlbus",    "LFO Bus",    buses, kBusWheel));
        addParam(mpc::floatParam ("matamt",   "AT Amount",  -100.0f, 100.0f, 0.0f, "%", 0));
        const char* dstIds[kNumDst] = { "af", "bf", "apw", "bpw", "cut", "amp", "lrate", "lamt" };
        for (int d = 0; d < kNumDst; ++d)
            addParam(mpc::boolParam((std::string("w") + dstIds[d]).c_str(), ("W " + dstShortNames()[(size_t)d]).c_str(),
                                    d == dAFreq || d == dBFreq));   // the wheel does vibrato by default
        for (int d = 0; d < kNumDst; ++d)
            addParam(mpc::boolParam((std::string("d") + dstIds[d]).c_str(), ("D " + dstShortNames()[(size_t)d]).c_str(), false));
        for (int i = 0; i < 6; ++i)
            addParam(mpc::boolParam((std::string("at") + dstIds[kAtDstMap[i]]).c_str(),
                                    ("AT " + dstShortNames()[(size_t)kAtDstMap[i]]).c_str(), false));

        // ------------------------------------------------------------ arpeggiator
        addParam(mpc::boolParam  ("arpon",    "Arp",        false));
        addParam(mpc::choiceParam("arpmode",  "Arp Mode",   arpModeNames(), apUp));
        addParam(mpc::choiceParam("arprate",  "Arp Rate",   arpRateNames(), 4));
        addParam(mpc::intParam   ("arpoct",   "Arp Octaves", 1, 3, 1));
        addParam(mpc::intParam   ("arprep",   "Arp Repeats", 1, 4, 1));
        addParam(mpc::floatParam ("arpgate",  "Arp Gate",   5.0f, 100.0f, 50.0f, "%", 0));
        addParam(mpc::floatParam ("arpswing", "Arp Swing",  0.0f, 75.0f, 0.0f, "%", 0));
        addParam(mpc::choiceParam("arphold",  "Arp Hold",   { "Off", "Latch", "Relatch" }, ahOff));

        // ------------------------------------------------------------ phase 2: step sequencer
        addParam(mpc::boolParam  ("seqon",    "Seq",        false));
        addParam(mpc::choiceParam("seqpat",   "Seq Pattern", seqPatternNames(), 0));
        addParam(mpc::choiceParam("seqmode",  "Seq Mode",   seqModeNames(), smRetrigger));
        addParam(mpc::choiceParam("seqrate",  "Seq Rate",   arpRateNames(), 4));
        addParam(mpc::floatParam ("seqgate",  "Seq Gate",   5.0f, 100.0f, 60.0f, "%", 0));
        addParam(mpc::boolParam  ("seqlatch", "Seq Latch",  false));
        addParam(mpc::choiceParam("seqdest",  "Seq Dest",   seqDestNames(), sdNotes));
        addParam(mpc::floatParam ("seqdepth", "Seq Depth",  -100.0f, 100.0f, 100.0f, "%", 0));
        addParam(mpc::boolParam  ("seqrec",   "Seq Rec",    false));
        addParam(mpc::boolParam  ("seqrest",  "Seq Rest",   false));
        addParam(mpc::boolParam  ("seqtie",   "Seq Tie",    false));
        addParam(mpc::boolParam  ("seqclear", "Seq Clear",  false));
        addParam(mpc::floatParam ("seqswing", "Seq Swing",  0.0f, 75.0f, 0.0f, "%", 0));

        builtin_.resize(seqPatternNames().size());
        for (size_t i = 1; i < builtin_.size(); ++i) builtin_[i] = parsePattern(seqPatternText((int)i));

        if (numParams() != kNumParams) mpc::log("Form-4: parameter count %d != %d", numParams(), (int)kNumParams);
        addPresets();
    }

    void prepare(double sampleRate, int /*maxBlockSize*/) override
    {
        sr_ = (float)sampleRate;
        for (int i = 0; i < kMaxVoices; ++i)
        {
            voices_[i].setSampleRate(sr_);
            voices_[i].rng = mpc::dsp::Xorshift32(0x9E3779B9u * (uint32_t)(i + 1));
            voices_[i].rollVintage();
        }
        volume_.setTime(20.0f, sampleRate);
        uniGain_.setTime(30.0f, sampleRate);
        reset();
    }

    void reset() override
    {
        for (Voice& v : voices_) v.clear();
        numHeld_ = 0;
        sustain_ = false;
        lastNote_ = -1;
        envKey_[0] = -1.0f;
        volume_.snap(mpc::dsp::dbToGain(get(kVolume)));
        uniGain_.snap(1.0f);
        bendRaw_ = 0; wheel_ = 0.0f; chanAT_ = 0.0f;
        std::memset(pressure_, 0, sizeof(pressure_));
        globalLfoPh_ = 0.0f;
        arp_.reset();
        arpWasOn_ = false;

        // sequencer: take a loaded pattern, forget the switch positions (no edge after a load)
        if (stagingPending_.exchange(false))
        {
            seqVer_.fetch_add(1, std::memory_order_acq_rel);
            userSeq_ = staging_;
            seqVer_.fetch_add(1, std::memory_order_acq_rel);
        }
        seqp_.reset();
        numSeqSounding_ = 0;
        seqModSemis_ = 0.0f;
        seqWasOn_ = false;
        lastRec_ = getBool(kSeqRec);
        lastRest_ = getBool(kSeqRest);
        lastTie_ = getBool(kSeqTie);
        lastClear_ = getBool(kSeqClear);
        recOn_ = false;
        now_ = 0;
    }

    void saveExtraState(std::vector<uint8_t>& out) override
    {
        // the audio thread may be recording: copy under the version counter (retry if torn)
        Sequence copy;
        for (int tries = 0; tries < 1000; ++tries)
        {
            const uint32_t v1 = seqVer_.load(std::memory_order_acquire);
            if (v1 & 1u) continue;
            std::memcpy(&copy, &userSeq_, sizeof(Sequence));
            std::atomic_thread_fence(std::memory_order_acquire);
            if (seqVer_.load(std::memory_order_acquire) == v1) break;
        }
        copy.serialize(out);
    }

    void loadExtraState(const uint8_t* data, size_t size) override
    {
        Sequence s;
        if (!s.deserialize(data, size)) return;
        staging_ = s;
        stagingPending_.store(true);
    }

    void process(mpc::ProcessContext& ctx) override
    {
        float* outL = ctx.outputs[0];
        float* outR = ctx.numOutputs > 1 ? ctx.outputs[1] : nullptr;
        const int n = ctx.numFrames;
        std::fill(outL, outL + n, 0.0f);

        readPatch(ctx);
        updateSeq(ctx);
        updateArp(ctx);
        volume_.setTarget(mpc::dsp::dbToGain(get(kVolume)));
        uniGain_.setTarget(P_.mode == kUnison ? 1.6f / std::sqrt((float)P_.uniVoices) : 1.0f);

        // Voices above the Voices setting are released (poly).
        if (P_.mode == kPoly)
            for (int i = P_.voices; i < kMaxVoices; ++i)
                if (voices_[i].active()) voices_[i].gateOff();

        int frame = 0, ev = 0;
        while (frame < n)
        {
            while (ev < ctx.numMidiEvents && ctx.midi[ev].sampleOffset <= frame)
                handleMidi(ctx.midi[ev++]);
            if (arpOn_) arp_.fire([this](int note, float vel, int key) { playNoteOn(note, vel, key); },
                                  [this](int note) { playNoteOff(note); });
            if (seqPlaying_) seqp_.fire(currentSeq(), [this](const uint8_t* notes, int count, bool glide) { seqPlay(notes, count, glide); },
                                        [this]() { seqRelease(); });
            int end = frame + kControlLen;
            if (end > n) end = n;
            if (ev < ctx.numMidiEvents && ctx.midi[ev].sampleOffset < end)
                end = ctx.midi[ev].sampleOffset > frame ? ctx.midi[ev].sampleOffset : frame + 1;
            if (arpOn_)
            {
                const int toArp = arp_.samplesToEvent();
                if (frame + toArp < end) end = frame + (toArp > 0 ? toArp : 1);
            }
            if (seqPlaying_)
            {
                const int toSeq = seqp_.samplesToEvent();
                if (frame + toSeq < end) end = frame + (toSeq > 0 ? toSeq : 1);
            }
            const int len = end - frame;
            if (arpOn_) arp_.advance(len);
            if (seqPlaying_) seqp_.advance(len);
            setSeqMod();

            P_.bendSemis = (float)bendRaw_ / 8192.0f * (float)getInt(kBendRange);
            P_.chanAT = chanAT_;
            for (Voice& v : voices_)
            {
                if (!v.active()) continue;
                if (v.key >= 0) v.polyAT = pressure_[v.key];
                v.render(P_, sr_, outL + frame, len);
            }
            frame = end;
            now_ += (uint64_t)len;
        }

        globalLfoPh_ += P_.lfoHz * (float)n / sr_;
        globalLfoPh_ -= std::floor(globalLfoPh_);

        for (int i = 0; i < n; ++i)
        {
            const float g = volume_.process() * uniGain_.process() * kOutputScale;
            const float y = mpc::dsp::sanitize(outL[i]) * g;
            outL[i] = y;
            if (outR) outR[i] = y;
        }
    }

    bool formatValue(int index, float plain, std::string& out) override
    {
        if (index == kGlide && plain < 0.5f) { out = "Off"; return true; }
        return false;
    }

private:
    static constexpr float kOutputScale = 0.5f;

    static mpc::PluginInfo makeInfo()
    {
        mpc::PluginInfo info;
        info.name         = "Form-4";
        info.vendor       = "Stephane Schmitz";
        info.uniqueId     = MPC_FOURCC('S', 'z', 'p', 'm');   // == plugin.json "uid"
        info.version      = 301;      // 0.3.1.0
        info.isInstrument = true;
        info.numInputs    = 0;
        info.numOutputs   = 2;
        info.tailSamples  = 0;
        return info;
    }

    void addEnv(const char* idPre, const char* namePre, float a, float d, float s, float r)
    {
        const char* ids[4] = { "a", "d", "s", "r" };
        const char* stages[4] = { "Attack", "Decay", "Sustain", "Release" };
        const float defs[4] = { a, d, s, r };
        for (int k = 0; k < 4; ++k)
        {
            const std::string id = std::string(idPre) + ids[k];
            const std::string name = std::string(namePre) + " " + stages[k];
            if (k == 2) addParam(mpc::floatParam(id.c_str(), name.c_str(), 0.0f, 100.0f, defs[k], "%", 0));
            else        addParam(mpc::logParam(id.c_str(), name.c_str(), 1.0f, 10000.0f, defs[k], "ms", 0));
        }
    }

    // ------------------------------------------------------------------ block-rate parameter read
    static float curve(float pct) { const float a = pct * 0.01f; return a * std::fabs(a); }

    void readPatch(const mpc::ProcessContext& ctx)
    {
        Patch& P = P_;
        P.voices    = mpc::clamp(getInt(kVoices), 1, kMaxVoices);
        P.mode      = getInt(kVoiceMode);
        P.uniVoices = mpc::clamp(getInt(kUniVoices), 2, kMaxVoices);
        P.uniDetune = get(kUniDetune) * 0.01f;
        P.glideMs   = get(kGlide);
        P.vintage   = get(kVintage) * 0.01f;
        P.atMode    = getInt(kAtMode);

        P.aSemis = (float)getInt(kAFreq);
        P.aSaw = getBool(kASaw); P.aPulse = getBool(kAPulse); P.aSync = getBool(kASync);
        P.aPW = get(kAPW) * 0.01f; P.aLevel = get(kALevel) * 0.01f;
        P.bSemis = (float)getInt(kBFreq) + get(kBFine) * 0.01f;
        P.bSaw = getBool(kBSaw); P.bTri = getBool(kBTri); P.bPulse = getBool(kBPulse);
        P.bPW = get(kBPW) * 0.01f; P.bLo = getBool(kBLoFreq); P.bKey = getBool(kBKeyboard);
        P.bLevel = get(kBLevel) * 0.01f;
        P.noise = get(kNoise) * 0.01f; P.noiseType = getInt(kNoiseType);
        P.feedback = get(kFeedback) * 0.01f;

        P.cutoff = get(kCutoff);
        P.res = get(kResonance) * 0.01f;
        P.fenv = get(kFilterEnv) * 0.01f;
        static const float kTrack[4] = { 0.0f, 0.25f, 0.5f, 1.0f };
        P.keyTrack = kTrack[mpc::clamp(getInt(kKeyTrack), 0, 3)];
        P.fvel = get(kFilterVel) * 0.01f;
        P.ampVel = get(kAmpVel) * 0.01f;

        const float bpm = (ctx.transport.tempoValid && ctx.transport.bpm > 1.0) ? (float)ctx.transport.bpm : 120.0f;
        bpm_ = bpm;
        P.lfoShape = mpc::clamp(getInt(kLfoShape), 0, kNumLfoShapes - 1);
        const int sync = mpc::clamp(getInt(kLfoSync), 0, (int)syncNames().size() - 1);
        P.lfoHz = sync == 0 ? get(kLfoRate) : bpm / 60.0f / kSyncBeats[sync];
        P.lfoRetrig = getBool(kLfoRetrig);

        // modulation section → per-destination coefficients
        const float srcAmt[3] = { curve(get(kFEnvAmt)), curve(get(kOscBAmt)), curve(get(kLfoAmt)) };
        const int   srcBus[3] = { getInt(kFEnvBus), getInt(kOscBBus), getInt(kLfoBus) };
        float* k[3] = { P.kF, P.kB, P.kL };
        bool routedLfoAmt = false;
        for (int s = 0; s < 3; ++s)
        {
            const int base = srcBus[s] == kBusWheel ? kWheelDst : kDirectDst;
            const float w = srcBus[s] == kBusWheel ? wheel_ : 1.0f;
            for (int d = 0; d < kNumDst; ++d)
            {
                const bool on = getBool(base + d);
                k[s][d] = on ? srcAmt[s] * w : 0.0f;
                if (on && srcAmt[s] != 0.0f && d == dLfoAmt && s != 2) routedLfoAmt = true;
            }
        }
        P.kL[dLfoRate] = P.kL[dLfoAmt] = 0.0f;   // the LFO cannot modulate itself
        const float atAmt = curve(get(kAtAmt));
        for (int d = 0; d < kNumDst; ++d) P.kA[d] = 0.0f;
        for (int i = 0; i < 6; ++i)
            if (getBool(kAtDst + i))
            {
                P.kA[kAtDstMap[i]] = atAmt;
                if (kAtDstMap[i] == dLfoAmt && atAmt != 0.0f && P.atMode != kAtOff) routedLfoAmt = true;
            }
        P.lfoAmtRouted = routedLfoAmt;
        P.audioB = false;
        for (int d = dAFreq; d <= dAmp; ++d) if (P.kB[d] != 0.0f) P.audioB = true;

        // Envelope times (with the Vintage scatter): push only when something changed.
        float key[10];
        for (int i = 0; i < 4; ++i) { key[i] = get(kFAttack + i); key[4 + i] = get(kAAttack + i); }
        key[8] = P.vintage;
        key[9] = 0.0f;
        if (std::memcmp(key, envKey_, sizeof(key)) != 0)
        {
            std::memcpy(envKey_, key, sizeof(key));
            for (Voice& v : voices_)
            {
                const float sc = 1.0f + 0.15f * P.vintage * v.vEnv;
                v.fenv.set(0.0f, key[0] * sc, 0.0f, key[1] * sc, key[2] * 0.01f, key[3] * sc, 0.0f);
                v.aenv.set(0.0f, key[4] * sc, 0.0f, key[5] * sc, key[6] * 0.01f, key[7] * sc, 0.0f);
            }
        }
    }

    // ------------------------------------------------------------------ MIDI
    void handleMidi(const mpc::MidiEvent& e)
    {
        const uint8_t status = e.status();
        if (e.isNoteOn())            keyDown(e.note(), e.velocity() / 127.0f);
        else if (e.isNoteOff())      keyUp(e.note());
        else if (e.isAllNotesOff())  allNotesOff();
        else if (e.isPitchBend())    bendRaw_ = e.pitchBend();
        else if (e.isAftertouch())   chanAT_ = e.data[1] / 127.0f;
        else if (status == 0xA0)     pressure_[e.data[1] & 127] = e.data[2] / 127.0f;   // poly aftertouch
        else if (e.isController())
        {
            if (e.controller() == 1) wheel_ = e.controllerValue() / 127.0f;
            else if (e.controller() == 64) setSustain(e.controllerValue() >= 64);
        }
    }

    void keyDown(int note, float vel)
    {
        pressure_[note & 127] = 0.0f;
        if (recOn_)
        {
            seqVer_.fetch_add(1, std::memory_order_acq_rel);
            rec_.keyDown(userSeq_, note, now_, sr_);
            seqVer_.fetch_add(1, std::memory_order_acq_rel);
            playNoteOn(note, vel, note);   // monitor
            return;
        }
        if (seqPlaying_)
        {
            seqp_.keyDown(currentSeq(), note, vel, seqGrid_);
            if (seqDest_ != sdNotes) playNoteOn(note, vel, note);   // the keys play, the sequence modulates
            return;
        }
        if (arpOn_) arp_.keyDown(note, vel, gridSamples_);
        else        playNoteOn(note, vel, note);
    }

    void keyUp(int note)
    {
        if (recOn_) { rec_.keyUp(); playNoteOff(note); return; }
        if (seqPlaying_)
        {
            seqp_.keyUp([this]() { seqRelease(); });
            if (seqDest_ != sdNotes) playNoteOff(note);
            return;
        }
        if (arpOn_) arp_.keyUp(note, [this](int n) { playNoteOff(n); });
        else        playNoteOff(note);
    }

    // ------------------------------------------------------------------ sequencer
    const Sequence& currentSeq() const
    {
        const int pat = seqPattern_;
        return pat <= 0 || pat >= (int)builtin_.size() ? userSeq_ : builtin_[(size_t)pat];
    }

    void updateSeq(const mpc::ProcessContext& ctx)
    {
        // Rec / Rest / Tie / Clear: act on every flip of the switch (no host write-back needed)
        const bool rec = getBool(kSeqRec), rest = getBool(kSeqRest), tie = getBool(kSeqTie), clr = getBool(kSeqClear);
        if (rec && !lastRec_)
        {
            seqp_.allOff([this]() { seqRelease(); });
            allNotesOff();
            seqVer_.fetch_add(1, std::memory_order_acq_rel);
            rec_.begin(userSeq_);
            seqVer_.fetch_add(1, std::memory_order_acq_rel);
        }
        if (!rec && lastRec_) allNotesOff();
        recOn_ = rec;
        auto edit = [this](uint8_t flag) {
            seqVer_.fetch_add(1, std::memory_order_acq_rel);
            if (flag == 0) userSeq_.clear(); else rec_.append(userSeq_, flag);
            seqVer_.fetch_add(1, std::memory_order_acq_rel);
        };
        if (rest != lastRest_ && rec) edit(sfRest);
        if (tie != lastTie_ && rec) edit(sfTie);
        if (clr != lastClear_) edit(0);
        lastRec_ = rec; lastRest_ = rest; lastTie_ = tie; lastClear_ = clr;

        const bool on = getBool(kSeqOn) && !rec;
        seqPattern_ = getInt(kSeqPattern);
        const int dest = mpc::clamp(getInt(kSeqDest), 0, kNumSeqDest - 1);
        if ((!on && seqWasOn_) || dest != seqDest_)
        {
            seqp_.allOff([this]() { seqRelease(); });
            seqModSemis_ = 0.0f;
        }
        if (on && !seqWasOn_) allNotesOff();
        seqWasOn_ = on;
        seqPlaying_ = on;
        seqDest_ = dest;
        seqDepth_ = get(kSeqDepth) * 0.01f;
        if (!on) return;
        const int div = mpc::clamp(getInt(kSeqRate), 0, (int)arpRateNames().size() - 1);
        const float beats = kArpRateBeats[div];
        const float stepSamples = 60.0f / bpm_ * beats * sr_;
        seqp_.configure(getInt(kSeqMode), stepSamples, get(kSeqGate) * 0.01f, get(kSeqSwing) * 0.01f * 0.5f, getBool(kSeqLatch));
        seqGrid_ = -1.0f;
        if (ctx.transport.playing && ctx.transport.ppqValid)
        {
            const double pos = ctx.transport.ppqPos / beats;
            seqGrid_ = (float)((std::ceil(pos) - pos) * stepSamples);
        }
    }

    void seqPlay(const uint8_t* notes, int count, bool glide)
    {
        const Sequence& sq = currentSeq();
        if (seqDest_ != sdNotes)
        {
            int lo = notes[0];
            for (int i = 1; i < count; ++i) if (notes[i] < lo) lo = notes[i];
            seqModSemis_ = (float)(lo - sq.root);
            return;
        }
        const int tr = seqp_.transpose();
        const float vel = seqp_.velocity();
        const int key = seqp_.key();
        int nn[kSeqMaxNotes];
        for (int i = 0; i < count; ++i) nn[i] = mpc::clamp((int)notes[i] + tr, 0, 127);

        if (glide && numSeqSounding_ > 0)
        {
            if (P_.mode == kUnison)
            {
                for (int i = 0; i < P_.uniVoices; ++i)
                {
                    Voice& v = voices_[i];
                    if (v.active()) startVoice(v, nn[0], nn[0], key, v.vel, v.uniOffset, false, kSlideMs);
                }
                removeHeld(seqSounding_[0]);
                pushHeld(nn[0]);
                lastNote_ = nn[0];
            }
            else
            {
                // slide each sounding note (and its chord voices) to the new note at the same position
                for (int i = 0; i < count; ++i)
                {
                    if (i >= numSeqSounding_) { playNoteOn(nn[i], vel, key); continue; }
                    const int old = seqSounding_[i];
                    bool moved = false;
                    for (Voice& v : voices_)
                    {
                        if (!v.active() || v.src != old || !v.aenv.isHeld()) continue;
                        const int off = v.note - v.src;
                        startVoice(v, mpc::clamp(nn[i] + off, 0, 127), nn[i], key, v.vel, 0.0f, false, kSlideMs);
                        moved = true;
                    }
                    if (!moved) playNoteOn(nn[i], vel, key);
                }
                for (int i = count; i < numSeqSounding_; ++i) playNoteOff(seqSounding_[i]);
                lastNote_ = nn[0];
            }
        }
        else
        {
            for (int i = 0; i < count; ++i) playNoteOn(nn[i], vel, key);
        }
        for (int i = 0; i < count; ++i) seqSounding_[i] = nn[i];
        numSeqSounding_ = count;
    }

    void seqRelease()
    {
        if (seqDest_ != sdNotes) return;   // a modulation sequence holds its last value
        for (int i = 0; i < numSeqSounding_; ++i) playNoteOff(seqSounding_[i]);
        numSeqSounding_ = 0;
    }

    void setSeqMod()
    {
        for (float& m : P_.seqMod) m = 0.0f;
        if (!seqPlaying_ || seqDest_ == sdNotes) return;
        const float s = seqModSemis_ * seqDepth_;
        switch (seqDest_)
        {
            case sdAFreq: case sdBFreq: case sdCutoff: P_.seqMod[seqDest_] = s; break;
            case sdLfoRate:            P_.seqMod[seqDest_] = s / 12.0f; break;
            case sdAPW: case sdBPW:    P_.seqMod[seqDest_] = s / 24.0f * kPWMod; break;
            case sdFeedback:           P_.seqMod[seqDest_] = s / 24.0f; break;
            default: break;
        }
    }

    void updateArp(const mpc::ProcessContext& ctx)
    {
        const bool on = getBool(kArpOn) && !getBool(kSeqOn) && !getBool(kSeqRec);   // the sequencer takes over the arp
        if (!on && arpWasOn_) arp_.allOff([this](int n) { playNoteOff(n); });
        if (on && !arpWasOn_) allNotesOff();
        arpOn_ = arpWasOn_ = on;
        if (!on) return;
        const int div = mpc::clamp(getInt(kArpRate), 0, (int)arpRateNames().size() - 1);
        const float beats = kArpRateBeats[div];
        const float stepSamples = 60.0f / bpm_ * beats * sr_;
        arp_.configure(getInt(kArpMode), stepSamples, getInt(kArpOctaves), getInt(kArpRepeats),
                       get(kArpGate) * 0.01f, get(kArpSwing) * 0.01f * 0.5f, getInt(kArpHold));
        gridSamples_ = -1.0f;
        if (ctx.transport.playing && ctx.transport.ppqValid)
        {
            const double pos = ctx.transport.ppqPos / beats;
            gridSamples_ = (float)((std::ceil(pos) - pos) * stepSamples);
        }
    }

    // ------------------------------------------------------------------ voices
    void startVoice(Voice& v, int note, int src, int key, float vel, float uniOffset, bool retrigger, float slideMs = 0.0f)
    {
        v.slideMs = slideMs;
        const bool wasActive = v.active();
        v.note = note;
        v.src = src;
        v.key = key;
        v.targetNote = (float)note;
        v.uniOffset = uniOffset;
        if (P_.glideMs <= 0.5f || lastNote_ < 0) v.curNote = (float)note;
        else if (!wasActive) v.curNote = (float)lastNote_;   // a running voice glides from where it is
        if (!retrigger) return;
        v.vel = vel;
        v.sustained = false;
        v.order = ++orderCounter_;
        v.polyAT = 0.0f;
        if (P_.lfoRetrig) { v.lfoPh = 0.0f; v.lfoPrev = v.lfoHeld; v.lfoHeld = v.rng.nextBipolar(); }
        else if (!wasActive) v.lfoPh = globalLfoPh_;
        if (!wasActive)
        {
            v.lad.reset();
            v.amp = 0.0f;
            v.fbState = 0.0f;
            // free-running oscillators: a random start phase per voice, like analogue VCOs
            v.a.reset(v.rng.nextFloat());
            v.b.reset(v.rng.nextFloat());
        }
        v.gateOn();
    }

    // note: what sounds (arp output or key); key: the held key (aftertouch source)
    void playNoteOn(int note, float vel, int key)
    {
        if (P_.mode == kUnison)
        {
            pushHeld(note);
            const int U = P_.uniVoices;
            for (int i = 0; i < U; ++i)
            {
                const float spread = U > 1 ? 2.0f * (float)i / (float)(U - 1) - 1.0f : 0.0f;
                startVoice(voices_[i], note, note, key, vel, spread * P_.uniDetune * 0.5f, true);
            }
            for (int i = U; i < kMaxVoices; ++i) if (voices_[i].active()) voices_[i].gateOff();
            lastNote_ = note;
            return;
        }
        const int chord = mpc::clamp(getInt(kChord), 0, (int)chordNames().size() - 1);
        for (int c = 0; c < 4; ++c)
        {
            const int iv = kChordNotes[chord][c];
            if (iv < 0) break;
            const int nn = note + iv;
            if (nn > 127) break;
            startVoice(findVoice(nn), nn, note, key, vel, 0.0f, true);
        }
        lastNote_ = note;
    }

    void playNoteOff(int note)
    {
        if (P_.mode == kUnison)
        {
            removeHeld(note);
            if (voices_[0].src != note) return;
            if (numHeld_ > 0)
            {
                // back to the previous held key, legato (glide, no retrigger)
                const int prev = held_[numHeld_ - 1];
                const int U = P_.uniVoices;
                for (int i = 0; i < U; ++i)
                    if (voices_[i].active())
                        startVoice(voices_[i], prev, prev, prev, voices_[i].vel, voices_[i].uniOffset, false);
                lastNote_ = prev;
            }
            else
                for (Voice& v : voices_)
                {
                    if (!v.active()) continue;
                    if (sustain_) v.sustained = true;
                    else          v.gateOff();
                }
            return;
        }
        for (Voice& v : voices_)
        {
            if (v.src != note || !v.active() || !v.aenv.isHeld()) continue;
            if (sustain_) v.sustained = true;
            else          v.gateOff();
        }
    }

    void allNotesOff()
    {
        arp_.allOff([](int) {});
        numHeld_ = 0;
        for (Voice& v : voices_) { v.gateOff(); v.sustained = false; }
    }

    void setSustain(bool down)
    {
        sustain_ = down;
        if (down) return;
        for (Voice& v : voices_)
            if (v.sustained) { v.sustained = false; v.gateOff(); }
    }

    Voice& findVoice(int note)
    {
        const int limit = P_.voices;
        for (int i = 0; i < limit; ++i)   // same note still sounding: reuse it
            if (voices_[i].active() && voices_[i].note == note) return voices_[i];
        // a free voice: take the one that was used least recently (round robin, like the hardware)
        Voice* best = nullptr;
        for (int i = 0; i < limit; ++i)
            if (!voices_[i].active() && (!best || voices_[i].order < best->order)) best = &voices_[i];
        if (best) return *best;
        for (int i = 0; i < limit; ++i)  // steal: oldest released voice, else oldest
            if (voices_[i].aenv.isReleasing() && (!best || voices_[i].order < best->order)) best = &voices_[i];
        if (best) return *best;
        best = &voices_[0];
        for (int i = 1; i < limit; ++i)
            if (voices_[i].order < best->order) best = &voices_[i];
        return *best;
    }

    void pushHeld(int note)
    {
        removeHeld(note);
        if (numHeld_ < kMaxHeld) held_[numHeld_++] = note;
        else { std::memmove(held_, held_ + 1, sizeof(int) * (kMaxHeld - 1)); held_[kMaxHeld - 1] = note; }
    }

    void removeHeld(int note)
    {
        for (int i = 0; i < numHeld_; ++i)
            if (held_[i] == note)
            {
                std::memmove(held_ + i, held_ + i + 1, sizeof(int) * (size_t)(numHeld_ - i - 1));
                --numHeld_;
                return;
            }
    }

    // ------------------------------------------------------------------ programs
    // The programs live in src/presets_gen.h (written by tools/make_presets.py): each one is a list of
    // (parameter name, plain value) on top of the defaults, so the table survives parameter appends.
    void addPresets()
    {
        std::vector<float> base((size_t)numParams());
        for (int i = 0; i < numParams(); ++i) base[(size_t)i] = param(i).def;
        for (int p = 0; p < kNumPresets; ++p)
        {
            const PresetDef& def = kPresets[p];
            std::vector<float> v = base;
            for (int k = 0; k < def.count; ++k)
            {
                int idx = -1;
                for (int i = 0; i < numParams(); ++i) if (param(i).name == def.values[k].name) { idx = i; break; }
                if (idx >= 0) v[(size_t)idx] = def.values[k].value;
                else mpc::log("Form-4: program %s: unknown parameter %s", def.name, def.values[k].name);
            }
            addProgram(def.name, v);
        }
    }

    // ------------------------------------------------------------------ state
    Voice  voices_[kMaxVoices];
    Patch  P_;
    float  sr_ = 44100.0f;
    mpc::dsp::Smoother volume_, uniGain_;

    static constexpr int kMaxHeld = 16;
    int      held_[kMaxHeld] = {};
    int      numHeld_ = 0;
    bool     sustain_ = false;
    int      lastNote_ = -1;
    uint32_t orderCounter_ = 0;
    int      bendRaw_ = 0;
    float    wheel_ = 0.0f, chanAT_ = 0.0f;
    float    pressure_[128] = {};
    float    globalLfoPh_ = 0.0f;
    float    envKey_[10] = { -1 };
    float    bpm_ = 120.0f;

    // step sequencer (phase 2)
    static constexpr float kSlideMs = 70.0f;   // glide steps
    Sequence              userSeq_, staging_;
    std::vector<Sequence> builtin_;
    std::atomic<uint32_t> seqVer_{0};
    std::atomic<bool>     stagingPending_{false};
    SeqRecorder rec_;
    SeqPlayer   seqp_;
    bool     seqPlaying_ = false, seqWasOn_ = false, recOn_ = false;
    bool     lastRec_ = false, lastRest_ = false, lastTie_ = false, lastClear_ = false;
    int      seqPattern_ = 0, seqDest_ = sdNotes;
    float    seqDepth_ = 1.0f, seqModSemis_ = 0.0f, seqGrid_ = -1.0f;
    int      seqSounding_[kSeqMaxNotes] = {};
    int      numSeqSounding_ = 0;
    uint64_t now_ = 0;

    Arpeggiator arp_;
    bool        arpOn_ = false, arpWasOn_ = false;
    float       gridSamples_ = -1.0f;
};

MPC_PLUGIN_ENTRY(Form4)
