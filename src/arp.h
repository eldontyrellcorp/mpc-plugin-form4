// arp.h - Form-4's arpeggiator (adapted from Chimera's).
//
// Held keys are collected here instead of going to the voices; the arp plays them back in steps
// of `Arp Rate` at the MPC's tempo (120 BPM when the host gives none). Its clock starts with the
// first key; when the MPC transport is playing the first step waits for the next grid line.
//
// Modes: Up, Down, Up-Down, Random, Played (key order), Chord (all keys every step).
// Octaves 1-3 repeat the pattern an octave higher each time; Repeats plays every note n times.
// Hold: Off; Latch (releasing keys keeps them, new keys add to the set); Relatch (the first key
// pressed after all were released starts a new set).
//
// The plugin cuts its render chunks at samplesToEvent() and calls fire() at the start of each
// chunk; fire() calls on(note, velocity, key) / off(note). `key` is the held key the note came
// from (poly aftertouch on that key accents the note).
//
// SPDX-License-Identifier: GPL-3.0-only

#pragma once

#include <cmath>
#include <cstdint>
#include <cstring>

namespace form4 {

enum ArpMode { apUp = 0, apDown, apUpDown, apRandom, apPlayed, apChord, kNumArpModes };
enum ArpHold { ahOff = 0, ahLatch, ahRelatch };

class Arpeggiator
{
public:
    static constexpr int kMaxKeys = 16;

    void configure(int mode, float stepSamples, int octaves, int repeats, float gate, float swing, int hold)
    {
        mode_ = mode < 0 || mode >= kNumArpModes ? apUp : mode;
        stepSamples_ = stepSamples < 16.0f ? 16.0f : stepSamples;
        octaves_ = octaves < 1 ? 1 : (octaves > 3 ? 3 : octaves);
        repeats_ = repeats < 1 ? 1 : (repeats > 4 ? 4 : repeats);
        gate_ = gate; swing_ = swing;
        if (hold == ahOff && hold_ != ahOff && physical_ == 0) numKeys_ = 0;   // Hold switched off, no key down
        hold_ = hold;
    }

    void reset() { numKeys_ = 0; physical_ = 0; numSounding_ = 0; running_ = false; offPending_ = false; }

    bool running() const { return running_; }

    // gridSamples: samples to the next grid line if the transport is playing, else -1.
    void keyDown(int note, float vel, float gridSamples)
    {
        if (hold_ == ahRelatch && physical_ == 0 && numKeys_ > 0) numKeys_ = 0;   // a new latched set
        ++physical_;
        for (int i = 0; i < numKeys_; ++i) if (keys_[i].note == note) { keys_[i].vel = vel; return; }
        if (numKeys_ < kMaxKeys) keys_[numKeys_++] = { note, vel, order_++ };
        if (!running_)
        {
            running_ = true;
            pos_ = 0; rep_ = 0; stepIndex_ = 0;
            toStep_ = gridSamples >= 0.0f ? gridSamples : 0.0f;
        }
    }

    template <class Off> void keyUp(int note, Off&& off)
    {
        if (physical_ > 0) --physical_;
        if (hold_ != ahOff) return;
        for (int i = 0; i < numKeys_; ++i)
            if (keys_[i].note == note)
            {
                std::memmove(keys_ + i, keys_ + i + 1, sizeof(Key) * (size_t)(numKeys_ - i - 1));
                --numKeys_;
                break;
            }
        if (numKeys_ == 0) stop(off);
    }

    template <class Off> void stop(Off&& off)
    {
        for (int i = 0; i < numSounding_; ++i) off(sounding_[i]);
        numSounding_ = 0;
        offPending_ = false;
        running_ = false;
    }

    template <class Off> void allOff(Off&& off) { stop(off); numKeys_ = 0; physical_ = 0; }

    int samplesToEvent() const
    {
        if (!running_) return 1 << 30;
        float t = toStep_;
        if (offPending_ && toOff_ < t) t = toOff_;
        return t <= 0.0f ? 0 : (int)std::ceil(t);
    }

