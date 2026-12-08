// engine.h - Form-4's voice: two oscillators, noise, feedback, 4-pole ladder, VCA, two ADSRs, a
// per-voice LFO and the two-bus modulation section.
//
//   OSC A (saw+pulse, sync to B) ┐
//   OSC B (saw+tri+pulse)        ├─► mix ─► + feedback·tanh(drive·out) ─► LADDER ─► VCA ─► out
//   NOISE (white/pink/violet)    ┘
//
// Oscillators: one phase accumulator each; the selected waves are summed. Every step in the
// waveform (saw wrap, pulse edges, sync resets) is corrected with a 2-sample polyBLEP residual;
// the oscillators run one sample late so the residual can also reach the sample before the step.
//
// Modulation: block-rate coefficients (Patch::k*) times per-voice sources. Osc B's contribution to
// A Freq, B Freq, A PW, B PW, Cutoff and Amp is added every sample (cross-mod / FM / AM); all other
// sources are evaluated every control tick (≤ 16 samples) and ramped.
//
// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include "mpc_plugin.h"
#include "dsp/math.h"
#include "dsp/noise.h"

#include "params.h"
#include "envelope.h"
#include "seq.h"

#include <cmath>
#include <cstdint>
#include <cstring>

namespace form4 {

namespace dsp = mpc::dsp;

// ------------------------------------------------------------------------------------ fast math
// 2^x, |error| < 0.01 % over the range used here (x in about -12..12). No libm call.
inline float fastExp2(float x)
{
    x = mpc::clamp(x, -30.0f, 30.0f);
    const float fl = std::floor(x);
    const float f = x - fl;
    // minimax-ish polynomial for 2^f on [0,1)
    const float p = 1.0f + f * (0.6931472f + f * (0.2402265f + f * (0.0555041f + f * 0.0096181f)));
    union { float f; int32_t i; } u;
    u.i = ((int32_t)fl + 127) << 23;
    return p * u.f;
}

// tan(x) for 0 <= x < pi/2 (Padé 3/2 plus a pole-aware correction; good to ~1 % up to 0.45·sr).
inline float fastTan(float x)
{
    const float x2 = x * x;
    return x * (15.0f - x2) / (15.0f - 6.0f * x2 + 0.2f * x2 * x2);
}

// ------------------------------------------------------------------------------------ ladder
// 4-pole ZDF ladder (from Chimera's ladder.h) with coefficients settable per sample.
class Ladder
{
public:
    void setSampleRate(float sr) { piOverSr_ = dsp::kPi / sr; nyq_ = 0.45f * sr; }
    void reset() { s1_ = s2_ = s3_ = s4_ = 0.0f; }

    void setCutoff(float hz)
    {
        hz = mpc::clamp(hz, 15.0f, nyq_);
        const float g = fastTan(piOverSr_ * hz);
        G_ = g / (1.0f + g);
        G2_ = G_ * G_; G3_ = G2_ * G_; G4_ = G3_ * G_;
    }
    void setResonance(float res01)
    {
        k_ = 4.0f * mpc::clamp(res01, 0.0f, 1.0f) * 1.02f;   // a hair past 4: self-oscillates at 100 %
        comp_ = 1.0f + 0.55f * k_;                           // bass compensation
    }

    float process(float x)
    {
        const float b = 1.0f - G_;
        const float S = b * (G3_ * s1_ + G2_ * s2_ + G_ * s3_ + s4_);
        const float y4est = (G4_ * x + S) / (1.0f + k_ * G4_);
        const float u = dsp::fastTanh(x - k_ * y4est);
        const float y1 = stage(u,  s1_);
        const float y2 = stage(y1, s2_);
        const float y3 = stage(y2, s3_);
        const float y4 = stage(y3, s4_);
        return y4 * comp_;
    }

private:
    float stage(float x, float& s)
    {
        const float v = (x - s) * G_;
        const float y = v + s;
        s = y + v;
        return y;
    }

