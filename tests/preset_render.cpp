// preset_render: load the native build, play every built-in program and report level and CPU.
//
// For each program: a 4-note chord for 2.5 s (mod wheel and aftertouch ramp up), then 1.5 s of
// release. Reports peak / RMS, NaN/Inf, the average and worst block time, and
// writes build/tests/<program>.wav so the presets can be auditioned.
//
//   tests/run.sh   (builds this and runs it)

#include "mpc_vst2_abi.h"

#include <dlfcn.h>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <initializer_list>
#include <string>
#include <vector>
#include <array>

static VstIntPtr host(AEffect*, VstInt32 opcode, VstInt32, VstIntPtr, void*, float)
{
    if (opcode == 1) return 2400;   // audioMasterVersion
    return 0;
}

static void writeWav(const std::string& path, const std::vector<float>& L, const std::vector<float>& R, int sr)
{
    FILE* f = std::fopen(path.c_str(), "wb");
    if (!f) return;
    const uint32_t n = (uint32_t)L.size(), dataBytes = n * 4, riff = 36 + dataBytes, fmtLen = 16, rate = (uint32_t)sr,
                   byteRate = rate * 4;
    const uint16_t pcm = 1, ch = 2, align = 4, bits = 16;
    std::fwrite("RIFF", 1, 4, f); std::fwrite(&riff, 4, 1, f); std::fwrite("WAVEfmt ", 1, 8, f);
    std::fwrite(&fmtLen, 4, 1, f); std::fwrite(&pcm, 2, 1, f); std::fwrite(&ch, 2, 1, f);
    std::fwrite(&rate, 4, 1, f); std::fwrite(&byteRate, 4, 1, f); std::fwrite(&align, 2, 1, f);
    std::fwrite(&bits, 2, 1, f); std::fwrite("data", 1, 4, f); std::fwrite(&dataBytes, 4, 1, f);
    for (uint32_t i = 0; i < n; ++i)
    {
        int16_t s[2] = { (int16_t)std::lround(std::fmax(-1.0f, std::fmin(1.0f, L[i])) * 32767.0f),
                         (int16_t)std::lround(std::fmax(-1.0f, std::fmin(1.0f, R[i])) * 32767.0f) };
        std::fwrite(s, 2, 2, f);
    }
    std::fclose(f);
}

struct Result { double peakDb, rmsDb, loudDb, avgCpu, worstCpu; bool bad; };

// Play a chord for 2.5 s (mod wheel, poly and channel aftertouch ramp up), release, 1.5 s tail.
static Result render(AEffect* fx, const std::vector<int>& notes, const std::string& wav)
{
    const int sr = 44100, block = 128;
    fx->dispatcher(fx, effMainsChanged, 0, 0, nullptr, 0);
    fx->dispatcher(fx, effMainsChanged, 0, 1, nullptr, 0);
    const int total = sr * 4, offAt = (int)(sr * 2.5);
    std::vector<float> L(total), R(total), bl(block), br(block);
    double sumSq = 0, worst = 0, sumT = 0; float peak = 0; bool bad = false; int blocks = 0;
    for (int pos = 0; pos < total; pos += block)
    {
        const int n = std::min(block, total - pos);
        VstMidiEvent ev[24] = {}; int ne = 0;
        auto add = [&](int st, int d1, int d2) { VstMidiEvent& e = ev[ne++]; e.type = kVstMidiType; e.byteSize = sizeof(VstMidiEvent);
            e.midiData[0] = (char)st; e.midiData[1] = (char)d1; e.midiData[2] = (char)d2; };
        if (pos == 0) for (int k : notes) add(0x90, k, 100);
        if (pos < offAt && pos % (block * 16) == 0)
        {
            const int ramp = std::min(127, pos * 127 / offAt);
            add(0xB0, 1, ramp); add(0xA0, notes[0], ramp); add(0xD0, ramp / 2, 0);
        }
        if (pos <= offAt && pos + block > offAt) for (int k : notes) add(0x80, k, 0);
        if (ne)
        {
            struct { VstInt32 numEvents; VstIntPtr reserved; VstEvent* events[24]; } evs;
            evs.numEvents = ne; evs.reserved = 0;
            for (int i = 0; i < ne; ++i) evs.events[i] = (VstEvent*)&ev[i];
            fx->dispatcher(fx, effProcessEvents, 0, 0, &evs, 0);
        }
        float* outs[2] = { bl.data(), br.data() };
        const auto t0 = std::chrono::steady_clock::now();
        fx->processReplacing(fx, nullptr, outs, n);
        const double us = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - t0).count();
        const double pct = us / (1e6 * n / sr) * 100.0;
        sumT += pct; worst = std::max(worst, pct); ++blocks;
        for (int i = 0; i < n; ++i)
        {
            if (!std::isfinite(bl[i]) || !std::isfinite(br[i])) bad = true;
            L[pos + i] = bl[i]; R[pos + i] = br[i];
            peak = std::max(peak, std::max(std::fabs(bl[i]), std::fabs(br[i])));
            sumSq += 0.5 * (bl[i] * bl[i] + br[i] * br[i]);
        }
    }
    double loud = 0;
    const int win = sr * 3 / 10;
    for (int st = 0; st + win <= total; st += win / 4)
    {
        double e = 0; for (int i = st; i < st + win; ++i) e += 0.5 * (L[i] * L[i] + R[i] * R[i]);
        loud = std::max(loud, e / win);
    }
    if (!wav.empty()) writeWav(wav, L, R, sr);
    return { 20 * std::log10(std::max(1e-9f, peak)), 20 * std::log10(std::max(1e-9, std::sqrt(sumSq / total))),
             10 * std::log10(std::max(1e-18, loud)), sumT / blocks, worst, bad };
}

