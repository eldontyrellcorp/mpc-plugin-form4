// params.h - Form-4's parameter indices, choice lists and modulation scaling.
//
// The parameter order is the index the MPC sees and must never change: phase 1 is 0..82; later
// phases append. Choice lists may only grow at the end (projects store choices as plain indices).
//
// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include <string>
#include <vector>

namespace form4 {

constexpr int kMaxVoices  = 8;
constexpr int kControlLen = 16;     // samples per control tick (maximum)

enum ParamIndex
{
    // ---------------------------------------------------------------- global
    kVolume = 0,            // dB; parameter 0 is nudged by the host on load: harmless
    kVoices,                // 1..8 polyphony
    kVoiceMode,             // Poly / Unison
    kUniVoices,             // voices stacked in Unison
    kUniDetune,             // % spread of the unison stack
    kChord,                 // chord-memory shape played by each key (Poly)
    kGlide,                 // ms
    kBendRange,             // semitones
    kVintage,               // % voice-to-voice instability
    kAtMode,                // Off / Channel / Poly

    // ---------------------------------------------------------------- oscillator A
    kAFreq,                 // semitones
    kASaw, kAPulse,         // wave switches (both may be on)
    kAPW,                   // % pulse width
    kASync,                 // hard sync to Osc B
    kALevel,                // mixer level %

    // ---------------------------------------------------------------- oscillator B
    kBFreq, kBFine,         // semitones, cents
    kBSaw, kBTri, kBPulse,
    kBPW,
    kBLoFreq,               // ~7 octaves down: per-voice LFO
    kBKeyboard,             // key tracking on/off
    kBLevel,

    // ---------------------------------------------------------------- mixer
    kNoise, kNoiseType,     // level %, White / Pink / Violet
    kFeedback,              // % filter output fed back (through a drive) into the filter

    // ---------------------------------------------------------------- filter
    kCutoff,                // Hz
    kResonance,             // %
    kFilterEnv,             // % bipolar envelope amount
    kKeyTrack,              // Off / 1/4 / 1/2 / Full
    kFilterVel,             // % velocity → envelope amount

    // ---------------------------------------------------------------- envelopes
    kFAttack, kFDecay, kFSustain, kFRelease,
    kAAttack, kADecay, kASustain, kARelease,
    kAmpVel,

    // ---------------------------------------------------------------- LFO
    kLfoShape, kLfoRate, kLfoSync, kLfoRetrig,

    // ---------------------------------------------------------------- modulation section
    kFEnvAmt, kFEnvBus,     // source amount (bipolar %) and bus (Wheel / Direct)
    kOscBAmt, kOscBBus,
    kLfoAmt,  kLfoBus,
    kAtAmt,                 // aftertouch, always direct
    kWheelDst,              // 8 bools: Wheel bus → A Freq, B Freq, A PW, B PW, Cutoff, Amp, LFO Rate, LFO Amt
    kDirectDst = kWheelDst + 8,
    kAtDst     = kDirectDst + 8,   // 6 bools: AT → A Freq, B Freq, Cutoff, Amp, LFO Rate, LFO Amt

    // ---------------------------------------------------------------- arpeggiator
    kArpOn = kAtDst + 6,
    kArpMode, kArpRate, kArpOctaves, kArpRepeats, kArpGate, kArpSwing, kArpHold,

    kPhase1End,             // 83

