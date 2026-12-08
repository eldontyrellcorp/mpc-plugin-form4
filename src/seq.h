// seq.h - Form-4's step sequencer (phase 2): the pattern data, the built-in patterns, the
// recorder and the player.
//
// A pattern is up to 64 steps. A step holds 1-4 notes (a chord), or is a Rest, or a Tie (the
// previous step's notes keep sounding). A step can carry Glide: its notes slide from the previous
// step's notes without retriggering the envelopes (acid style). The previous step is held
// through its gate when the next step is a Tie or a Glide.
//
// Recording (Seq Rec on): every key that starts within 80 ms of the first key of a step joins
// that step (chords); a key pressed while an earlier key is still held starts a Glide step;
// the Rest / Tie switches append a rest / tie each time they are flipped.
//
// Playback: the key held transposes the pattern relative to its root (the first recorded note,
// C4 for the built-in patterns). Modes: Retrigger (each new key restarts), Continue (new keys only
// transpose), One Shot (plays once from the start), Step (each key plays the next step).
//
// The player is driven like the arpeggiator: the plugin cuts render chunks at samplesToEvent()
// and calls fire(play, release) at the start of each chunk.
//
// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace form4 {

constexpr int kSeqMaxSteps = 64;
constexpr int kSeqMaxNotes = 4;

enum SeqFlag : uint8_t { sfRest = 1, sfTie = 2, sfGlide = 4 };
enum SeqMode { smRetrigger = 0, smContinue, smOneShot, smStep };
enum SeqDest { sdNotes = 0, sdAFreq, sdBFreq, sdCutoff, sdLfoRate, sdAPW, sdBPW, sdFeedback, kNumSeqDest };

struct SeqStep
{
    uint8_t count = 0;                  // notes in the step
    uint8_t flags = 0;
    uint8_t notes[kSeqMaxNotes] = {};   // MIDI notes
};

struct Sequence
{
    int     numSteps = 0;
    int     root = 60;
    SeqStep steps[kSeqMaxSteps];

    void clear() { numSteps = 0; root = 60; }

    // 6 bytes per step after an 8-byte header ("F4SQ", version, steps, root)
    void serialize(std::vector<uint8_t>& out) const
    {
        const uint8_t head[8] = { 'F', '4', 'S', 'Q', 1, (uint8_t)numSteps, (uint8_t)root, 0 };
        out.insert(out.end(), head, head + 8);
        for (int i = 0; i < numSteps; ++i)
        {
            const SeqStep& s = steps[i];
            out.push_back(s.count); out.push_back(s.flags);
            out.insert(out.end(), s.notes, s.notes + kSeqMaxNotes);
        }
    }

    bool deserialize(const uint8_t* d, size_t n)
    {
        if (n < 8 || std::memcmp(d, "F4SQ", 4) != 0 || d[4] != 1) return false;
        const int steps = d[5];
        if (steps > kSeqMaxSteps || n < 8 + (size_t)steps * 6) return false;
        numSteps = steps;
        root = d[6] & 127;
        for (int i = 0; i < steps; ++i)
        {
            const uint8_t* p = d + 8 + 6 * i;
            SeqStep& s = this->steps[i];
            s.count = p[0] > kSeqMaxNotes ? kSeqMaxNotes : p[0];
            s.flags = p[1] & 7;
            for (int k = 0; k < kSeqMaxNotes; ++k) s.notes[k] = p[2 + k] & 127;
        }
        return true;
    }
};

// ------------------------------------------------------------------------------------ patterns
// Built-in patterns, written as text: steps separated by spaces; a step is semitones above C4
// ("0", "-5", "12"), a chord joined with commas ("0,3,7"), "~" before a step makes it a glide,
// "." is a rest and "_" a tie.
inline const std::vector<std::string>& seqPatternNames()
{
    static const std::vector<std::string> v = { "User", "Acid Line", "Octave Bass", "Minor Arp", "Chord Pulse",
                                                "Berlin", "Offbeat", "Stab Riff", "Rise" };
    return v;
}