    float piOverSr_ = dsp::kPi / 44100.0f, nyq_ = 19845.0f;
    float G_ = 0.5f, G2_ = 0.25f, G3_ = 0.125f, G4_ = 0.0625f, k_ = 0.0f, comp_ = 1.0f;
    float s1_ = 0.0f, s2_ = 0.0f, s3_ = 0.0f, s4_ = 0.0f;
};

// ------------------------------------------------------------------------------------ oscillator
// Sum of the enabled waves at phase p, with polyBLEP-corrected steps (one sample of latency).
struct Osc
{
    float ph = 0.0f;
    float gs = 0.0f, gp = 0.0f, gt = 0.0f;   // saw / pulse / tri gains (0 or level)
    float pw = 0.5f;
    float cur = 0.0f, held = 0.0f;           // corrections for this sample / the held (previous) sample

    float shape(float p) const
    {
        float y = gs * (2.0f * p - 1.0f);
        if (gp != 0.0f) y += p < pw ? gp : -gp;
        if (gt != 0.0f) y += gt * (4.0f * std::fabs(p - 0.5f) - 1.0f);
        return y;
    }

    // A step of height h that happened x samples (0..1) before the current sample point.
    void edge(float h, float x)
    {
        x = mpc::clamp(x, 0.0f, 1.0f);
        const float a = 1.0f - x;
        cur  -= h * 0.5f * a * a;
        held += h * 0.5f * x * x;
    }

    // Advance the phase by inc·dur; the segment ends `tail` samples before the sample point.
    // Returns true if the phase wrapped.
    bool advance(float inc, float dur, float tail)
    {
        const float p0 = ph;
        float p1 = p0 + inc * dur;
        const float rinc = 1.0f / inc;
        bool wrapped = false;
        if (gp != 0.0f && p0 < pw && p1 >= pw) edge(-2.0f * gp, (p1 - pw) * rinc + tail);
        if (p1 >= 1.0f)
        {
            p1 -= 1.0f;
            if (p1 >= 1.0f) p1 -= std::floor(p1);
            edge(2.0f * gp - 2.0f * gs, p1 * rinc + tail);
            if (gp != 0.0f && p1 >= pw) edge(-2.0f * gp, (p1 - pw) * rinc + tail);
            wrapped = true;
        }
        ph = p1;
        return wrapped;
    }

    // Finish a sample: returns the corrected previous sample, keeps this one.
    float out()
    {
        const float y = held;
        held = shape(ph) + cur;
        cur = 0.0f;
        return y;
    }

    void reset(float phase) { ph = phase; cur = 0.0f; held = shape(phase); }
};

// ------------------------------------------------------------------------------------ patch
// Everything the voices need, read once per block from the parameters.
struct Patch
{
    int   voices = 4, mode = kPoly, uniVoices = 4;
    float uniDetune = 0.2f, glideMs = 0.0f, bendSemis = 0.0f, vintage = 0.2f;
    int   atMode = kAtPoly;

    float aSemis = 0.0f, aPW = 0.5f, aLevel = 0.8f; bool aSaw = true, aPulse = false, aSync = false;
    float bSemis = 0.0f, bPW = 0.5f, bLevel = 0.6f; bool bSaw = true, bTri = false, bPulse = false, bLo = false, bKey = true;
    float noise = 0.0f; int noiseType = kWhite;
    float feedback = 0.0f;
    float cutoff = 1200.0f, res = 0.15f, fenv = 0.4f, keyTrack = 0.5f, fvel = 0.3f, ampVel = 0.5f;

    int   lfoShape = lTri; float lfoHz = 4.0f; bool lfoRetrig = false;

    // modulation coefficients (amount · bus switch · wheel), per destination
    float kF[kNumDst] = {}, kB[kNumDst] = {}, kL[kNumDst] = {}, kA[kNumDst] = {};
    bool  lfoAmtRouted = false;   // a source other than the LFO reaches LFO Amt
    bool  audioB = false;         // Osc B modulates an audio-rate destination
    float chanAT = 0.0f;

    // step sequencer as a modulation source (already scaled by Seq Depth):
    // A/B Freq and Cutoff in semitones, LFO Rate in octaves, PW and Feedback as fractions
    float seqMod[kNumSeqDest] = {};
};

// ------------------------------------------------------------------------------------ voice
struct Voice
{
    Envelope fenv, aenv;
    Osc      a, b;
    Ladder   lad;
    dsp::Xorshift32 rng;