static int findParam(AEffect* fx, const char* name)
{
    for (int i = 0; i < fx->numParams; ++i)
    {
        char buf[64] = {};
        fx->dispatcher(fx, effGetParamName, i, 0, buf, 0);
        if (std::strcmp(buf, name) == 0) return i;
    }
    std::fprintf(stderr, "no parameter %s\n", name);
    std::exit(2);
}

int main(int argc, char** argv)
{
    if (argc < 2) { std::fprintf(stderr, "usage: preset_render <form-4.so> [outdir]\n"); return 1; }
    const std::string outDir = argc > 2 ? argv[2] : "build/tests";
    void* lib = dlopen(argv[1], RTLD_NOW);
    if (!lib) { std::fprintf(stderr, "%s\n", dlerror()); return 1; }
    auto entry = (AEffect* (*)(audioMasterCallback))dlsym(lib, "VSTPluginMain");
    AEffect* fx = entry(host);
    fx->dispatcher(fx, effOpen, 0, 0, nullptr, 0);
    fx->dispatcher(fx, effSetSampleRate, 0, 0, nullptr, 44100.0f);
    fx->dispatcher(fx, effSetBlockSize, 0, 128, nullptr, 0);
    fx->dispatcher(fx, effMainsChanged, 0, 1, nullptr, 0);

    const std::vector<int> chord = { 48, 55, 60, 64 };
    int failures = 0, initProg = 0;
    std::printf("%-16s %8s %8s %8s %9s %8s\n", "program", "peak dB", "rms dB", "loud dB", "avg CPU%", "worst%");
    std::string levels = "{\n";   // build/levels.json for tools/make_presets.py
    const int pVol = findParam(fx, "Volume");
    for (int prog = 0; prog < fx->numPrograms; ++prog)
    {
        char name[64] = {};
        fx->dispatcher(fx, effSetProgram, 0, prog, nullptr, 0);
        fx->dispatcher(fx, effGetProgramName, 0, 0, name, 0);
        if (std::strcmp(name, "Init") == 0) initProg = prog;
        std::string file = name; for (char& c : file) if (c == ' ' || c == '/') c = '_';
        const Result r = render(fx, chord, outDir + "/" + file + ".wav");
        const bool fail = r.bad || r.peakDb >= 0.0 || r.peakDb < -60.0;
        failures += fail;
        std::printf("%-16s %8.1f %8.1f %8.1f %9.2f %8.2f %s\n", name, r.peakDb, r.rmsDb, r.loudDb, r.avgCpu, r.worstCpu, fail ? "FAIL" : "");
        char line[200];
        std::snprintf(line, sizeof(line), "%s  \"%s\": {\"loud\": %.2f, \"peak\": %.2f, \"vol\": %.2f}", prog ? ",\n" : "", name,
                      r.loudDb, r.peakDb, -60.0 + 66.0 * fx->getParameter(fx, pVol));
        levels += line;
    }
    levels += "\n}\n";
    if (FILE* lf = std::fopen((outDir + "/../levels.json").c_str(), "w")) { std::fputs(levels.c_str(), lf); std::fclose(lf); }

    // Feature sweep: extreme settings on top of Init. Must stay finite and audible; peaks are reported.
    struct Case { const char* label; std::vector<std::pair<const char*, float>> set; };   // normalised values
    const std::vector<Case> cases = {
        { "reso 100",        { {"Resonance", 1}, {"Cutoff", 0.4f} } },
        { "feedback 100",    { {"Feedback", 1}, {"Resonance", 0.6f} } },
        { "sync + FM max",   { {"A Sync", 1}, {"A Freq", 1}, {"OscB Amount", 1}, {"D A Freq", 1}, {"D Cutoff", 1}, {"D Amp", 1} } },
        { "all waves + PW",  { {"A Pulse", 1}, {"B Tri", 1}, {"B Pulse", 1}, {"A PW", 0}, {"B PW", 1}, {"Noise", 1} } },
        { "noise violet",    { {"Noise", 1}, {"Noise Type", 1}, {"A Level", 0}, {"B Level", 0} } },
        { "unison 8",        { {"Voice Mode", 1}, {"Uni Voices", 1}, {"Uni Detune", 1}, {"Vintage", 1} } },
        { "chord min9 x8",   { {"Chord", 1}, {"Voices", 1} } },
        { "LFO noise all",   { {"LFO Shape", 0.875f}, {"LFO Bus", 1}, {"LFO Amount", 1}, {"D A PW", 1}, {"D B PW", 1}, {"D Cutoff", 1}, {"D Amp", 1} } },
        { "AT to LFO amt",   { {"AT Amount", 1}, {"AT LFO Amt", 1}, {"AT LFO Rate", 1}, {"LFO Bus", 1}, {"D A Freq", 1}, {"LFO Amount", 0.8f} } },
        { "Lo Freq B",       { {"B Lo Freq", 1}, {"OscB Amount", 0.9f}, {"D Cutoff", 1}, {"D A PW", 1}, {"A Pulse", 1} } },
        { "arp updown x3",   { {"Arp", 1}, {"Arp Mode", 0.4f}, {"Arp Octaves", 1}, {"Arp Repeats", 0.34f} } },
        { "glide unison",    { {"Glide", 0.5f}, {"Voice Mode", 1} } },
        { "bus wheel all",   { {"FEnv Amount", 0}, {"FEnv Bus", 0}, {"W Cutoff", 1}, {"W Amp", 1}, {"W LFO Rate", 1}, {"W LFO Amt", 1} } },
        { "seq acid",        { {"Seq", 1}, {"Seq Pattern", 1.0f / 8}, {"Resonance", 0.7f}, {"Cutoff", 0.3f}, {"Filter Env", 0.8f} } },
        { "seq chords",      { {"Seq", 1}, {"Seq Pattern", 4.0f / 8}, {"Seq Swing", 0.5f} } },
        { "seq oneshot",     { {"Seq", 1}, {"Seq Pattern", 8.0f / 8}, {"Seq Mode", 2.0f / 3} } },
        { "seq continue uni",{ {"Seq", 1}, {"Seq Pattern", 1.0f / 8}, {"Seq Mode", 1.0f / 3}, {"Voice Mode", 1} } },
        { "seq to cutoff",   { {"Seq", 1}, {"Seq Pattern", 5.0f / 8}, {"Seq Dest", 3.0f / 7}, {"Resonance", 0.5f}, {"Cutoff", 0.3f} } },
        { "seq to A freq",   { {"Seq", 1}, {"Seq Pattern", 3.0f / 8}, {"Seq Dest", 1.0f / 7} } },
    };
    std::printf("\nfeature sweep (on Init)\n");
    for (const Case& c : cases)
    {
        fx->dispatcher(fx, effSetProgram, 0, initProg, nullptr, 0);
        for (const auto& kv : c.set) fx->setParameter(fx, findParam(fx, kv.first), kv.second);
        std::string file = std::string("sweep_") + c.label; for (char& ch : file) if (ch == ' ' || ch == '+') ch = '_';
        const Result r = render(fx, chord, outDir + "/" + file + ".wav");
        const bool fail = r.bad || r.peakDb < -60.0 || r.peakDb > 6.0;
        failures += fail;
        std::printf("%-16s %8.1f %8.1f %8.1f %9.2f %8.2f %s\n", c.label, r.peakDb, r.rmsDb, r.loudDb, r.avgCpu, r.worstCpu, fail ? "FAIL" : "");
    }

    // Recording: Rec on, play C4, Eb4, a rest, G4 then Bb4 while G4 is held (a glide step), a tie;
    // Rec off, Seq on (User pattern), hold C3: must sound; the project chunk must hold the steps.
    {
        fx->dispatcher(fx, effSetProgram, 0, initProg, nullptr, 0);
        fx->dispatcher(fx, effMainsChanged, 0, 0, nullptr, 0);
        fx->dispatcher(fx, effMainsChanged, 0, 1, nullptr, 0);
        std::vector<float> bl(128), br(128);
        auto block = [&](std::initializer_list<std::array<int, 3>> evs) {
            VstMidiEvent ev[8] = {}; int ne = 0;
            for (const auto& m : evs) { VstMidiEvent& e = ev[ne++]; e.type = kVstMidiType; e.byteSize = sizeof(VstMidiEvent);
                e.midiData[0] = (char)m[0]; e.midiData[1] = (char)m[1]; e.midiData[2] = (char)m[2]; }
            if (ne) { struct { VstInt32 n; VstIntPtr r; VstEvent* e[8]; } l; l.n = ne; l.r = 0;
                      for (int i = 0; i < ne; ++i) l.e[i] = (VstEvent*)&ev[i];
                      fx->dispatcher(fx, effProcessEvents, 0, 0, &l, 0); }
            float* outs[2] = { bl.data(), br.data() };
            fx->processReplacing(fx, nullptr, outs, 128);
        };
        auto wait = [&](int blocks) { for (int i = 0; i < blocks; ++i) block({}); };
        const int pSeq = findParam(fx, "Seq"), pRec = findParam(fx, "Seq Rec"), pRest = findParam(fx, "Seq Rest"),
                  pTie = findParam(fx, "Seq Tie");
        fx->setParameter(fx, pRec, 1.0f); wait(2);
        block({ { 0x90, 60, 100 } }); wait(20); block({ { 0x80, 60, 0 } }); wait(20);
        block({ { 0x90, 63, 100 } }); wait(20); block({ { 0x80, 63, 0 } }); wait(20);
        fx->setParameter(fx, pRest, 1.0f); wait(2);
        block({ { 0x90, 67, 100 } }); wait(40); block({ { 0x90, 70, 100 } }); wait(5);
        block({ { 0x80, 67, 0 } }); wait(20); block({ { 0x80, 70, 0 } }); wait(5);
        fx->setParameter(fx, pTie, 1.0f); wait(2);
        fx->setParameter(fx, pRec, 0.0f); wait(2);
        fx->setParameter(fx, pSeq, 1.0f); wait(2);
        void* chunk = nullptr;
        const VstIntPtr len = fx->dispatcher(fx, effGetChunk, 0, 0, &chunk, 0);
        const uint8_t* c = (const uint8_t*)chunk;
        int steps = -1, flagsOk = 0;
        for (VstIntPtr i = 0; chunk && i + 8 <= len; ++i)
            if (std::memcmp(c + i, "F4SQ", 4) == 0)
            {
                steps = c[i + 5];
                const uint8_t* st = c + i + 8;   // expect: C4, Eb4, rest, G4, Bb4 (glide), tie
                if (steps == 6 && st[0 * 6 + 2] == 60 && st[1 * 6 + 2] == 63 && st[2 * 6 + 1] == 1 &&
                    st[3 * 6 + 2] == 67 && st[4 * 6 + 1] == 4 && st[4 * 6 + 2] == 70 && st[5 * 6 + 1] == 2) flagsOk = 1;
                break;
            }
        const Result r = render(fx, { 48 }, outDir + "/seq_recorded.wav");
        const bool fail = r.bad || r.peakDb < -40.0 || !flagsOk;
        failures += fail;
        std::printf("%-16s %8.1f %8.1f %8.1f  steps %d %s %s\n", "seq recorded", r.peakDb, r.rmsDb, r.loudDb, steps,
                    flagsOk ? "layout ok" : "layout WRONG", fail ? "FAIL" : "");
    }

    fx->dispatcher(fx, effClose, 0, 0, nullptr, 0);
    std::printf("\n%s (%d failures)\n", failures ? "FAIL" : "PASS", failures);
    return failures ? 1 : 0;
}