inline const char* seqPatternText(int i)
{
    static const char* t[] = {
        "",
        "0 0 12 ~10 0 . ~3 5 0 12 _ ~7 0 ~-2 0 ~3",
        "-12 -12 0 -12 . -12 0 . -12 -12 0 -12 -5 . -2 0",
        "0 3 7 12 7 3 0 3 7 10 15 10 7 3 0 -5",
        "0,3,7 _ . 0,3,7 . 0,3,7 _ . 0,3,7 . 0,3,7 . -2,2,5 _ -2,2,5 .",
        "0 12 7 3 0 12 7 3 -2 10 5 2 -2 10 5 2",
        ". 0 . 0 . 0 . 12 . 0 . 0 . 7 . 10",
        "0,7 . . 0,7 . . 3,10 . . 3,10 . 5,12 _ . 2,9 .",
        "0 2 3 5 7 8 10 12 14 15 17 19 20 22 24 _",
    };
    return (i >= 0 && i < (int)(sizeof(t) / sizeof(t[0]))) ? t[i] : "";
}

inline Sequence parsePattern(const char* text)
{
    Sequence s;
    s.root = 60;
    const char* p = text;
    while (*p && s.numSteps < kSeqMaxSteps)
    {
        while (*p == ' ') ++p;
        if (!*p) break;
        SeqStep st;
        if (*p == '.') { st.flags = sfRest; ++p; }
        else if (*p == '_') { st.flags = sfTie; ++p; }
        else
        {
            if (*p == '~') { st.flags = sfGlide; ++p; }
            while (*p && *p != ' ')
            {
                char* end = nullptr;
                const long v = std::strtol(p, &end, 10);
                if (end == p) { ++p; continue; }
                if (st.count < kSeqMaxNotes) st.notes[st.count++] = (uint8_t)(60 + v);
                p = end;
                if (*p == ',') ++p;
            }
        }
        s.steps[s.numSteps++] = st;
    }
    return s;
}

// ------------------------------------------------------------------------------------ recorder
class SeqRecorder
{
public:
    void begin(Sequence& s) { s.clear(); held_ = 0; open_ = false; }

    void keyDown(Sequence& s, int note, uint64_t now, float sr)
    {
        const bool joins = open_ && (double)(now - stepStart_) < 0.08 * sr && s.numSteps > 0 &&
                           s.steps[s.numSteps - 1].count < kSeqMaxNotes;
        if (joins)
        {
            SeqStep& st = s.steps[s.numSteps - 1];
            st.notes[st.count++] = (uint8_t)note;
        }
        else if (s.numSteps < kSeqMaxSteps)
        {
            if (s.numSteps == 0) s.root = note;
            SeqStep st;
            st.count = 1;
            st.notes[0] = (uint8_t)note;
            st.flags = held_ > 0 && s.numSteps > 0 ? sfGlide : 0;
            s.steps[s.numSteps++] = st;
            stepStart_ = now;
            open_ = true;
        }
        ++held_;
    }

    void keyUp() { if (held_ > 0) --held_; }

    void append(Sequence& s, uint8_t flag)
    {
        open_ = false;
        if (s.numSteps >= kSeqMaxSteps) return;
        if (flag == sfTie && s.numSteps == 0) return;   // nothing to tie to
        SeqStep st;
        st.flags = flag;
        s.steps[s.numSteps++] = st;
    }

private:
    int held_ = 0;
    bool open_ = false;
    uint64_t stepStart_ = 0;
};

// ------------------------------------------------------------------------------------ player
class SeqPlayer
{
public:
    void configure(int mode, float stepSamples, float gate, float swing, bool latch)
    {
        mode_ = mode;
        stepSamples_ = stepSamples < 16.0f ? 16.0f : stepSamples;
        gate_ = gate; swing_ = swing;
        latch_ = latch;
    }

    void reset() { running_ = false; physical_ = 0; offPending_ = false; sounding_ = false; pos_ = 0; }
    bool running() const { return running_; }
    int  transpose() const { return transpose_; }
    float velocity() const { return vel_; }
    int  key() const { return key_; }