    int   note = -1;           // MIDI note this voice plays (after chord / arp octave)
    int   src = -1;            // the note passed to playNoteOn (released by the matching note off)
    int   key = -1;            // the held key behind it (poly aftertouch is read from this key)
    float vel = 0.0f;
    float curNote = 60.0f, targetNote = 60.0f;
    float uniOffset = 0.0f;    // semitones (unison spread)
    float slideMs = 0.0f;      // > 0: this note slides in this time (sequencer glide steps)
    bool  sustained = false;
    uint32_t order = 0;
    float polyAT = 0.0f;

    // vintage: static per-voice offsets (scaled by Vintage) and a slow drift
    float vA = 0.0f, vB = 0.0f, vCut = 0.0f, vEnv = 0.0f;
    float drift = 0.0f, driftTarget = 0.0f; int driftCount = 0;

    // LFO
    float lfoPh = 0.0f, lfoHeld = 0.0f, lfoPrev = 0.0f, lfoOut = 0.0f;

    // noise state
    float pk0 = 0, pk1 = 0, pk2 = 0, pk3 = 0, pk4 = 0, pk5 = 0, pk6 = 0, prevWhite = 0;

    // ramps (per control tick)
    float amp = 0.0f;
    float fbState = 0.0f;
    float lastOscB = 0.0f;

    void setSampleRate(float sr) { fenv.setSampleRate(sr); aenv.setSampleRate(sr); lad.setSampleRate(sr); }
    bool active() const { return aenv.isActive(); }

    void clear()
    {
        fenv.reset(); aenv.reset(); lad.reset();
        a.reset(0.0f); b.reset(0.0f);
        note = src = key = -1; sustained = false; amp = 0.0f; fbState = 0.0f; lastOscB = 0.0f;
        pk0 = pk1 = pk2 = pk3 = pk4 = pk5 = pk6 = prevWhite = 0.0f;
    }

    void rollVintage()
    {
        vA = rng.nextBipolar(); vB = rng.nextBipolar(); vCut = rng.nextBipolar(); vEnv = rng.nextBipolar();
        drift = driftTarget = 0.0f; driftCount = 0;
    }

    void gateOn() { fenv.noteOn(); aenv.noteOn(); }
    void gateOff() { fenv.noteOff(); aenv.noteOff(); }

    float lfoShape(int shape, float ph) const
    {
        switch (shape)
        {
            case lTri:     return 4.0f * std::fabs(ph - 0.5f) - 1.0f;
            case lSine:    return dsp::fastSin01(ph);
            case lSawUp:   return 2.0f * ph - 1.0f;
            case lSawDown: return 1.0f - 2.0f * ph;
            case lSquare:  return ph < 0.5f ? 1.0f : -1.0f;
            case lSH:      return lfoHeld;
            case lSmooth:  { const float t = ph * ph * (3.0f - 2.0f * ph); return lfoPrev + (lfoHeld - lfoPrev) * t; }
            case lNoise:   return lfoHeld;
            default:       return 1.0f;   // DC
        }
    }