    void advance(int n)
    {
        if (!running_) return;
        toStep_ -= (float)n;
        if (offPending_) toOff_ -= (float)n;
    }

    template <class On, class Off> void fire(On&& on, Off&& off)
    {
        if (!running_) return;
        if (offPending_ && toOff_ <= 0.0f)
        {
            for (int i = 0; i < numSounding_; ++i) off(sounding_[i]);
            numSounding_ = 0;
            offPending_ = false;
        }
        if (toStep_ > 0.0f) return;
        for (int i = 0; i < numSounding_; ++i) off(sounding_[i]);
        numSounding_ = 0;
        if (numKeys_ > 0) playStep(on);
        const float len = stepSamples_ * ((stepIndex_ & 1) ? 1.0f - swing_ : 1.0f + swing_);
        ++stepIndex_;
        toStep_ += len;
        if (toStep_ < 1.0f) toStep_ = 1.0f;
        toOff_ = len * gate_;
        if (toOff_ < 1.0f) toOff_ = 1.0f;
        if (toOff_ > len - 1.0f) toOff_ = len - 1.0f;
        offPending_ = numSounding_ > 0;
    }

private:
    struct Key { int note; float vel; uint32_t order; };

    template <class On> void playStep(On&& on)
    {
        Key sorted[kMaxKeys];
        std::memcpy(sorted, keys_, sizeof(Key) * (size_t)numKeys_);
        const bool byOrder = mode_ == apPlayed;
        for (int i = 1; i < numKeys_; ++i)
        {
            Key k = sorted[i];
            int j = i - 1;
            while (j >= 0 && (byOrder ? sorted[j].order > k.order : sorted[j].note > k.note)) { sorted[j + 1] = sorted[j]; --j; }
            sorted[j + 1] = k;
        }
        const int n = numKeys_, len = n * octaves_;
        const uint32_t p = pos_;
        if (++rep_ >= repeats_) { rep_ = 0; ++pos_; }   // each position plays `repeats` times
        if (mode_ == apChord)
        {
            const int oct = (int)(p % (uint32_t)octaves_);
            for (int i = 0; i < n; ++i) emit(sorted[i].note + 12 * oct, sorted[i].vel, sorted[i].note, on);
            return;
        }
        int k = 0;
        switch (mode_)
        {
            case apUp: case apPlayed: k = (int)(p % (uint32_t)len); break;
            case apDown:              k = len - 1 - (int)(p % (uint32_t)len); break;
            case apUpDown:
            {
                if (len == 1) { k = 0; break; }
                const int cyc = 2 * len - 2;
                const int q = (int)(p % (uint32_t)cyc);
                k = q < len ? q : cyc - q;
                break;
            }
            default:
                if (rep_ != 1 && repeats_ > 1) { k = lastRandom_; break; }   // repeats of a random note
                rng_ = rng_ * 1664525u + 1013904223u;
                k = (int)((rng_ >> 8) % (uint32_t)len);
                lastRandom_ = k;
                break;
        }
        if (k >= len) k = len - 1;
        emit(sorted[k % n].note + 12 * (k / n), sorted[k % n].vel, sorted[k % n].note, on);
    }

    template <class On> void emit(int note, float vel, int key, On&& on)
    {
        if (note > 127 || numSounding_ >= kMaxKeys) return;
        on(note, vel, key);
        sounding_[numSounding_++] = note;
    }

    Key      keys_[kMaxKeys] = {};
    int      numKeys_ = 0, physical_ = 0;
    uint32_t order_ = 0, pos_ = 0, stepIndex_ = 0, rng_ = 0x2545F491u;
    int      rep_ = 0, lastRandom_ = 0;
    int      sounding_[kMaxKeys] = {};
    int      numSounding_ = 0;
    int      mode_ = apUp, octaves_ = 1, repeats_ = 1, hold_ = ahOff;
    float    stepSamples_ = 5512.5f, gate_ = 0.5f, swing_ = 0.0f;
    bool     running_ = false, offPending_ = false;
    float    toStep_ = 0.0f, toOff_ = 0.0f;
};

} // namespace form4