    // gridSamples: samples to the next grid line when the transport runs, else -1
    void keyDown(const Sequence& s, int note, float vel, float gridSamples)
    {
        ++physical_;
        transpose_ = note - s.root;
        vel_ = vel;
        key_ = note;
        if (s.numSteps == 0) return;
        if (mode_ == smStep)
        {
            running_ = true;
            stepByKey_ = true;    // play the next step now (the position carries on between keys)
            return;
        }
        // Continue: a key pressed while the pattern runs only transposes it
        if (!running_ || mode_ != smContinue)
        {
            running_ = true;
            pos_ = 0;
            stepIndex_ = 0;
            toStep_ = gridSamples >= 0.0f ? gridSamples : 0.0f;
        }
    }

    template <class Release> void keyUp(Release&& release)
    {
        if (physical_ > 0) --physical_;
        if (physical_ > 0 || latch_) return;
        stop(release);
    }

    template <class Release> void stop(Release&& release)
    {
        if (sounding_) release();
        sounding_ = false;
        offPending_ = false;
        running_ = false;
    }

    template <class Release> void allOff(Release&& release) { stop(release); physical_ = 0; }

    int samplesToEvent() const
    {
        if (!running_) return 1 << 30;
        float t = (mode_ == smStep && !stepByKey_) ? 1e9f : toStep_;
        if (offPending_ && toOff_ < t) t = toOff_;
        return t <= 0.0f ? 0 : (t > 1e8f ? (1 << 30) : (int)std::ceil(t));
    }

    void advance(int n)
    {
        if (!running_) return;
        toStep_ -= (float)n;
        if (offPending_) toOff_ -= (float)n;
    }

    // play(notes, count, glide) starts a step; release() ends whatever the sequencer is playing.
    template <class Play, class Release> void fire(const Sequence& s, Play&& play, Release&& release)
    {
        if (!running_) return;
        if (offPending_ && toOff_ <= 0.0f)
        {
            if (sounding_) release();
            sounding_ = false;
            offPending_ = false;
        }
        const bool stepDue = mode_ == smStep ? stepByKey_ : toStep_ <= 0.0f;
        if (!stepDue) return;
        if (s.numSteps == 0) { stop(release); return; }
        if (mode_ == smOneShot && pos_ >= s.numSteps)
        {
            if (sounding_) release();
            sounding_ = false;
            running_ = false;
            return;
        }
        const int idx = pos_ % s.numSteps;
        const SeqStep& st = s.steps[idx];
        const SeqStep& next = s.steps[(idx + 1) % s.numSteps];
        const bool lastOneShot = mode_ == smOneShot && idx == s.numSteps - 1;

        if (st.flags & sfRest)
        {
            if (sounding_) release();
            sounding_ = false;
        }
        else if (st.flags & sfTie)
        {
            // keep the previous notes sounding
        }
        else if (st.count > 0)
        {
            const bool glide = (st.flags & sfGlide) && sounding_;
            if (sounding_ && !glide) release();
            play(st.notes, (int)st.count, glide);
            sounding_ = true;
        }
        ++pos_;
        if (pos_ >= s.numSteps && mode_ != smOneShot) pos_ = 0;

        const float len = stepSamples_ * ((stepIndex_ & 1) ? 1.0f - swing_ : 1.0f + swing_);
        ++stepIndex_;
        if (mode_ == smStep) { stepByKey_ = false; toStep_ = 0.0f; }
        else
        {
            toStep_ += len;
            if (toStep_ < 1.0f) toStep_ = 1.0f;
        }
        // hold through the gate when the next step continues this one (tie / glide)
        const bool legatoNext = !lastOneShot && (next.flags & (sfTie | sfGlide)) && !(next.flags & sfRest);
        if (sounding_ && !legatoNext)
        {
            toOff_ = len * gate_;
            if (toOff_ < 1.0f) toOff_ = 1.0f;
            if (toOff_ > len - 1.0f) toOff_ = len - 1.0f;
            offPending_ = true;
        }
        else offPending_ = false;
    }

private:
    int   mode_ = smRetrigger;
    float stepSamples_ = 5512.5f, gate_ = 0.6f, swing_ = 0.0f;
    bool  latch_ = false;
    bool  running_ = false, offPending_ = false, sounding_ = false, stepByKey_ = false;
    int   physical_ = 0, pos_ = 0, transpose_ = 0, key_ = 60;
    uint32_t stepIndex_ = 0;
    float vel_ = 0.8f;
    float toStep_ = 0.0f, toOff_ = 0.0f;
};

} // namespace form4