    // Render n samples (n <= kControlLen), adding into out.
    void render(const Patch& P, float sr, float* out, int n)
    {
        const float dt = (float)n / sr;

        // ---------------------------------------------------------------- glide
        const float glideMs = slideMs > 0.0f ? slideMs : P.glideMs;
        if (glideMs > 0.5f && curNote != targetNote)
        {
            const float c = 1.0f - std::exp(-dt * 1000.0f / glideMs);
            curNote += (targetNote - curNote) * c;
            if (std::fabs(targetNote - curNote) < 0.001f) curNote = targetNote;
        }
        else curNote = targetNote;

        // ---------------------------------------------------------------- vintage drift (slow random walk)
        if (--driftCount <= 0)
        {
            driftTarget = rng.nextBipolar();
            driftCount = 200 + (int)(rng.nextFloat() * 800.0f);   // ticks: 0.07 .. 0.4 s at 16 samples
        }
        drift += (driftTarget - drift) * 0.004f;

        // ---------------------------------------------------------------- sources (control rate)
        const float fe = fenv.level();
        float at = 0.0f;
        if (P.atMode == kAtPoly)         at = polyAT > P.chanAT ? polyAT : P.chanAT;
        else if (P.atMode == kAtChannel) at = P.chanAT;

        // LFO rate and depth come from the other sources (the LFO cannot modulate itself)
        float mRate = P.kF[dLfoRate] * fe + P.kB[dLfoRate] * lastOscB + P.kA[dLfoRate] * at;
        float lfoDepth = 1.0f;
        if (P.lfoAmtRouted)
            lfoDepth = mpc::clamp(P.kF[dLfoAmt] * fe + P.kB[dLfoAmt] * lastOscB + P.kA[dLfoAmt] * at, 0.0f, 1.0f);
        const float rateOct = mRate * kLfoRateModOct + P.seqMod[sdLfoRate];
        const float hz = P.lfoHz * (rateOct != 0.0f ? fastExp2(rateOct) : 1.0f);
        lfoPh += hz * dt;
        if (lfoPh >= 1.0f)
        {
            lfoPh -= std::floor(lfoPh);
            lfoPrev = lfoHeld;
            if (P.lfoShape == lSH || P.lfoShape == lSmooth) lfoHeld = rng.nextBipolar();
        }
        if (P.lfoShape == lNoise) lfoHeld = rng.nextBipolar();
        lfoOut = lfoShape(P.lfoShape, lfoPh) * lfoDepth;

        float m[kNumDst];
        for (int d = 0; d < kNumDst; ++d) m[d] = P.kF[d] * fe + P.kL[d] * lfoOut + P.kA[d] * at;

        // ---------------------------------------------------------------- pitch
        const float vin = P.vintage;
        const float common = curNote + P.bendSemis + uniOffset + vin * 0.06f * drift;
        const float noteA = common + P.aSemis + vin * 0.12f * vA + P.seqMod[sdAFreq];
        float noteB;
        if (P.bKey) noteB = common + P.bSemis + vin * 0.12f * vB;
        else        noteB = 48.0f + P.bSemis + P.bendSemis + vin * 0.12f * vB;
        noteB += P.seqMod[sdBFreq];
        if (P.bLo) noteB -= 72.0f;
        const float hzA = 440.0f * fastExp2((noteA - 69.0f + m[dAFreq] * kPitchModSemis) / 12.0f);
        const float hzB = 440.0f * fastExp2((noteB - 69.0f + m[dBFreq] * kPitchModSemis) / 12.0f);
        const float incA0 = mpc::clamp(hzA / sr, 1.0e-7f, 0.45f);
        const float incB0 = mpc::clamp(hzB / sr, 1.0e-7f, 0.45f);

        // waves (levels go into the oscillator gains)
        const int nA = (P.aSaw ? 1 : 0) + (P.aPulse ? 1 : 0);
        const int nB = (P.bSaw ? 1 : 0) + (P.bTri ? 1 : 0) + (P.bPulse ? 1 : 0);
        const float normA = nA > 1 ? 0.75f : 1.0f, normB = nB > 1 ? (nB > 2 ? 0.6f : 0.75f) : 1.0f;
        a.gs = P.aSaw ? normA : 0.0f; a.gp = P.aPulse ? normA : 0.0f; a.gt = 0.0f;
        b.gs = P.bSaw ? normB : 0.0f; b.gp = P.bPulse ? normB : 0.0f; b.gt = P.bTri ? normB : 0.0f;
        const float pwA0 = P.aPW + m[dAPW] * kPWMod + P.seqMod[sdAPW], pwB0 = P.bPW + m[dBPW] * kPWMod + P.seqMod[sdBPW];

        // ---------------------------------------------------------------- filter
        const float keyOff = P.keyTrack * (curNote - 60.0f);
        const float envAmt = P.fenv * (1.0f - P.fvel + P.fvel * vel);
        const float cutSemis = keyOff + envAmt * fe * kEnvCutoffSemis + m[dCutoff] * kCutoffModSemis + vin * 4.0f * vCut + P.seqMod[sdCutoff];
        const float cut0 = P.cutoff * fastExp2(cutSemis / 12.0f);
        lad.setResonance(P.res);
        lad.setCutoff(cut0);

        // ---------------------------------------------------------------- VCA target (ramped)
        const float ampBase = (1.0f - P.ampVel + P.ampVel * vel);
        const float fb = mpc::clamp(P.feedback + P.seqMod[sdFeedback], 0.0f, 1.0f);
        const float fbGain = fb * fb * 2.2f, fbDrive = 1.0f + 4.0f * fb;

        const bool audioB = P.audioB;
        const float kBa = P.kB[dAFreq] * kPitchModSemis / 12.0f, kBb = P.kB[dBFreq] * kPitchModSemis / 12.0f;
        const float kBpa = P.kB[dAPW] * kPWMod, kBpb = P.kB[dBPW] * kPWMod;
        const float kBc = P.kB[dCutoff] * kCutoffModSemis / 12.0f, kBamp = P.kB[dAmp];
        const float ampMod0 = m[dAmp];

        for (int i = 0; i < n; ++i)
        {
            const float envA = aenv.process();
            fenv.process();

            // ---- Osc B
            float incB = incB0, incA = incA0;
            if (audioB && kBb != 0.0f) incB = mpc::clamp(incB0 * fastExp2(kBb * lastOscB), 1.0e-7f, 0.45f);
            b.pw = mpc::clamp(pwB0 + kBpb * lastOscB, 0.02f, 0.98f);
            const bool bWrap = b.advance(incB, 1.0f, 0.0f);
            const float yB = b.out();
            lastOscB = yB;

            // ---- Osc A (hard sync to B)
            if (audioB && kBa != 0.0f) incA = mpc::clamp(incA0 * fastExp2(kBa * yB), 1.0e-7f, 0.45f);
            a.pw = mpc::clamp(pwA0 + kBpa * yB, 0.02f, 0.98f);
            if (P.aSync && bWrap)
            {
                const float x = b.ph / incB;                 // samples since B wrapped
                const float xc = mpc::clamp(x, 0.0f, 1.0f);
                a.advance(incA, 1.0f - xc, xc);
                const float before = a.shape(a.ph);
                a.ph = 0.0f;
                a.edge(a.shape(0.0f) - before, xc);
                a.advance(incA, xc, 0.0f);
            }
            else a.advance(incA, 1.0f, 0.0f);
            const float yA = a.out();

            // ---- noise
            float nz = 0.0f;
            if (P.noise > 0.0f)
            {
                const float w = rng.nextBipolar();
                if (P.noiseType == kWhite) nz = w;
                else if (P.noiseType == kPink)
                {
                    pk0 = 0.99886f * pk0 + w * 0.0555179f; pk1 = 0.99332f * pk1 + w * 0.0750759f;
                    pk2 = 0.96900f * pk2 + w * 0.1538520f; pk3 = 0.86650f * pk3 + w * 0.3104856f;
                    pk4 = 0.55000f * pk4 + w * 0.5329522f; pk5 = -0.7616f * pk5 - w * 0.0168980f;
                    nz = (pk0 + pk1 + pk2 + pk3 + pk4 + pk5 + pk6 + w * 0.5362f) * 0.2f;
                    pk6 = w * 0.115926f;
                }
                else { nz = (w - prevWhite) * 0.6f; prevWhite = w; }
                nz *= P.noise;
            }

            // ---- mixer + feedback
            float x = 0.5f * (P.aLevel * yA + P.bLevel * yB + nz);
            if (fbGain > 0.0f) x += fbGain * dsp::fastTanh(fbDrive * fbState);

            // ---- filter (audio-rate cutoff only when Osc B reaches it)
            if (audioB && kBc != 0.0f) lad.setCutoff(cut0 * fastExp2(kBc * yB));
            const float y = lad.process(x);
            fbState = y;

            // ---- VCA
            float g = envA * ampBase;
            float am = ampMod0 + kBamp * yB;
            if (am != 0.0f) g *= mpc::clamp(1.0f + am, 0.0f, 2.0f);
            amp += (g - amp) * 0.25f;   // de-click the control-rate parts
            out[i] += y * amp;
        }
    }
};

} // namespace form4