    // ---------------------------------------------------------------- phase 2: step sequencer
    kSeqOn = kPhase1End,    // the sequencer replaces the arpeggiator while on
    kSeqPattern,            // User (recorded) or a built-in pattern
    kSeqMode,               // Retrigger / Continue / One Shot / Step
    kSeqRate, kSeqGate,
    kSeqLatch,              // keep running after the keys are released
    kSeqDest,               // Notes, or a modulation destination
    kSeqDepth,              // % (modulation destinations)
    kSeqRec,                // record into the User pattern
    kSeqRest, kSeqTie,      // each flip appends a rest / tie while recording
    kSeqClear,              // each flip empties the User pattern
    kSeqSwing,
    kPhase2End,             // 96
    kNumParams = kPhase2End
};
static_assert(kPhase1End == 83, "phase 1 parameter indices must not move");
static_assert(kPhase2End == 96, "phase 2 parameter count");

enum VoiceMode { kPoly = 0, kUnison };
enum AtMode    { kAtOff = 0, kAtChannel, kAtPoly };
enum NoiseType { kWhite = 0, kPink, kViolet };
enum Bus       { kBusWheel = 0, kBusDirect };
enum LfoShape  { lTri = 0, lSine, lSawUp, lSawDown, lSquare, lSH, lSmooth, lNoise, lDC, kNumLfoShapes };

// Mod destinations, in the order of the bus switches.
enum ModDst    { dAFreq = 0, dBFreq, dAPW, dBPW, dCutoff, dAmp, dLfoRate, dLfoAmt, kNumDst };
// Aftertouch switches map onto these destinations.
constexpr int kAtDstMap[6] = { dAFreq, dBFreq, dCutoff, dAmp, dLfoRate, dLfoAmt };

inline const std::vector<std::string>& dstShortNames()
{
    static const std::vector<std::string> v = { "A Freq", "B Freq", "A PW", "B PW", "Cutoff", "Amp", "LFO Rate", "LFO Amt" };
    return v;
}

inline const std::vector<std::string>& chordNames()
{
    static const std::vector<std::string> v = { "Off", "Octave", "Fifth", "Oct+5th", "Major", "Minor", "Sus2", "Sus4",
                                                "Maj7", "Min7", "Dom7", "Min9" };
    return v;
}
// Intervals of each chord above the played key (first entry is always 0); -1 ends a list.
constexpr int kChordNotes[][4] = {
    { 0, -1, -1, -1 }, { 0, 12, -1, -1 }, { 0, 7, -1, -1 }, { 0, 7, 12, -1 },
    { 0, 4, 7, -1 }, { 0, 3, 7, -1 }, { 0, 2, 7, -1 }, { 0, 5, 7, -1 },
    { 0, 4, 7, 11 }, { 0, 3, 7, 10 }, { 0, 4, 7, 10 }, { 0, 3, 10, 14 } };

inline const std::vector<std::string>& lfoShapeNames()
{
    static const std::vector<std::string> v = { "Triangle", "Sine", "Saw Up", "Saw Down", "Square", "S&H",
                                                "Smooth Rnd", "Noise", "DC" };
    return v;
}

inline const std::vector<std::string>& syncNames()
{
    static const std::vector<std::string> v = { "Free", "1/32", "1/16T", "1/16", "1/8T", "1/8", "1/4T",
                                                "1/4", "1/2", "1 Bar", "2 Bars", "4 Bars" };
    return v;
}
constexpr float kSyncBeats[] = { 0.0f, 0.125f, 1.0f / 6.0f, 0.25f, 1.0f / 3.0f, 0.5f, 2.0f / 3.0f,
                                 1.0f, 2.0f, 4.0f, 8.0f, 16.0f };

inline const std::vector<std::string>& arpModeNames()
{
    static const std::vector<std::string> v = { "Up", "Down", "Up-Down", "Random", "Played", "Chord" };
    return v;
}

inline const std::vector<std::string>& arpRateNames()
{
    static const std::vector<std::string> v = { "1/4", "1/4T", "1/8", "1/8T", "1/16", "1/16T", "1/32" };
    return v;
}
constexpr float kArpRateBeats[] = { 1.0f, 2.0f / 3.0f, 0.5f, 1.0f / 3.0f, 0.25f, 1.0f / 6.0f, 0.125f };

// Modulation scaling: what an amount of 100 % does at each destination.
constexpr float kPitchModSemis  = 48.0f;
constexpr float kPWMod          = 0.45f;
constexpr float kCutoffModSemis = 72.0f;
constexpr float kEnvCutoffSemis = 96.0f;   // Filter Env at 100 %: +8 octaves
constexpr float kLfoRateModOct  = 4.0f;

inline const std::vector<std::string>& seqModeNames()
{
    static const std::vector<std::string> v = { "Retrigger", "Continue", "One Shot", "Step" };
    return v;
}
inline const std::vector<std::string>& seqDestNames()
{
    static const std::vector<std::string> v = { "Notes", "A Freq", "B Freq", "Cutoff", "LFO Rate", "A PW", "B PW", "Feedback" };
    return v;
}

} // namespace form4
