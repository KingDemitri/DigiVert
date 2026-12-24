// Digivert — engine: 16 tracks (8 audio, 4 bus, 3 send, 1 mix), source machines, voices, sequencer, routing. No JUCE.
#pragma once
#include "Params.h"
#include "Dsp.h"
#include "Fx.h"
#include "Wavetable.h"
#include <atomic>
#include <array>
#include <cstring>
#include <string>

namespace dv {

// ---------------- samples and instruments ----------------
struct Sample {
    std::vector<float> L, R; double sr = 48000;
    std::vector<int> onsets;        // transient positions (found once at load, used by BEAT stretch and slice transient detection)
    std::vector<float> onsetStrength;
    int len() const { return (int)L.size(); }
};
using SamplePtr = std::shared_ptr<const Sample>;

// Find transients: log-energy rise over ~5 ms hops of a high-passed mono copy, picked as local peaks over an adaptive threshold.
inline void analyseSample(Sample& s) {
    s.onsets.clear(); s.onsetStrength.clear();
    const int n = s.len(); if (n < 2048) { s.onsets.push_back(0); s.onsetStrength.push_back(1); return; }
    const int hop = std::max(64, (int)(s.sr * 0.005));
    const int frames = n / hop; std::vector<float> e((size_t)frames, 0.0f), flux((size_t)frames, 0.0f);
    float prevIn = 0, hp = 0;
    const float* R = s.R.empty() ? s.L.data() : s.R.data();
    for (int f = 0; f < frames; ++f) {
        double acc = 0;
        for (int i = f * hop; i < (f + 1) * hop; ++i) { const float x = 0.5f * (s.L[(size_t)i] + R[i]); hp = 0.95f * (hp + x - prevIn); prevIn = x; acc += (double)hp * hp; }
        e[(size_t)f] = (float)std::log10(acc / hop + 1e-10);
    }
    for (int f = 1; f < frames; ++f) flux[(size_t)f] = std::max(0.0f, e[(size_t)f] - e[(size_t)f - 1]) + std::max(0.0f, (f >= 2 ? e[(size_t)f] - e[(size_t)f - 2] : 0.0f)) * 0.5f;
    s.onsets.push_back(0); s.onsetStrength.push_back(10);
    int last = -1000;
    for (int f = 2; f < frames - 1; ++f) {
        float mean = 0; int c = 0; for (int k = std::max(0, f - 20); k <= std::min(frames - 1, f + 4); ++k) { mean += flux[(size_t)k]; ++c; }
        mean /= (float)std::max(1, c);
        const float v = flux[(size_t)f];
        if (v > 0.35f && v > mean * 1.8f && v >= flux[(size_t)f - 1] && v >= flux[(size_t)f + 1] && f - last >= 10) {
            // move back to the quiet point just before the rise
            int pos = (f - 1) * hop; if (pos < 0) pos = 0;
            s.onsets.push_back(pos); s.onsetStrength.push_back(v); last = f;
        }
    }
}

inline int zeroCross(const Sample& s, double pos, int win) {
    const int n = s.len(); int p = (int)pos; if (n < 3) return 0; p = std::max(1, std::min(n - 2, p));
    const float* R = s.R.empty() ? s.L.data() : s.R.data();
    auto v = [&](int i) { return s.L[(size_t)i] + R[i]; };
    for (int d = 0; d <= win; ++d) {
        for (int sg = -1; sg <= 1; sg += 2) { const int i = p + d * sg; if (i < 1 || i >= n - 1) continue; if ((v(i - 1) <= 0) != (v(i) <= 0)) return i; }
    }
    return p;
}

struct Region { SamplePtr own; const Sample* s = nullptr; int root = 60; double st = 0, en = -1, ls = -1, le = -1; bool loop = false; float xfadeSec = 0; float lorand = -1, hirand = -1;
                float gain = 1.0f, tune = 0.0f; };   // per-sample level (linear) and tune (semitones), set in the instrument editor
struct Layer { int lo = 0, hi = 127; int rr = 0; std::vector<Region> regs; };
struct Zone { int root = 60; std::vector<Layer> layers; };
struct Instrument { std::vector<Zone> zones; std::string name; bool subtracks = false; bool loopRel = false; };   // loopRel: loops keep going after the key is released
using InstPtr = std::shared_ptr<const Instrument>;

// ---------------- sequencer data ----------------
// Trig conditions: 0 none, 1 FILL, 2 !FILL, 3 PRE, 4 !PRE, 5 NEI, 6 !NEI, 7 1ST, 8 !1ST, then A:B (B 2..8), then !A:B.
struct CondTable { int a[80], b[80]; bool neg[80]; int count = 9;
    CondTable() { for (int neg2 = 0; neg2 < 2; ++neg2) for (int B = 2; B <= 8; ++B) for (int A = 1; A <= B; ++A) { a[count] = A; b[count] = B; neg[count] = neg2; ++count; } } };
inline const CondTable& conds() { static CondTable t; return t; }

constexpr uint8_t NONE8 = 255;
struct Step {
    uint8_t kind = 0;               // 0 empty, 1 note trig, 2 lock trig
    uint8_t notes[4] = {NONE8, NONE8, NONE8, NONE8}; // NONE8 in notes[0] = use the NOTE param
    uint8_t vel = NONE8, len = NONE8, prob = NONE8, cond = 0;
    int8_t micro = 0;               // -23..23 (24ths of a step)
    uint8_t rtrg = 0, rtim = 12, rvel = 128;   // rvel stored +128 (-127..127)
    uint8_t nLocks = 0; uint16_t lockId[MAX_LOCKS] = {}; float lockVal[MAX_LOCKS] = {};
    bool empty() const { return kind == 0; }
    float* findLock(int id) { for (int i = 0; i < nLocks; ++i) if (lockId[i] == id) return &lockVal[i]; return nullptr; }
    const float* findLock(int id) const { for (int i = 0; i < nLocks; ++i) if (lockId[i] == id) return &lockVal[i]; return nullptr; }
    bool setLock(int id, float v) { if (auto* p = findLock(id)) { *p = v; return true; } if (nLocks >= MAX_LOCKS) return false; lockId[nLocks] = (uint16_t)id; lockVal[nLocks++] = v; return true; }
    void clearLock(int id) { for (int i = 0; i < nLocks; ++i) if (lockId[i] == id) { lockId[i] = lockId[nLocks - 1]; lockVal[i] = lockVal[nLocks - 1]; --nLocks; return; } }
};
inline const float kSpeeds[7] = {0.125f, 0.25f, 0.5f, 0.75f, 1.0f, 1.5f, 2.0f};
inline const char* kSpeedNames[7] = {"1/8X", "1/4X", "1/2X", "3/4X", "1X", "3/2X", "2X"};
inline const float kRetrigDiv[17] = {1, 2, 3, 4, 5, 6, 8, 10, 12, 16, 20, 24, 32, 40, 48, 64, 80}; // rate 1/x, 1/16 = one per step
// Pulse Gate patterns (FX slot 1 and 2): gate strength per step, 0 = closed. INIT = every other step at full strength.
#define DV_PG_INIT {127,0,127,0,127,0,127,0,127,0,127,0,127,0,127,0}
struct TrackSeq { uint16_t length = 16; uint8_t speed = 4; Step steps[MAX_STEPS]; uint8_t pulse[2][16] = {DV_PG_INIT, DV_PG_INIT}; };
// Slice points as fractions of the sample (so they still fit when a step locks another sample)
struct SliceSet { int n = 0; float st[MAX_SLICES] = {}, en[MAX_SLICES] = {}, lp[MAX_SLICES] = {}; };
// Pattern-level settings (stage 5): PAGE SETUP change/reset, pattern mutes, CHORD/SCALE setup (all stored in the pattern on Tonverk)
struct PatHdr {
    uint16_t change = 0;     // steps (at 1X) before a cued/chained pattern takes over; 0 = AUTO (the longest track)
    uint16_t reset = 0;      // steps before every track restarts; 0 = INF
    uint16_t mute = 0;       // PATTERN mute mode: tracks muted in this pattern only
    uint8_t chordOn = 0, guide = 0, root = 0, scale = 0, shape = 0, unused = 0;   // unused: patterns are compared and hashed as bytes, so no byte may stay unset. shape 0 = MAJ (chromatic) / 1-3-5 (scales)
};
struct Pattern {
    TrackSeq t[NUM_TRACKS]; float swing = 50;      // swing 50..80 %
    Step sub[8][NUM_SUB][MAX_STEPS];               // subtrack lanes (share the track's length and speed)
    SliceSet slices[8];                            // Slice machine points per audio track
    PatHdr hdr;
};
// AUTO change length: the longest track, in 1X steps
inline int patternChangeSteps(const Pattern& p) {
    if (p.hdr.change > 0) return p.hdr.change;
    double mx = 1; for (const auto& ts : p.t) mx = std::max(mx, (double)ts.length / kSpeeds[ts.speed]);
    return std::max(1, (int)std::ceil(mx - 1e-6));
}

// ---------------- banks: 8 x 16 patterns, each = kit (every track's sound) + sequence ----------------
constexpr int NUM_SLOTS = 128;
struct KitData { float base[NUM_TRACKS][NUM_P]; float sub[8][NUM_SUB][NUM_P]; };
// A pattern slot as the audio thread keeps it: the kit plus only the steps that hold something (a full Pattern is ~2 MB).
struct PatSlot {
    KitData kit;
    float swing = 50; uint16_t len[NUM_TRACKS] = {}; uint8_t spd[NUM_TRACKS] = {}; uint8_t pulse[NUM_TRACKS][2][16] = {};
    SliceSet slices[8]; PatHdr hdr;
    std::vector<uint32_t> keys; std::vector<Step> steps;   // key = lane << 8 | step; lanes 0-15 main, 16 + t*8 + s subtracks
    int changeSteps = 16;
};
inline void packPattern(const Pattern& p, PatSlot& s) {
    s.swing = p.swing; s.hdr = p.hdr; s.keys.clear(); s.steps.clear();
    for (int t = 0; t < NUM_TRACKS; ++t) { s.len[t] = p.t[t].length; s.spd[t] = p.t[t].speed; std::memcpy(s.pulse[t], p.t[t].pulse, sizeof(s.pulse[t]));
        for (int k = 0; k < MAX_STEPS; ++k) if (!p.t[t].steps[k].empty()) { s.keys.push_back((uint32_t)(t << 8 | k)); s.steps.push_back(p.t[t].steps[k]); } }
    for (int t = 0; t < 8; ++t) { s.slices[t] = p.slices[t];
        for (int sb = 0; sb < NUM_SUB; ++sb) for (int k = 0; k < MAX_STEPS; ++k) if (!p.sub[t][sb][k].empty()) { s.keys.push_back((uint32_t)((16 + t * 8 + sb) << 8 | k)); s.steps.push_back(p.sub[t][sb][k]); } }
    s.changeSteps = patternChangeSteps(p);
}
// blank = a default Pattern kept for this (copying it is much faster than constructing 20 000 steps)
inline void unpackPattern(const PatSlot& s, Pattern& p, const Pattern& blank) {
    std::memcpy((void*)&p, (const void*)&blank, sizeof(Pattern));
    p.swing = s.swing; p.hdr = s.hdr;
    for (int t = 0; t < NUM_TRACKS; ++t) { p.t[t].length = (uint16_t)std::max(1, std::min<int>(MAX_STEPS, s.len[t])); p.t[t].speed = (uint8_t)std::min<int>(6, s.spd[t]); std::memcpy(p.t[t].pulse, s.pulse[t], sizeof(s.pulse[t])); }
    for (int t = 0; t < 8; ++t) p.slices[t] = s.slices[t];
    for (size_t i = 0; i < s.keys.size(); ++i) { const int lane = (int)(s.keys[i] >> 8), k = (int)(s.keys[i] & 255);
        if (lane < 16) p.t[lane].steps[k] = s.steps[i]; else { const int l = lane - 16; if (l < 64) p.sub[l / 8][l % 8][k] = s.steps[i]; } }
}
// clear the sequence only (an empty pattern keeps the kit you came from)
inline void clearSequence(Pattern& p, const Pattern& blank) { std::memcpy((void*)&p, (const void*)&blank, sizeof(Pattern)); }

// ---------------- songs and chains ----------------
struct SongRow { uint8_t pat = 0, label = 0; uint16_t reps = 1, len = 0, mute = 0; uint8_t muteSet = 0; };   // len 0 = the pattern's CHANGE
constexpr int MAX_ROWS = 256, NUM_SONGS = 16, MAX_CHAIN = 64;
struct PlayList { int n = 0; bool loop = true; SongRow rows[MAX_ROWS]; };
inline const char* kRowLabels[16] = {"---", "INTRO", "VERSE", "PRE", "CHORUS", "BUILD", "DROP", "BREAK", "BRIDGE", "HOOK", "FILL", "OUTRO", "A", "B", "C", "D"};
enum Transition { TR_SEQ, TR_JUMP, TR_START, TR_TEMP };
inline const char* kTransNames[4] = {"SEQUENTIAL", "DIRECT JUMP", "DIRECT START", "TEMP JUMP"};

// ---------------- arpeggiator, chord/scale, Euclidean tables ----------------
inline const char* kArpModes[6] = {"OFF", "TRUE", "UP", "DOWN", "CYCLE", "RAND"};
inline const float kArpDiv[10] = {0.25f, 0.5f, 2.0f / 3.0f, 1.0f, 4.0f / 3.0f, 2.0f, 8.0f / 3.0f, 4.0f, 8.0f, 16.0f};   // in 1X steps (1/16)
inline const char* kArpDivNames[10] = {"1/64", "1/32", "1/16T", "1/16", "1/8T", "1/8", "1/4T", "1/4", "1/2", "1 BAR"};
inline const char* kEopNames[4] = {"OR", "XOR", "AND", "SUB"};
inline const char* kGuideNames[4] = {"OFF", "LIGHT", "SNAP", "FILTER"};
inline const char* kNoteNames[12] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B"};
// Tonverk manual appendix C (36 scales); intervals are the standard ones for each name. bit k = semitone k above the root.
struct ScaleDef { const char* name; uint16_t bits; };
constexpr uint16_t SB(std::initializer_list<int> l) { uint16_t b = 0; for (int i : l) b = (uint16_t)(b | (1u << i)); return b; }
inline const ScaleDef kScales[36] = {
    {"CHROMATIC", 0x0FFF}, {"IONIAN (MAJOR)", SB({0,2,4,5,7,9,11})}, {"DORIAN", SB({0,2,3,5,7,9,10})}, {"PHRYGIAN", SB({0,1,3,5,7,8,10})},
    {"LYDIAN", SB({0,2,4,6,7,9,11})}, {"MIXOLYDIAN", SB({0,2,4,5,7,9,10})}, {"AEOLIAN (MINOR)", SB({0,2,3,5,7,8,10})}, {"LOCRIAN", SB({0,1,3,5,6,8,10})},
    {"PENTATONIC MINOR", SB({0,3,5,7,10})}, {"PENTATONIC MAJOR", SB({0,2,4,7,9})}, {"MELODIC MINOR", SB({0,2,3,5,7,9,11})}, {"HARMONIC MINOR", SB({0,2,3,5,7,8,11})},
    {"WHOLE TONE", SB({0,2,4,6,8,10})}, {"BLUES", SB({0,3,5,6,7,10})}, {"COMBO MINOR", SB({0,2,3,5,7,8,9,10,11})}, {"PERSIAN", SB({0,1,4,5,6,8,11})},
    {"IWATO", SB({0,1,5,6,10})}, {"IN-SEN", SB({0,1,5,7,10})}, {"HIRAJOSHI", SB({0,2,3,7,8})}, {"PELOG", SB({0,1,3,7,8})},
    {"PHRYGIAN DOMINANT", SB({0,1,4,5,7,8,10})}, {"WHOLE-HALF DIM", SB({0,2,3,5,6,8,9,11})}, {"HALF-WHOLE DIM", SB({0,1,3,4,6,7,9,10})}, {"SPANISH", SB({0,1,3,4,5,6,8,10})},
    {"MAJOR LOCRIAN", SB({0,2,4,5,6,8,10})}, {"SUPER LOCRIAN", SB({0,1,3,4,6,8,10})}, {"DORIAN b2", SB({0,1,3,5,7,9,10})}, {"LYDIAN AUGMENTED", SB({0,2,4,6,8,9,11})},
    {"LYDIAN DOMINANT", SB({0,2,4,6,7,9,10})}, {"DOUBLE HARMONIC MAJ", SB({0,1,4,5,7,8,11})}, {"LYDIAN #2 #6", SB({0,3,4,6,7,10,11})}, {"ULTRAPHRYGIAN", SB({0,1,3,4,7,8,9})},
    {"HUNGARIAN MINOR", SB({0,2,3,6,7,8,11})}, {"ORIENTAL", SB({0,1,4,5,6,9,10})}, {"IONIAN #2 #5", SB({0,3,4,5,8,9,11})}, {"LOCRIAN bb3 bb7", SB({0,1,2,5,6,8,9})}};
// CHROMATIC scale: chord TYPE (semitones; up to 4 notes, like a trig). Elektron names only a few (MAJ, MIN, MIN7, MAJ7, DIM); the rest is our own list.
struct ChordDef { const char* name; int8_t iv[4]; };
inline const ChordDef kChordTypes[18] = {
    {"MAJ", {0,4,7,-1}}, {"MIN", {0,3,7,-1}}, {"SUS2", {0,2,7,-1}}, {"SUS4", {0,5,7,-1}}, {"DIM", {0,3,6,-1}}, {"AUG", {0,4,8,-1}}, {"5", {0,7,12,-1}},
    {"MAJ6", {0,4,7,9}}, {"MIN6", {0,3,7,9}}, {"MAJ7", {0,4,7,11}}, {"MIN7", {0,3,7,10}}, {"DOM7", {0,4,7,10}}, {"MIN7b5", {0,3,6,10}}, {"DIM7", {0,3,6,9}},
    {"mMAJ7", {0,3,7,11}}, {"ADD9", {0,4,7,14}}, {"mADD9", {0,3,7,14}}, {"7SUS4", {0,5,7,10}}};
// other scales: diatonic SHAPE as scale degrees (1-3-5 = root, third, fifth of the scale). Elektron shows 1-3-5 and 1-3-5-7; the rest is our own list.
inline const ChordDef kChordShapes[12] = {
    {"1-3-5", {1,3,5,-1}}, {"1-3-5-7", {1,3,5,7}}, {"1-3", {1,3,-1,-1}}, {"1-5", {1,5,-1,-1}}, {"1-3-5-8", {1,3,5,8}}, {"1-5-8", {1,5,8,-1}},
    {"1-2-5", {1,2,5,-1}}, {"1-4-5", {1,4,5,-1}}, {"1-3-7", {1,3,7,-1}}, {"1-3-5-9", {1,3,5,9}}, {"1-5-9", {1,5,9,-1}}, {"1-4-7", {1,4,7,-1}}};
inline int numShapes(int scale) { return scale == 0 ? 18 : 12; }
inline const char* shapeName(int scale, int shape) { return scale == 0 ? kChordTypes[std::max(0, std::min(17, shape))].name : kChordShapes[std::max(0, std::min(11, shape))].name; }
inline bool inScale(int note, int root, int scale) { const int k = ((note - root) % 12 + 12) % 12; return (kScales[std::max(0, std::min(35, scale))].bits >> k) & 1; }
// GUIDE SNAP: nearest note in the scale (ties go down)
inline int snapToScale(int note, int root, int scale) { for (int d = 0; d < 12; ++d) { if (inScale(note - d, root, scale)) return note - d; if (inScale(note + d, root, scale)) return note + d; } return note; }
// Notes the CHORD/SCALE setup makes from one played key (up to 4). Returns how many; 0 = the key is filtered out.
inline int chordNotes(int note, const PatHdr& h, int out[4]) {
    const int root = h.root % 12, sc = std::max(0, std::min(35, (int)h.scale));
    int played = note;
    if (h.guide == 3 && sc != 0 && !inScale(note, root, sc)) return 0;
    if (h.guide == 2 && sc != 0) played = snapToScale(note, root, sc);
    if (!h.chordOn) { out[0] = played; return 1; }
    int n = 0; out[n++] = played;
    if (sc == 0) { const auto& c = kChordTypes[std::min<int>(17, h.shape)]; for (int i = 1; i < 4; ++i) if (c.iv[i] >= 0) out[n++] = played + c.iv[i]; }
    else {
        int base = played; while (!inScale(base, root, sc) && base > 0) --base;        // added notes come from the nearest lower scale note
        int deg[64]; int nd = 0; for (int o = 0; o < 3; ++o) for (int k = 0; k < 12; ++k) if (inScale(base + o * 12 + k, root, sc) && nd < 64) deg[nd++] = base + o * 12 + k;
        const auto& c = kChordShapes[std::min<int>(11, h.shape)];
        for (int i = 1; i < 4; ++i) if (c.iv[i] >= 1 && c.iv[i] - 1 < nd) out[n++] = deg[c.iv[i] - 1] + (played - base);
    }
    for (int i = 0; i < n; ++i) out[i] = std::max(0, std::min(127, out[i]));
    return n;
}
// Euclidean generator: P pulses spread over L steps (hit on step 1), rotated by rot steps.
inline bool eucHit(int j, int P, int L, int rot) { if (P <= 0 || L <= 0) return false; P = std::min(P, L); const int jj = (((j - rot) % L) + L) % L; return (jj * P) % L < P; }

// JP-8000 supersaw curves (Szabo 2010): detune amount vs knob (0..1 -> 0..1, slow until the last 10%), main and copy levels vs MIX.
inline float jpDetuneCurve(float x) {
    static const double c[12] = {10028.7312891634, -50818.8652045924, 111363.4808729368, -138150.6761080548, 106649.6679158292, -53046.9642751875,
                                 17019.9518580080, -3425.0836591318, 404.2703938388, -24.1878824391, 0.6717417634, 0.0030115596};
    double y = 0; for (double k : c) y = y * x + k; return (float)std::max(0.0, std::min(1.0, y));
}
inline float jpCenterGain(float m) { return -0.55366f * m + 0.99785f; }
inline float jpSideGain(float m) { return m <= 0 ? 0.0f : (-0.73764f * m * m + 1.2841f * m + 0.044372f) * std::min(1.0f, m * 16.0f); }   // MIX 0 = main only (Elektron manual)

// ---------------- voice ----------------
struct Grain { double pos = 0; double inc = 1; int age = 0, len = 1, atk = 1, rel = 1; float fade = 1, fadeStep = 0; bool on = false; };
struct Voice {
    bool active = false, gate = false, rev = false; int note = 60; float vel = 1; uint32_t age = 0;
    double pos = 0; float pitch = 0, pitchTarget = 0; int gateLeft = -1;  // -1 = held until note-off
    Env amp, fenv, menv; Lfo l1, l2;
    SVF mm[2], bwH[2], bwL[2]; float srrHold[2] = {0, 0}; int srrCnt = 0;
    float gL = 0, gR = 0, fadeOut = 1;
    // source
    int mach = 0, sub = -1, slot = 0; uint32_t gen = 0; const Sample* smp = nullptr;
    const Instrument* inst = nullptr; uint32_t instGen = 0;
    float regGain = 1.0f, regTune = 0.0f;
    bool fixedRegion = false, loopWhileGate = false; double rs = 0, re = 0, rls = 0, rle = 0; int rplay = 0; float rxf = 0; float rootSemis = 0;
    bool noteTransposes = true;
    // granular (Stretch / Stretcher) and Werp
    double head = 0, prevStart = 0; bool headDone = false; int spawnIn = 0; Grain gr[4]; int nextOnset = 0;
    int segK = 0, segT = 0, segPeriod = 1; double segStart = 0, segPos = 0, segSpan = 1;
    float vibPh = 0, vibT = 0; float choke = 1, chokeStep = 0;
    // unison (sample players): one read position per unison voice
    double upos[8] = {}; uint8_t uDone = 0;
    // Grainer
    struct GGrain { double pos = 0, inc = 1; int age = 0, len = 1, atk = 1, rel = 1; float gl = 1, gr = 1; bool on = false; };
    GGrain gg[8]; double gHead = 0, gNext = 0;
    // wavetable machines: osc phases per unison voice (Wavefinder osc 1-2; Waveswarmer main + 6 swarm), animation, noise
    struct Anim { float t = 0, ph = 0, r0 = 0, r1 = 0, out = 0; };
    double oph[2][8] = {}; double swPh[6][8] = {}; float phLfo[6] = {}; Anim anim[2];
    float prevPos[2] = {-1, -1}, prevLev[2] = {0, 0}, prevMix = 0, prevDt = 0; float nzLp = 0, nzHp = 0, nmz = 0;
    // machine filter (Grainer, Stretcher)
    Biquad shLo[2], shHi[2]; SVF ma[2], mb[2];
    // Digitakt II COMB-/COMB+ filter machines
    static constexpr int COMBN = 4096; int combW = 0; float combLp[2] = {0, 0};   // the delay lines live in Engine::combMem
};

struct Engine {
    // ---- shared state (UI writes, audio reads)
    std::atomic<float> base[NUM_TRACKS][NUM_P];
    std::atomic<float> subBase[8][NUM_SUB][NUM_P];
    std::atomic<bool> fill{false};
    // sample pool + instruments: the message thread owns them; the audio thread only reads raw pointers.
    std::atomic<const Sample*> pool[POOL]; std::atomic<uint32_t> poolGen[POOL];
    std::atomic<const Instrument*> inst[8]; std::atomic<uint32_t> instGen[8];
    std::atomic<const Wavetable*> wtPool[WTPOOL];                         // wavetable pool (same hand-off rules as samples)
    SamplePtr poolOwn[POOL]; InstPtr instOwn[8]; WtPtr wtOwn[WTPOOL];       // message thread only
    struct Retired { std::shared_ptr<const void> p; int ticks = 0; };
    std::vector<Retired> graveyard;                                         // message thread only

    // ---- audio-thread state
    float sr = 48000; int maxBlock = 512; float curBpm = 120;
    Pattern pat;                         // audio copy (UI pushes a new copy)
    float ovl[NUM_TRACKS][NUM_P];        // current parameter locks (NaN = none)
    float subOvl[8][NUM_SUB][NUM_P];
    Voice voices[8][MAX_VOICES];
    FxSlot fx[NUM_TRACKS][2];
    FxSlot fxAlt[8];                               // second FX 1 for subtracks routed to "FX 1" only (runs only when one is)
    std::atomic<int> lastZone[8];                  // the zone / subtrack the last note picked (instrument editor FOLLOW KEY)
    // recorder tap: the processor points this at its buffer; process() copies track recTap's output (post FX, pre level) into it
    int recTap = -1; float* recDst[2] = {nullptr, nullptr}; long long recCap = 0, recWrite = 0;
    bool liveTrig[NUM_TRACKS] = {};
    Lfo xlfo[NUM_TRACKS][2]; float xmod[NUM_TRACKS][20] = {};   // FX LFOs and their offsets: [0..15] FX knobs, [16..18] sends
    Lfo trackLfo[8][2];
    bool lastCond[NUM_TRACKS] = {}, hadCond[NUM_TRACKS] = {};
    bool lastCondSub[8][NUM_SUB] = {}, hadCondSub[8][NUM_SUB] = {};
    long long lastPlayedK[NUM_TRACKS]; long long lastPlayedKSub[8][NUM_SUB]; uint32_t ageCounter = 0;
    uint16_t rrPos[8][128][16] = {}; int8_t rrDir[8][128][16] = {};
    std::vector<float> buf;              // scratch: per track stereo, buses, sends, outs, sub injection, voice scratch
    float* trk[NUM_TRACKS][2]; float* outs[NUM_OUTS][2]; float* inj[8][3][2]; bool altUsedAny[8] = {}; float* vbuf[2];
    double lastSeqPos = -1; bool wasPlaying = false; Rng rng;

    // ---- stage 5: pattern banks, chains/songs, mutes (shared state)
    std::atomic<const PatSlot*> slots[NUM_SLOTS]; std::shared_ptr<const PatSlot> slotOwn[NUM_SLOTS];   // slotOwn: message thread only
    std::atomic<int> cue{-1}, transMode{TR_SEQ}, seqMode{0}, forceSlot{-1}, playingSlot{0}, songRow{-1}, songRep{0};
    std::atomic<uint32_t> switchCount{0};          // odd while the audio thread is swapping a kit in (seqlock for the message thread)
    std::atomic<int> globalMute{0};                // GLOBAL mute mode (project)
    std::atomic<bool> songEnded{false};
    std::atomic<float> rowProgress{0};
    PlayList playList;                             // audio copy of the chain or song (processor pushes it)
    std::unique_ptr<Pattern> blank;
    // ---- audio-thread sequencing state
    int curSlot = 0, tempReturn = -1; double patStartM = 0, seqBase = 0, expectM = -1e18; bool seqSilent = false; uint16_t effMute = 0;
    // ---- arpeggiator (audio tracks) and live chord memory
    struct Arp { uint8_t note[16] = {}; int gate[16] = {}; float vel[16] = {}; int n = 0; bool run = false; double wait = 0; int step = 0, idx = 0, oct = 0; };
    Arp arp[8];
    uint8_t chordMap[8][128][4];
    float ctl[8][4] = {};
    std::unique_ptr<float[]> combMem = std::unique_ptr<float[]>(new float[(size_t)8 * MAX_VOICES * 2 * Voice::COMBN]());   // comb filter delay lines, one pair per voice
    float* combOf(const Voice& v, int c) { const size_t i = (size_t)(&v - &voices[0][0]); return combMem.get() + (i * 2 + (size_t)c) * Voice::COMBN; }                          // per audio track: pitch bend (-1..1), aftertouch, mod wheel, breath (0..1) from FL
    struct EucCache { int key[6] = {-1, -1, -1, -1, -1, -1}; uint64_t bits[4] = {}; };
    EucCache euc[NUM_TRACKS];

    static float defVal(int t, int p) {
        if (t == 12 && p == FX1T) return FX_CHORUS; if (t == 13 && p == FX1T) return FX_DELAY; if (t == 14 && p == FX1T) return FX_REVERB;
        if (t == 13 && p == F1A) return 16; if (t == 13 && p == F1D) return 50;
        if (t == 14 && p == F1B) return 80; if (t == 14 && p == F1C) return 90; if (t == 14 && p == F1D) return 70;
        if (t == 12 && p == F1A) return 70; if (t == 12 && p == F1B) return 30; if (t == 12 && p == F1D) return 100;
        if (p == SLOT) return t < 8 ? (float)(t + 1) : 0.0f;
        return kParams[p].def;
    }
    void resetParams() {
        for (int t = 0; t < NUM_TRACKS; ++t) for (int p = 0; p < NUM_P; ++p) base[t][p].store(defVal(t, p));
        for (auto& tt : subBase) for (auto& ss : tt) for (int p = 0; p < NUM_P; ++p) ss[p].store(kParams[p].def);
    }
    Engine() {
        resetParams(); clearLocks();
        for (auto& k : lastPlayedK) k = -1000000;
        for (auto& a : lastPlayedKSub) for (auto& k : a) k = -1000000;
        for (int i = 0; i < POOL; ++i) { pool[i].store(nullptr); poolGen[i].store(0); }
        for (int t = 0; t < 8; ++t) { inst[t].store(nullptr); instGen[t].store(0); }
        for (auto& w : wtPool) w.store(nullptr);
        for (auto& sl : slots) sl.store(nullptr);
        blank = std::make_unique<Pattern>();
        std::memset(chordMap, NONE8, sizeof(chordMap));
    }
    void clearLocks() { for (auto& t : ovl) for (auto& v : t) v = std::nanf(""); for (auto& a : subOvl) for (auto& b : a) for (auto& v : b) v = std::nanf(""); }

    void prepare(float sampleRate, int block) {
        sr = sampleRate; maxBlock = std::max(block, 32);
        buf.assign((size_t)(NUM_TRACKS + NUM_OUTS + 24 + 1) * 2 * (size_t)maxBlock, 0.0f);
        float* p = buf.data();
        for (int t = 0; t < NUM_TRACKS; ++t) for (int c = 0; c < 2; ++c) { trk[t][c] = p; p += maxBlock; }
        for (int o = 0; o < NUM_OUTS; ++o) for (int c = 0; c < 2; ++c) { outs[o][c] = p; p += maxBlock; }
        for (int t = 0; t < 8; ++t) for (int k = 0; k < 3; ++k) for (int c = 0; c < 2; ++c) { inj[t][k][c] = p; p += maxBlock; }
        for (int c = 0; c < 2; ++c) { vbuf[c] = p; p += maxBlock; }
        for (int t = 0; t < NUM_TRACKS; ++t) for (int s = 0; s < 2; ++s) fx[t][s].prepare(sr, t < 8 ? 2.0f : 4.0f);
        for (auto& f : fxAlt) f.prepare(sr, 2.0f);
        for (auto& z : lastZone) z.store(-1);
        for (auto& tv : voices) for (auto& v : tv) v = Voice();
    }

    // ---------------- pool / instrument hand-off (message thread) ----------------
    void retire(std::shared_ptr<const void> p) { if (p) graveyard.push_back({std::move(p), 0}); }
    void setPoolSample(int slot, SamplePtr s) {
        if (slot <= 0 || slot >= POOL) return;
        retire(poolOwn[slot]); poolOwn[slot] = std::move(s);
        pool[slot].store(poolOwn[slot].get()); poolGen[slot].fetch_add(1);
    }
    void setInstrument(int t, InstPtr in) {
        if (t < 0 || t >= 8) return;
        retire(instOwn[t]); instOwn[t] = std::move(in);
        inst[t].store(instOwn[t].get()); instGen[t].fetch_add(1);
    }
    void setWavetable(int slot, WtPtr w) {
        if (slot <= 0 || slot >= WTPOOL) return;
        retire(wtOwn[slot]); wtOwn[slot] = std::move(w); wtPool[slot].store(wtOwn[slot].get());
    }
    void setSlot(int i, std::shared_ptr<const PatSlot> sp) {
        if (i < 0 || i >= NUM_SLOTS) return;
        retire(slotOwn[i]); slotOwn[i] = std::move(sp); slots[i].store(slotOwn[i].get());
    }
    // call ~10x a second from the message thread: frees retired data once no audio block can still be using it
    void collectGarbage() { for (auto& r : graveyard) ++r.ticks; graveyard.erase(std::remove_if(graveyard.begin(), graveyard.end(), [](const Retired& r) { return r.ticks > 30; }), graveyard.end()); }
    // stage-1 helper (tests, kit): put a sample in pool slot t+1 and point the track at it
    void setTrackSample(int t, SamplePtr s) { setPoolSample(t + 1, std::move(s)); base[t][SLOT].store((float)(t + 1)); }

    // ---------------- parameter access ----------------
    inline float pv(int t, int p) const { const float o = ovl[t][p]; return o == o ? o : base[t][p].load(std::memory_order_relaxed); }
    inline float vp(const Voice& v, int t, int p) const {
        if (v.sub >= 0 && perSub(p)) { const float o = subOvl[t][v.sub][p]; return o == o ? o : subBase[t][v.sub][p].load(std::memory_order_relaxed); }
        return pv(t, p);
    }
    inline float spv(int t, int s, int p) const { const float o = subOvl[t][s][p]; return o == o ? o : subBase[t][s][p].load(std::memory_order_relaxed); }
    int machineOf(int t) const { return t < 8 ? std::max(0, std::min(M_COUNT - 1, (int)base[t][MACH].load(std::memory_order_relaxed))) : 0; }

    static constexpr int MAXMOD = 3 + 24;   // mod env, LFO 2, LFO 1, then 6 track-setup sources x 4
    struct Mods { int n = 3; int dst[MAXMOD] = {-1, -1, -1}; float amt[MAXMOD] = {0, 0, 0}; };
    inline float mp(const Voice& vo, int t, int p, const Mods& m) const {
        float v = vp(vo, t, p);
        for (int i = 0; i < m.n; ++i) if (m.dst[i] == p) v += m.amt[i] * (kParams[p].hi - kParams[p].lo) * 0.5f;
        return clampf(v, kParams[p].lo, kParams[p].hi);
    }

    // ---------------- instruments: zone / layer / round robin ----------------
    const Region* pickRegion(int t, const Instrument& in, int zoneIdx, float vel) {
        if (zoneIdx < 0 || zoneIdx >= (int)in.zones.size()) return nullptr;
        const Zone& z = in.zones[(size_t)zoneIdx]; if (z.layers.empty()) return nullptr;
        const int v = (int)std::round(vel * 127.0f); int li = -1, best = 1 << 20;
        for (int i = 0; i < (int)z.layers.size(); ++i) { const Layer& L = z.layers[(size_t)i];
            if (v >= L.lo && v <= L.hi) { li = i; break; }
            const int d = v < L.lo ? L.lo - v : v - L.hi; if (d < best) { best = d; li = i; } }
        const Layer& L = z.layers[(size_t)li]; const int n = (int)L.regs.size(); if (n == 0) return nullptr;
        if (n == 1) return &L.regs[0];
        if (L.regs[0].lorand >= 0) { const float r = rng.next(); for (auto& rg : L.regs) if (r >= rg.lorand && r < rg.hirand) return &rg; return &L.regs[(size_t)n - 1]; }
        const int zi = std::min(zoneIdx, 127), lk = li & 15; uint16_t& pos = rrPos[t][zi][lk]; int8_t& dir = rrDir[t][zi][lk];
        int idx = 0;
        switch (L.rr) {
            default: case 0: idx = pos % n; pos = (uint16_t)((pos + 1) % n); break;
            case 1: { if (dir == 0) dir = 1; idx = pos % n; int np = (int)pos + dir; if (np >= n) { dir = -1; np = n - 2; } if (np < 0) { dir = 1; np = std::min(1, n - 1); } pos = (uint16_t)np; break; }
            case 2: idx = (n - 1) - (pos % n); pos = (uint16_t)((pos + 1) % n); break;
            case 3: idx = std::min(n - 1, (int)(rng.next() * n)); break;
            case 4: { idx = std::min(n - 1, (int)(rng.next() * (n - 1))); if (idx >= pos % n) ++idx; idx = std::min(idx, n - 1); pos = (uint16_t)idx; break; }
        }
        return &L.regs[(size_t)idx];
    }

    // ---------------- voices ----------------
    Voice* allocVoice(int t, int note, int poly, bool mono, int sub) {
        if (sub >= 0) return &voices[t][sub];
        Voice* v = nullptr;
        if (mono) {
            v = &voices[t][0];
            for (int i = 1; i < MAX_VOICES; ++i) if (voices[t][i].active) voices[t][i].gate = false, voices[t][i].amp.release();
            return v;
        }
        if (pv(t, REUSE) >= 0.5f) for (int i = 0; i < poly; ++i) if (voices[t][i].active && voices[t][i].note == note) return &voices[t][i];
        for (int i = 0; i < poly; ++i) if (!voices[t][i].active) return &voices[t][i];
        uint32_t best = UINT32_MAX; for (int i = 0; i < poly; ++i) if (voices[t][i].age < best) { best = voices[t][i].age; v = &voices[t][i]; }
        return v;
    }

    bool arpOn(int t) const { return t >= 0 && t < 8 && (int)pv(t, ARPM) > 0 && machineOf(t) != M_SUB; }
    // Notes from the sequencer and from MIDI: the arpeggiator takes them when it is on, otherwise they play.
    void noteOn(int t, int note, float vel, int gateSamples, bool fromSeq, int sub = -1) {
        if (sub < 0 && arpOn(t)) { if (!fromSeq) liveTrig[t] = true; arpAdd(t, note, vel, gateSamples); return; }
        playNote(t, note, vel, gateSamples, fromSeq, sub);
    }
    void arpAdd(int t, int note, float vel, int gate) {
        Arp& a = arp[t];
        for (int i = 0; i < a.n; ++i) if (a.note[i] == note) { a.gate[i] = gate; a.vel[i] = vel; return; }
        if (a.n >= 16) { for (int i = 0; i < 15; ++i) { a.note[i] = a.note[i + 1]; a.gate[i] = a.gate[i + 1]; a.vel[i] = a.vel[i + 1]; } a.n = 15; }
        a.note[a.n] = (uint8_t)note; a.gate[a.n] = gate; a.vel[a.n] = vel; ++a.n;
        if (!a.run) { a.run = true; a.wait = 0; a.step = 0; a.idx = 0; a.oct = 0; }   // the first key starts the arpeggio straight away
    }
    void arpRemove(int t, int note) {
        Arp& a = arp[t];
        for (int i = 0; i < a.n; ++i) if (a.note[i] == note && a.gate[i] < 0) { for (int j = i; j < a.n - 1; ++j) { a.note[j] = a.note[j + 1]; a.gate[j] = a.gate[j + 1]; a.vel[j] = a.vel[j + 1]; } --a.n; return; }
    }
    double arpTickSamples(int t, float bpm) const {
        const int sp = std::max(0, std::min(9, (int)pv(t, ASPD)));
        return (double)kArpDiv[sp] * 60.0 / bpm / 4.0 / kSpeeds[pat.t[t].speed] * sr;
    }
    // one arpeggiator step: pick the next note (by MODE), add the octave and this step's offset, play it unless the step is muted
    void arpTick(int t, float bpm) {
        Arp& a = arp[t];
        const int mode = (int)pv(t, ARPM);
        if (mode <= 0 || a.n == 0) { a.run = false; a.n = mode <= 0 ? 0 : a.n; return; }
        int ord[16]; const int n = a.n; for (int i = 0; i < n; ++i) ord[i] = i;
        if (mode == 2 || mode == 4) std::sort(ord, ord + n, [&](int x, int y) { return a.note[x] < a.note[y]; });
        if (mode == 3) std::sort(ord, ord + n, [&](int x, int y) { return a.note[x] > a.note[y]; });
        const int cyc = mode == 4 ? std::max(1, 2 * n - 2) : n;
        if (a.idx >= cyc) a.idx = 0;
        int pick;
        if (mode == 5) pick = ord[std::min(n - 1, (int)(rng.next() * n))];
        else if (mode == 4 && a.idx >= n) pick = ord[2 * n - 2 - a.idx]; else pick = ord[std::min(a.idx, n - 1)];
        const int alen = std::max(1, std::min(16, (int)pv(t, ALEN))), st = a.step % alen;
        const int mutes = (int)pv(t, AMSK);
        if (!((mutes >> st) & 1)) {
            const int note = std::max(0, std::min(127, (int)a.note[pick] + 12 * a.oct + (int)pv(t, AO1 + st)));
            const float nl = pv(t, ANLN);
            const double tick = arpTickSamples(t, bpm);
            const int gate = nl >= 128 ? (int)tick : std::max(1, (int)(nl / 8.0f * 60.0f / bpm / 4.0f / kSpeeds[pat.t[t].speed] * sr));
            playNote(t, note, a.vel[pick], gate, true);
        }
        a.step = (a.step + 1) % alen;
        if (++a.idx >= cyc) { a.idx = 0; a.oct = (a.oct + 1) % std::max(1, std::min(4, (int)pv(t, ARNG))); }
    }
    // Live MIDI (FL piano roll) on an audio track goes through the pattern's CHORD/SCALE setup first.
    void liveNoteOn(int t, int note, float vel) {
        int nn[4]; const int k = (machineOf(t) == M_SUB) ? (nn[0] = note, 1) : chordNotes(note, pat.hdr, nn);
        for (int i = 0; i < 4; ++i) chordMap[t][note][i] = i < k ? (uint8_t)nn[i] : NONE8;
        for (int i = 0; i < k; ++i) noteOn(t, nn[i], vel, -1, false);
    }
    void liveNoteOff(int t, int note) {
        for (int i = 0; i < 4; ++i) { const int m = chordMap[t][note][i]; if (m == NONE8) continue; chordMap[t][note][i] = NONE8;
            bool still = false; for (int q = 0; q < 128 && !still; ++q) for (int j = 0; j < 4; ++j) if (chordMap[t][q][j] == m) { still = true; break; }
            if (still) continue;                                       // another held key still makes this note
            arpRemove(t, m); noteOff(t, m); }
    }
    void playNote(int t, int note, float vel, int gateSamples, bool fromSeq, int sub = -1) {
        if (!fromSeq && t >= 0 && t < NUM_TRACKS) liveTrig[t] = true;   // notes you play (FL piano roll, keyboard) restart FX LFOs, Pulse Gate etc. too
        (void)fromSeq;
        const int mach = machineOf(t);
        if (mach == M_SUB && sub < 0) { for (int s = 0; s < NUM_SUB; ++s) if (kSubNotes[s] == note) { sub = s; break; } if (sub < 0) return; }
        if (mach != M_SUB) sub = -1;
        Voice probe; probe.sub = sub;
        // which sample?
        const Sample* smp = nullptr; int slot = 0; uint32_t gen = 0; const Instrument* in = nullptr; uint32_t ig = 0; const Region* reg = nullptr;
        float subLock = -1.0f;
        if (mach == M_SUB && sub >= 0) { const float sl = subOvl[t][sub][SLOT]; if (std::isfinite(sl) && sl >= 1.0f) subLock = sl; }
        if (subLock >= 1.0f) {   // a sample lock on a subtrack trig plays that pool sample instead of the subtrack's own
            slot = std::min(POOL - 1, (int)std::lround(subLock)); smp = pool[slot].load(std::memory_order_acquire); gen = poolGen[slot].load(); if (!smp || smp->len() < 4) return;
            in = inst[t].load(std::memory_order_acquire); ig = instGen[t].load();
        } else if (mach == M_MULTI || mach == M_SUB) {
            in = inst[t].load(std::memory_order_acquire); ig = instGen[t].load(); if (!in) return;
            int zi = -1;
            if (mach == M_SUB) zi = sub;
            else { int best = 1 << 20; for (int i = 0; i < (int)in->zones.size(); ++i) { const int d = std::abs(in->zones[(size_t)i].root - note); if (d < best) { best = d; zi = i; } } }
            reg = pickRegion(t, *in, zi, vel); if (!reg || !reg->s || reg->s->len() < 4) return;
            smp = reg->s; lastZone[t].store(zi);
        } else if (isWtMachine(mach)) {
            const int w1 = (int)std::round(pv(t, WT1)), w2 = (int)std::round(pv(t, WT2));
            const bool has1 = w1 > 0 && w1 < WTPOOL && wtPool[w1].load(), has2 = mach == M_WAVEFINDER && w2 > 0 && w2 < WTPOOL && wtPool[w2].load();
            if (!has1 && !has2) return;
            smp = &emptySample();
        } else {
            slot = (int)std::round(pv(t, SLOT)); if (slot <= 0 || slot >= POOL) return;
            smp = pool[slot].load(std::memory_order_acquire); gen = poolGen[slot].load(); if (!smp || smp->len() < 4) return;
        }
        const int poly = std::max(1, (int)pv(t, POLY)), pmode = effPmode(t, mach);
        const bool mono = mach == M_STRETCHER || ((pmode >= 2 || poly == 1) && sub < 0);
        // choke groups (subtracks)
        if (sub >= 0) { const int cg = (int)spv(t, sub, CHOKE); if (cg > 0) for (int s = 0; s < NUM_SUB; ++s) if (s != sub && (int)spv(t, s, CHOKE) == cg && voices[t][s].active) { voices[t][s].chokeStep = 1.0f / (0.004f * sr); } }
        Voice* v = allocVoice(t, note, poly, mono, sub);
        if (mono && sub < 0 && pmode == 3 && v->active && v->gate && v->smp == smp) { // legato: glide, no retrigger
            v->note = note; v->pitchTarget = (float)note; if (pv(t, PORT) < 0.5f) v->pitch = (float)note;
            v->gateLeft = gateSamples; return;
        }
        const bool wasActive = v->active;
        const float prevPitch = v->pitch;
        v->active = true; v->gate = true; v->note = note; v->vel = vel; v->age = ++ageCounter; v->gateLeft = gateSamples; v->fadeOut = 1;
        v->sub = sub; v->mach = mach; v->smp = smp; v->slot = slot; v->gen = gen; v->inst = in; v->instGen = ig;
        v->choke = 1; v->chokeStep = 0; v->vibPh = 0; v->vibT = 0;
        v->regGain = reg ? reg->gain : 1.0f; v->regTune = reg ? reg->tune : 0.0f;
        v->pitchTarget = (float)note; v->pitch = (wasActive && vp(*v, t, PORT) >= 0.5f && mono) ? prevPitch : (float)note;
        const int len = smp->len(); const int play = (int)vp(*v, t, PLAY);
        v->rev = (play == 1 || play == 3); v->fixedRegion = false; v->loopWhileGate = false; v->noteTransposes = true; v->rootSemis = 60;
        v->rplay = play; v->rxf = vp(*v, t, XFAD) / 127.0f;
        auto setRegion = [&](double a, double b, double la, double lb) { v->fixedRegion = true; v->rs = std::max(0.0, a); v->re = std::min((double)len - 1, b); if (v->re < v->rs + 8) v->re = std::min((double)len - 1, v->rs + 8);
            v->rls = clampd(la, v->rs, v->re - 4); v->rle = clampd(lb, v->rls + 4, v->re); };
        if (mach == M_MULTI && reg) {
            v->rootSemis = (float)reg->root;
            const double en = reg->en > 0 ? reg->en : len - 1;
            setRegion(reg->st, en, reg->ls >= 0 ? reg->ls : reg->st, reg->le > 0 ? reg->le : en);
            v->rplay = reg->loop ? 2 : 0; v->rev = false; v->loopWhileGate = reg->loop && !in->loopRel;
            const double ll = v->rle - v->rls; v->rxf = ll > 0 ? (float)clampd(reg->xfadeSec * smp->sr / (ll * 0.5), 0.0, 1.0) : 0.0f;
        } else if (mach == M_SUB && !reg) {   // sample-locked subtrack trig: the whole pool sample, START/END etc. apply
            v->noteTransposes = false;
        } else if (mach == M_SUB && reg) {
            v->noteTransposes = false;
            const double en = reg->en > 0 ? reg->en : len - 1; const double L = en - reg->st;
            setRegion(reg->st + vp(*v, t, STRT) / 127.0 * L, reg->st + vp(*v, t, ENDP) / 127.0 * L, reg->st + vp(*v, t, LSTR) / 127.0 * L, reg->st + vp(*v, t, LEND) / 127.0 * L);
            if (play < 2 && reg->loop) { v->rplay = 2; v->loopWhileGate = !in->loopRel; v->rls = reg->ls >= 0 ? reg->ls : v->rls; v->rle = reg->le > 0 ? reg->le : v->rle; }
        } else if (mach == M_SLICE || mach == M_GRID) {
            int count = 0; double st = 0, en = len - 1, lp = 0;
            const int sl = (int)std::round(vp(*v, t, SLICE)), sn = std::max(1, (int)std::round(vp(*v, t, SLEN)));
            if (mach == M_GRID) count = std::max(2, (int)std::round(vp(*v, t, GRID)));
            else count = std::max(1, pat.slices[t].n);
            int first = sl > 0 ? sl - 1 : ((note - 24) % count + count) % count;
            if (sl == 0) v->noteTransposes = false;
            first = std::min(first, count - 1); const int last = std::min(count - 1, first + sn - 1);
            if (mach == M_GRID) {
                const int win = (int)(smp->sr * 0.003);
                st = first == 0 ? 0 : zeroCross(*smp, (double)first / count * len, win);
                en = last == count - 1 ? len - 1 : zeroCross(*smp, (double)(last + 1) / count * len, win);
                lp = st;
            } else if (pat.slices[t].n > 0) {
                const SliceSet& ss = pat.slices[t];
                st = ss.st[first] * (len - 1); en = ss.en[last] * (len - 1); lp = ss.lp[first] * (len - 1);
            }
            setRegion(st, en, lp, en);
        }
        // granular / werp start
        v->headDone = false; v->spawnIn = 0; v->segK = 0; v->segT = 0; v->segPeriod = 1;
        for (auto& g : v->gr) g.on = false;
        v->nextOnset = 0;
        // Grainer / wavetable machines
        for (auto& g : v->gg) g.on = false;
        v->gHead = 0; v->gNext = 0;
        for (auto& a : v->anim) { a.t = 0; a.ph = 0; a.r0 = rng.next(); a.r1 = rng.next(); a.out = 0; }
        v->prevPos[0] = v->prevPos[1] = -1; v->uDone = 0;
        if (isWtMachine(mach)) {
            const bool randPh = mach == M_WAVEFINDER ? pv(t, OPHS) >= 0.5f : false;
            const int rt = (int)pv(t, WRTG);                // Waveswarmer: 0 off, 1 main, 2 swarm, 3 all
            // Wavefinder: RESET starts every oscillator at phase 0, RAND at a random phase.
            // Waveswarmer: RTRG picks which oscillators restart at 0; the others keep running (random on the first note).
            const bool resetMain = mach == M_WAVEFINDER ? !randPh : (rt == 1 || rt == 3), resetSwarm = rt >= 2;
            for (int o = 0; o < 2; ++o) for (int u = 0; u < 8; ++u) {
                if (mach == M_WAVEFINDER || o == 0) { if (resetMain) v->oph[o][u] = 0.0; else if (randPh || !wasActive) v->oph[o][u] = rng.next(); }
            }
            if (mach == M_WAVESWARMER) for (int k = 0; k < 6; ++k) for (int u = 0; u < 8; ++u) { if (resetSwarm) v->swPh[k][u] = 0.0; else if (!wasActive) v->swPh[k][u] = rng.next(); }
            for (int k = 0; k < 6; ++k) v->phLfo[k] = rng.next();
        }
        v->amp.gate(true); v->fenv.gate(true); v->menv.gate(vp(*v, t, MRST) >= 0.5f || !wasActive);
        v->l1.trig((int)vp(*v, t, L1MOD), vp(*v, t, L1SPH)); v->l2.trig((int)vp(*v, t, L2MOD), vp(*v, t, L2SPH));
        if (!wasActive) for (int c = 0; c < 2; ++c) { v->shLo[c].reset(); v->shHi[c].reset(); v->ma[c].reset(); v->mb[c].reset(); }
        if (pmode == 1 && sub < 0) { trackLfo[t][0].trig((int)pv(t, L1MOD), pv(t, L1SPH)); trackLfo[t][1].trig((int)pv(t, L2MOD), pv(t, L2SPH)); }
        if (!wasActive) { for (int c = 0; c < 2; ++c) { v->mm[c].reset(); v->bwH[c].reset(); v->bwL[c].reset(); v->ma[c].reset(); v->mb[c].reset(); v->combLp[c] = 0; }
                          const int fmx = (int)pv(t, FMACH); if (fmx == 3 || fmx == 4) { std::memset(combOf(*v, 0), 0, sizeof(float) * 2 * Voice::COMBN); v->combW = 0; } }
        // start position
        double lo, hi; regionBounds(*v, t, Mods(), lo, hi);
        v->pos = v->rev ? hi : lo;
        if (!v->fixedRegion && play == 3) v->pos = clampd(vp(*v, t, LEND) / 127.0 * (len - 1), lo, hi);
        v->head = v->pos; v->prevStart = v->pos;
        for (auto& u : v->upos) u = v->pos;
        if (mach == M_STRETCHER || mach == M_STRETCH) { // first onset after the start (BEAT)
            const auto& on = smp->onsets; int k = 0; while (k < (int)on.size() && on[(size_t)k] <= v->head) ++k; v->nextOnset = k; }
        (void)probe;
    }
    static const Sample& emptySample() { static const Sample e; return e; }
    // Grainer has no plain POLY mode: its voices always share one LFO (POLY M.LFO)
    int effPmode(int t, int mach) const { const int pm = (int)pv(t, PMODE); return (mach == M_GRAINER && pm == 0) ? 1 : pm; }
    static double clampd(double x, double lo, double hi) { if (!(x >= lo)) return lo; return x > hi ? hi : x; }

    void regionBounds(const Voice& v, int t, const Mods& md, double& lo, double& hi) const {
        const int len = v.smp ? v.smp->len() : 2;
        if (v.fixedRegion) { lo = v.rs; hi = v.re; return; }
        if (v.mach == M_WERP) { lo = 0; hi = len - 1; return; }
        const double st = mp(v, t, STRT, md) / 127.0 * (len - 1), en = mp(v, t, ENDP, md) / 127.0 * (len - 1);
        lo = std::min(st, en); hi = std::max(st, en); if (hi < lo + 8) hi = std::min((double)len - 1, lo + 8);
    }
    void noteOff(int t, int note) {
        const int mach = machineOf(t);
        for (auto& v : voices[t]) if (v.active && v.gate && v.gateLeft < 0 && (mach == M_SUB ? (v.sub >= 0 && kSubNotes[v.sub] == note) : v.note == note)) releaseVoice(v);
    }
    static void releaseVoice(Voice& v) { v.gate = false; v.amp.release(); v.fenv.release(); v.menv.release(); }
    void allOff() { for (auto& tv : voices) for (auto& v : tv) v.active = false; }

    // ---------------- sample reading ----------------
    static inline void rd(const Sample& s, double pos, float& l, float& r) {
        const int n = s.len(); const float* L = s.L.data(); const float* R = s.R.empty() ? L : s.R.data();
        l = hermite(L, n, pos); r = hermite(R, n, pos);
    }
    static inline float grainWin(const Grain& g) {
        float w = 1;
        if (g.age < g.atk) w = 0.5f - 0.5f * std::cos(kPi * (float)g.age / (float)g.atk);
        const int fromEnd = g.len - g.age;
        if (fromEnd < g.rel) w *= 0.5f - 0.5f * std::cos(kPi * (float)fromEnd / (float)g.rel);
        return w * g.fade;
    }
    // WSOLA: pick the start near `cand` whose waveform best continues the previous grain (TONAL)
    static double wsola(const Sample& s, double cand, double expect, int tol) {
        const int n = s.len(), W = 384; const float* L = s.L.data();
        const int c0 = (int)cand, e0 = (int)expect; if (e0 < 0 || e0 + W >= n) return cand;
        double best = -1e30; int bi = c0;
        for (int d = -tol; d <= tol; d += 4) {
            const int c = c0 + d; if (c < 0 || c + W >= n) continue;
            double acc = 0, en = 1e-9; for (int i = 0; i < W; i += 3) { acc += (double)L[c + i] * L[e0 + i]; en += (double)L[c + i] * L[c + i]; }
            const double sc = acc / std::sqrt(en); if (sc > best) { best = sc; bi = c; }
        }
        return (double)bi;
    }

    void renderVoice(int t, Voice& v, float* oL, float* oR, int n, float stepsPerSec) {
        // the sample or instrument changed under the voice: stop it (its data may be freed soon)
        if (v.inst) { if (inst[t].load(std::memory_order_acquire) != v.inst || instGen[t].load() != v.instGen) { v.active = false; return; } }
        else if (isWtMachine(v.mach)) {}                     // tables are read fresh every 32 samples (a step lock or a new table switches them live)
        else if (v.slot <= 0 || pool[v.slot].load(std::memory_order_acquire) != v.smp || poolGen[v.slot].load() != v.gen) { v.active = false; return; }
        const Sample& s = *v.smp;
        const int CR = 32;
        for (int ck = 0; ck < n; ck += CR) {
            const int m = std::min(CR, n - ck);
            if (v.gateLeft >= 0) { v.gateLeft -= m; if (v.gateLeft <= 0 && v.gate) { releaseVoice(v); v.gateLeft = -1; } }
            // modulation: mod env -> LFO2 -> LFO1 (each can target the next)
            Mods md; const bool ahd = vp(v, t, EMODE) < 0.5f;
            const float me = v.menv.run(m, sr, 0, knobTime(vp(v, t, MATK)), 0, knobTime(vp(v, t, MDEC)), vp(v, t, MSUS) / 127.0f, knobTime(vp(v, t, MREL)), false, v.gate);
            md.dst[0] = (int)vp(v, t, MDST) - 1; md.amt[0] = me * vp(v, t, MDEP) / 64.0f;
            const bool shared = effPmode(t, v.mach) == 1 && v.sub < 0;
            Lfo& la = shared ? trackLfo[t][1] : v.l2; Lfo& lb = shared ? trackLfo[t][0] : v.l1;
            const float o2 = la.run(m, sr, stepsPerSec, mp(v, t, L2SPD, md), kMult[(int)mp(v, t, L2MUL, md)], mp(v, t, L2FAD, md), (int)vp(v, t, L2WAV), vp(v, t, L2SPH), (int)vp(v, t, L2MOD));
            md.dst[1] = (int)vp(v, t, L2DST) - 1; md.amt[1] = o2 * mp(v, t, L2DEP, md) / 64.0f;
            const float o1 = lb.run(m, sr, stepsPerSec, mp(v, t, L1SPD, md), kMult[(int)mp(v, t, L1MUL, md)], mp(v, t, L1FAD, md), (int)vp(v, t, L1WAV), vp(v, t, L1SPH), (int)vp(v, t, L1MOD));
            md.dst[2] = (int)vp(v, t, L1DST) - 1; md.amt[2] = o1 * mp(v, t, L1DEP, md) / 64.0f;
            // track setup modulation (Tonverk 11.1.13-18): key tracking and pitch bend are bipolar; velocity, aftertouch, mod wheel, breath move up from the knob value
            if (t < 8) {
                const float srcv[6] = {clampf((v.note - 60) / 60.0f, -1, 1), v.vel * 2.0f, ctl[t][0], ctl[t][1] * 2.0f, ctl[t][2] * 2.0f, ctl[t][3] * 2.0f};
                for (int sI = 0; sI < 6; ++sI) {
                    if (sI == 0 && v.sub >= 0) continue;                          // no key tracking on Subtracks
                    const int b = KT1D + sI * 8;
                    for (int k = 0; k < 4; ++k) { const int d = (int)vp(v, t, b + k) - 1; if (d < 0) continue; const float dep = vp(v, t, b + 4 + k); if (dep == 0) continue;
                        md.dst[md.n] = d; md.amt[md.n] = srcv[sI] * dep / 64.0f; ++md.n; }
                }
            }

            const float hold = mp(v, t, AHLD, md) >= 126.5f ? -1.0f : knobTime(mp(v, t, AHLD, md));
            const float a = v.amp.run(m, sr, 0, knobTime(mp(v, t, AATK, md)), hold, knobTime(mp(v, t, ADEC, md)), mp(v, t, ASUS, md) / 127.0f, knobTime(mp(v, t, AREL, md)), ahd, v.gate);
            const float fe = v.fenv.run(m, sr, knobTime(mp(v, t, FDEL, md)) * (mp(v, t, FDEL, md) > 0), knobTime(mp(v, t, FATK, md)), 0, knobTime(mp(v, t, FDEC, md)), mp(v, t, FSUS, md) / 127.0f, knobTime(mp(v, t, FREL, md)), false, v.gate);
            if (v.amp.idle() && !v.gate) { v.active = false; return; }

            // pitch (+portamento, vibrato)
            const float pt = knobTime(vp(v, t, PTIM)) * 0.5f;
            v.pitch += (v.pitchTarget - v.pitch) * (1.0f - std::exp(-(float)m / sr / std::max(pt, 1e-4f)));
            float semis = mp(v, t, TUNE, md);
            if (t < 8) semis += ctl[t][0] * pv(t, PBD);
            semis += v.regTune;
            if (v.noteTransposes) semis += v.pitch - v.rootSemis + 12.0f * pv(t, OCT);
            if (v.mach == M_MULTI) {
                const float dep = mp(v, t, VIBR, md) / 127.0f, hz = 0.5f * std::pow(24.0f, mp(v, t, VSPD, md) / 127.0f), fd = mp(v, t, VFAD, md);
                v.vibPh += hz * (float)m / sr; v.vibPh -= std::floor(v.vibPh); v.vibT += (float)m / sr;
                float f = 1; if (fd != 0) { const float x = clampf(v.vibT / (std::fabs(fd) / 63.0f * 2.0f + 1e-3f), 0, 1); f = fd < 0 ? x : 1 - x; }
                semis += dep * f * std::sin(2 * kPi * v.vibPh);
            }
            if (v.mach == M_STRETCHER) semis = clampf(semis, -24, 24);
            if (v.mach == M_GRAINER) semis = clampf(semis, -48, 48);
            const double pitchRatio = std::pow(2.0, semis / 12.0) * s.sr / sr;
            // region and time handling per machine
            double lo, hi; regionBounds(v, t, md, lo, hi);
            const int len = s.len();
            const int play = (v.mach == M_MULTI || v.loopWhileGate) ? v.rplay : (int)vp(v, t, PLAY);
            double ls, le;
            if (v.fixedRegion) { ls = v.rls; le = v.rle; }
            else if (v.mach == M_SINGLE) { ls = mp(v, t, LSTR, md) / 127.0 * (len - 1); le = mp(v, t, LEND, md) / 127.0 * (len - 1); if (le < ls + 8) le = ls + 8; }
            else { ls = lo; le = hi; }
            const bool loopOn = (play >= 2) && (!v.loopWhileGate || v.gate);
            const double loopLen = std::max(8.0, le - ls), xf = (v.fixedRegion ? v.rxf : mp(v, t, XFAD, md) / 127.0f) * loopLen * 0.5;
            const double barSec = 4.0 * 60.0 / curBpm;
            int gmode = 0;     // 0 plain, 1 granular, 2 werp
            double inc = pitchRatio * (v.rev ? -1.0 : 1.0), headInc = 0; int G = 1024, ov = 2;
            switch (v.mach) {
                case M_REPITCH: { const double dur = kBars[(int)clampf(mp(v, t, BARS, md), 0, 13)] * barSec;
                    inc = (hi - lo) / (dur * sr) * std::pow(2.0, (v.pitch - 60.0f + 12.0f * pv(t, OCT)) / 12.0) * (v.rev ? -1.0 : 1.0); break; }
                case M_STRETCH: { const double dur = kBars[(int)clampf(mp(v, t, BARS, md), 0, 13)] * barSec;
                    headInc = (hi - lo) / (dur * sr); gmode = 1; G = (int)(0.030 * sr); ov = 2; break; }
                case M_WERP: { gmode = 2; break; }
                case M_GRAINER: { gmode = 3; break; }
                case M_WAVEFINDER: { gmode = 4; break; }
                case M_WAVESWARMER: { gmode = 5; break; }
                case M_STRETCHER: {
                    const int sync = (int)std::round(mp(v, t, SYNC, md)); const float sv = mp(v, t, STRC, md);
                    double speed;
                    if (sync > 0) { static const double divs[5] = {0.125, 0.25, 0.5, 1.0, 2.0};
                        const int bi = std::max(0, std::min(4, (int)std::lround((sv - 106.0f) / 21.0f) + 3));
                        const double dur = sync * 60.0 / curBpm / 4.0; speed = (hi - lo) / (dur * sr) / (s.sr / sr) * divs[bi]; }
                    else speed = std::pow(2.0, sv / 127.0 * 6.0 - 5.0);
                    const int algo = (int)vp(v, t, ALGO);
                    if (algo == 0) inc = speed * s.sr / sr * (v.rev ? -1.0 : 1.0);
                    else { headInc = speed * s.sr / sr; gmode = 1; if (algo == 1) { G = (int)(0.022 * sr); ov = 2; } else { G = (int)(0.070 * sr); ov = 4; } }
                    break; }
                default: break;
            }
            // filters
            const float kt = (v.note - 60) * 1.058f * mp(v, t, KEYT, md) / 127.0f;
            const float fq = knobHz(mp(v, t, FREQ, md) + mp(v, t, FENV, md) / 64.0f * fe * 127.0f + kt);
            const float kRes = 2.0f - 1.95f * mp(v, t, RESO, md) / 127.0f; const float typ = mp(v, t, FTYP, md) / 127.0f;
            const float baseV = mp(v, t, BASE, md), wid = mp(v, t, WDTH, md);
            const float hpHz = baseV <= 0.5f ? 0.0f : knobHz(baseV), lpHz = knobHz(baseV) * std::pow(2.0f, wid / 127.0f * 10.0f);
            const bool mfOn = hasMachFilter(v.mach);
            const float spr = isWtMachine(v.mach) ? 0.0f : mp(v, t, FSPR, md) / 64.0f;          // +-1 octave between left and right
            // Digitakt II filter machines: 0 MULTI-MODE, 1 LOWPASS 4, 2 EQ, 3 COMB-, 4 COMB+, 5 LEGACY
            const int fmach = mfOn ? 0 : std::max(0, std::min(5, (int)vp(v, t, FMACH)));
            const float eqGain = std::pow(10.0f, (mp(v, t, RESO, md) - 64.0f) / 63.0f * 18.0f / 20.0f) - 1.0f;   // EQ: RESO = GAIN (+-18 dB)
            const float eqK = 1.0f / (0.4f * std::pow(30.0f, typ));                                                // EQ: TYPE = Q (0.4..12)
            const float combFb = (fmach == 3 ? -1.0f : 1.0f) * 0.97f * mp(v, t, RESO, md) / 127.0f;                // COMB: RESO = FDBK
            const float combA = 1.0f - std::exp(-2.0f * kPi * std::min(knobHz(typ * 127.0f), sr * 0.45f) / sr);  // COMB: TYPE = LPF in the feedback
            const float combD = clampf(sr / std::max(fq, 5.0f), 2.0f, (float)Voice::COMBN - 3.0f);
            const float combNorm = 1.0f - 0.6f * std::fabs(combFb);
            for (int c = 0; c < 2; ++c) { const float sf = spr == 0 ? 1.0f : std::pow(2.0f, c == 0 ? -spr : spr);
                if (!mfOn) { v.mm[c].set(fq * sf, sr, fmach == 2 ? eqK : kRes); if (fmach == 1) v.ma[c].set(fq * sf, sr, 1.414f);
                             if (hpHz > 0) v.bwH[c].set(hpHz, sr, 1.414f); v.bwL[c].set(std::min(lpHz, sr * 0.45f), sr, 1.414f); } }
            const bool bwLp = !mfOn && lpHz < 19000.0f;
            const float hpHzE = mfOn ? 0.0f : hpHz;
            // machine filter (Grainer, Stretcher): low shelf, high shelf, then one of 8 filter types; no envelope
            const int mtyp = (int)mp(v, t, MTYP, md);
            if (mfOn) {
                const float lg = mp(v, t, LOG, md) / 64.0f * 18.0f, hg = mp(v, t, HIG, md) / 64.0f * 18.0f;
                const float mfq = knobHz(mp(v, t, FREQ, md));
                for (int c = 0; c < 2; ++c) {
                    v.shLo[c].shelf(false, knobHz(mp(v, t, LOF, md)), sr, lg); v.shHi[c].shelf(true, knobHz(mp(v, t, HIF, md)), sr, hg);
                    const float f = mfq * (spr == 0 ? 1.0f : std::pow(2.0f, c == 0 ? -spr : spr));
                    switch (mtyp) {
                        case 0: v.ma[c].set(f, sr, 1.3f); v.mb[c].set(f, sr, kRes); break;               // LP 4
                        case 4: v.ma[c].set(f, sr, kRes); v.mb[c].set(std::min(f * 2.0f, sr * 0.45f), sr, 1.0f); break;  // LP + notch an octave up
                        case 6: v.ma[c].set(f, sr, std::max(kRes, 0.6f)); v.mb[c].set(std::min(f * 1.5f, sr * 0.45f), sr, std::max(kRes, 0.6f)); break; // double notch
                        default: v.ma[c].set(f, sr, mtyp == 5 ? std::max(kRes, 0.3f) : kRes); break;
                    }
                }
            }
            const bool shelvesOn = mfOn && (std::fabs(mp(v, t, LOG, md)) > 0.25f || std::fabs(mp(v, t, HIG, md)) > 0.25f);
            const float drive = 1.0f + mp(v, t, OVER, md) / 127.0f * 24.0f, odComp = 1.0f / std::sqrt(drive);
            const int chain = (int)pv(t, CHAIN);
            const float bits = 16.0f - pv(t, BR) / 127.0f * 15.0f, q = std::pow(2.0f, bits - 1); const int srr = 1 + (int)(pv(t, SRR) / 127.0f * 40.0f);
            // gains
            const int vc = (int)pv(t, VCURV); const float vv = v.vel;
            const float velG = vc == 0 ? 1.0f : vc == 1 ? std::sqrt(vv) : vc == 2 ? vv : vc == 3 ? vv * vv : 0.2f + 0.8f * vv * vv;
            const float g = a * velG * levelGain(mp(v, t, VOL, md)) * levelGain(mp(v, t, SLEV, md)) * v.regGain;
            const float pan = mp(v, t, PAN, md) / 64.0f; const float gl = g * std::cos((pan + 1) * kPi * 0.25f) * 1.414f, gr = g * std::sin((pan + 1) * kPi * 0.25f) * 1.414f;
            const float gl0 = v.gL, gr0 = v.gR; v.gL = gl; v.gR = gr;
            // werp segment geometry
            double segSrc = 0; int segPeriod = 1;
            if (gmode == 2) {
                const float segSec = 0.0025f * std::pow(2.0f, mp(v, t, SEG, md) / 127.0f * 9.0f);
                segSrc = std::max(16.0, segSec * s.sr); const double R = hi - lo; const double N = std::max(1.0, R / segSrc);
                const double dur = kBars[(int)clampf(mp(v, t, BARS, md), 0, 13)] * barSec;
                segPeriod = std::max(16, (int)(dur * sr / N));
            }
            const int smod = (int)vp(v, t, SMOD), algo = (int)vp(v, t, ALGO);
            // ---- unison (Single Player, Multi Player, Wavefinder, Waveswarmer)
            const int U = hasUnison(v.mach) ? std::max(1, std::min(8, (int)std::lround(pv(t, UNI)))) : 1;
            float uRat[8], uL[8], uR[8];
            { const float det = pv(t, UDTN) / 127.0f * 0.5f, us = pv(t, USPR) / 127.0f, ug = 1.0f / std::sqrt((float)U);
              for (int u = 0; u < U; ++u) { const float uo = U > 1 ? (float)u / (float)(U - 1) * 2.0f - 1.0f : 0.0f;
                  uRat[u] = std::pow(2.0f, uo * det / 12.0f); const float pn = clampf(uo * us, -1, 1);
                  uL[u] = U > 1 ? ug * std::cos((pn + 1) * kPi * 0.25f) * 1.414f : 1.0f; uR[u] = U > 1 ? ug * std::sin((pn + 1) * kPi * 0.25f) * 1.414f : 1.0f; } }
            // ---- Grainer settings for this 32-sample chunk
            const double gSize = 0.01 * std::pow(200.0, mp(v, t, GSIZ, md) / 127.0) * sr;
            const int gAmt = std::max(1, std::min(8, (int)std::lround(mp(v, t, GAMT, md)))), gMod = (int)vp(v, t, GMOD);
            const float gDens = mp(v, t, DENS, md);
            double gHop = 1;
            if (gmode == 3) {
                if (gMod == 2) gHop = gSize * gDens / 127.0;
                else if (gMod == 1) gHop = kGrainDiv[grainSyncIdx(gDens, mp(v, t, GSIZ, md))] * sr / std::max(0.01f, stepsPerSec);
                else gHop = gSize / gAmt;
            }
            const double gOv = gmode != 3 ? 1.0 : gMod == 0 ? std::max(1.0, gAmt * gDens / 127.0) : std::max(1.0, std::min((double)gAmt, gHop > 0.5 ? gSize / gHop : (double)gAmt));
            const float gNorm = 1.0f / std::sqrt((float)gOv);
            // ---- wavetable machines: tables, animation, pitch
            const Wavetable* tb[2] = {nullptr, nullptr}; float tPos[2] = {0, 0}, tLev[2] = {0, 0}; double tInc[2] = {0, 0}; int tLvl[2] = {0, 0};
            float wMix = 0, wDt = 0; double swRat[6] = {1, 1, 1, 1, 1, 1}; float swPm[6] = {}; float swL[6] = {}, swR[6] = {};
            float nzLvl = 0, nzCol = 0, nmAmt = 0;
            if (gmode >= 4) {
                auto table = [&](int prm) -> const Wavetable* { const int sl = (int)std::lround(mp(v, t, prm, md)); return sl > 0 && sl < WTPOOL ? wtPool[sl].load(std::memory_order_acquire) : nullptr; };
                tb[0] = table(WT1); if (gmode == 4) tb[1] = table(WT2);
                const double hz0 = 261.6256 * std::pow(2.0, semis / 12.0);
                const int nO = gmode == 4 ? 2 : 1;
                for (int o = 0; o < nO; ++o) {
                    const int pPos = o ? O2PS : O1PS, pAp = o ? O2AP : O1AP, pSp = o ? O2SP : O1SP, pAn = o ? O2AN : O1AN, pLv = o ? O2LV : O1LV, pAl = o ? O2AL : O1AL;
                    const Wavetable* other = gmode == 4 ? tb[1 - o] : tb[0];
                    const float an = runAnim(v.anim[o], (int)vp(v, t, pAn), mp(v, t, pSp, md), m, other, gmode == 4 ? v.prevPos[1 - o] : v.prevPos[0]);
                    tPos[o] = clampf(mp(v, t, pPos, md) / 127.0f + mp(v, t, pAp, md) / 64.0f * an, 0, 1);
                    if (gmode == 4) tLev[o] = clampf(mp(v, t, pLv, md) / 127.0f + mp(v, t, pAl, md) / 64.0f * an, 0, 1);
                    else { tLev[o] = 1;
                        wMix = clampf(mp(v, t, WMIX, md) / 127.0f + mp(v, t, AMIX, md) / 64.0f * an, 0, 1);
                        wDt = clampf(mp(v, t, WDTN, md) / 127.0f + mp(v, t, ADTN, md) / 64.0f * an, 0, 1); }
                    double hz = hz0; if (o == 1) hz *= std::pow(2.0, mp(v, t, O2DT, md) / 12.0);
                    if (gmode == 5) { const double mainHz = hz * std::pow(2.0, (double)(int)std::lround(pv(t, MOCT)));
                        tInc[0] = mainHz / sr; tInc[1] = hz / sr; }
                    else tInc[o] = hz / sr;
                    if (tb[o]) tLvl[o] = tb[o]->levelFor((float)(hz * (gmode == 5 ? 1.12 : 1.0) * uRat[U - 1]), sr);
                }
                if (gmode == 5) {
                    // Swarm detune: Roland JP-8000 supersaw offsets and detune curve as measured by Adam Szabo ("How to Emulate the Super Saw", 2010).
                    // Elektron documents no numbers; Waveswarmer is the same 1 main + 6 copies design with MIX/DTUN, so this is the closest measured reference.
                    static const float kSwOff[6] = {-0.11002313f, -0.06288439f, -0.01952356f, 0.01991221f, 0.06216538f, 0.10745242f}, kSwPan[6] = {-0.8f, 0.5f, -0.3f, 0.3f, -0.5f, 0.8f};
                    const float dS = jpDetuneCurve(clampf(wDt, 0, 1));
                    const float ph = mp(v, t, PHAS, md) / 127.0f;
                    for (int k = 0; k < 6; ++k) { swRat[k] = 1.0 + (double)kSwOff[k] * dS;
                        v.phLfo[k] += (0.11f + 0.17f * (float)k) * (float)m / sr; v.phLfo[k] -= std::floor(v.phLfo[k]);
                        swPm[k] = ph * 0.35f * std::sin(2 * kPi * v.phLfo[k]);
                        swL[k] = std::cos((kSwPan[k] + 1) * kPi * 0.25f) * 1.414f; swR[k] = std::sin((kSwPan[k] + 1) * kPi * 0.25f) * 1.414f; }
                    nzLvl = mp(v, t, NLEV, md) / 127.0f * 0.6f; nzCol = mp(v, t, NCOL, md) / 64.0f; nmAmt = mp(v, t, NMOD, md) / 127.0f;
                }
                if (v.prevPos[0] < 0) { v.prevMix = wMix; v.prevDt = wDt; }       // first chunk of the note: no glide from the last note's values
                for (int o = 0; o < 2; ++o) if (v.prevPos[o] < 0) { v.prevPos[o] = tPos[o]; v.prevLev[o] = tLev[o]; }
            }
            const float pp0[2] = {v.prevPos[0], v.prevPos[1]}, pl0[2] = {v.prevLev[0], v.prevLev[1]}, pm0 = v.prevMix;
            const float swG0 = jpCenterGain(pm0), swG1 = jpCenterGain(wMix);   // main oscillator level from MIX (JP-8000 curve)
            const float nmCoef = 1.0f - std::exp(-2 * kPi * 30.0f / sr);   // noise mod = slow drift (Elektron video: 'adding a bit of drift')
            const float nzA = nzCol < 0 ? std::exp(-2 * kPi * (200.0f * std::pow(100.0f, 1.0f + nzCol)) / sr) : 0.0f;
            const float nzB = nzCol > 0 ? std::exp(-2 * kPi * (20.0f * std::pow(400.0f, nzCol)) / sr) : 0.0f;
            // plain playback step for one read position (used once, or once per unison voice)
            auto stepRead = [&](double& pos, double incU, float& l, float& r) -> bool {
                if (loopOn && play == 2 && pos >= le) pos -= loopLen;
                else if (loopOn && play == 3 && pos <= ls) pos += loopLen;
                else if ((incU > 0 && pos >= hi) || (incU < 0 && pos <= lo) || pos >= len - 1 || pos < 0) return false;
                rd(s, pos, l, r);
                if (xf > 1 && loopOn) {
                    const double into = play == 2 ? pos - (le - xf) : (ls + xf) - pos;
                    if (into > 0) { const float w = (float)(into / xf); const double p2 = play == 2 ? pos - loopLen : pos + loopLen; float y0, y1; rd(s, p2, y0, y1);
                        l = l * (1 - w) + y0 * w; r = r * (1 - w) + y1 * w; }
                }
                pos += incU; return true;
            };
            for (int i = 0; i < m; ++i) {
                if (!v.active) break;
                float x[2] = {0, 0};
                if (gmode == 0) {
                    if (U <= 1) { if (!stepRead(v.pos, inc, x[0], x[1])) { v.active = false; break; } }
                    else {
                        for (int u = 0; u < U; ++u) { if (v.uDone & (1u << u)) continue; float l, r;
                            if (!stepRead(v.upos[u], inc * uRat[u], l, r)) { v.uDone = (uint8_t)(v.uDone | (1u << u)); continue; }
                            x[0] += l * uL[u]; x[1] += r * uR[u]; }
                        if (v.uDone == (uint8_t)((1u << U) - 1)) { v.active = false; break; }
                    }
                } else if (gmode == 3) {
                    // ---- Grainer: up to 8 grains per voice, started by the play mode, read at the note's pitch
                    const int L = len;
                    if (L >= 64) {
                        v.gNext -= 1.0; int guard = 0;
                        while (v.gNext <= 0 && guard++ < 9) {
                            int freeG = -1, oldest = 0; for (int k = 0; k < gAmt; ++k) { if (!v.gg[k].on) { freeG = k; break; } if (v.gg[k].age > v.gg[oldest].age) oldest = k; }
                            int use = -1;
                            if (gMod == 2) { if (freeG < 0) { v.gNext = 1; break; } use = freeG; v.gNext += gHop; }
                            else if (gMod == 1) { use = freeG >= 0 ? freeG : oldest; v.gNext += std::max(1.0, gHop); }
                            else { if (freeG >= 0 && rng.next() * 127.0f < gDens) use = freeG; v.gNext += std::max(1.0, gHop * (0.5 + rng.next())); }
                            if (use < 0) continue;
                            auto& gn = v.gg[use];
                            const double spread = mp(v, t, GSPR, md) / 127.0;
                            double st = mp(v, t, GPOS, md) / 127.0 * (L - 1) + v.gHead + spread * (rng.next() - 0.5) * L;
                            st -= L * std::floor(st / L);
                            const bool fwd = rng.next() * 100.0f < mp(v, t, GDIR, md);
                            // OSC mode without spread: line the new grain up with the waveform of the newest grain still
                            // playing, so overlapping grains stay in tune instead of beating at the grain rate
                            if (gMod == 2 && spread < 0.02 && fwd) { int nw = -1; for (int k = 0; k < 8; ++k) if (v.gg[k].on && v.gg[k].inc > 0 && (nw < 0 || v.gg[k].age < v.gg[nw].age)) nw = k;
                                if (nw >= 0) { double ex = v.gg[nw].pos; ex -= L * std::floor(ex / L); st = wsola(s, st, ex, (int)(0.008 * s.sr)); } }
                            gn.on = true; gn.pos = st; gn.inc = pitchRatio * (fwd ? 1.0 : -1.0); gn.age = 0; gn.len = std::max(16, (int)gSize);
                            const float fade = mp(v, t, GFAD, md) / 127.0f, shp = mp(v, t, GSHP, md) / 127.0f;
                            gn.atk = std::max(8, (int)(gn.len * fade * shp)); gn.rel = std::max(8, (int)(gn.len * fade * (1 - shp)));
                            if (gn.atk + gn.rel > gn.len) { const float k2 = (float)gn.len / (float)(gn.atk + gn.rel); gn.atk = std::max(1, (int)(gn.atk * k2)); gn.rel = std::max(1, (int)(gn.rel * k2)); }
                            const float pn = (rng.next() * 2 - 1) * mp(v, t, GPAN, md) / 127.0f;
                            gn.gl = std::cos((pn + 1) * kPi * 0.25f) * 1.414f; gn.gr = std::sin((pn + 1) * kPi * 0.25f) * 1.414f;
                        }
                        v.gHead += mp(v, t, SCAN, md) / 32.0 * s.sr / sr; v.gHead -= L * std::floor(v.gHead / L);
                        for (auto& gn : v.gg) { if (!gn.on) continue;
                            double pp = gn.pos; pp -= L * std::floor(pp / L);
                            float y0, y1; rd(s, pp, y0, y1);
                            float w = gn.age < gn.atk ? 0.5f - 0.5f * std::cos(kPi * (float)gn.age / (float)gn.atk) : 1.0f;
                            const int fromEnd = gn.len - gn.age; if (fromEnd < gn.rel) w *= 0.5f - 0.5f * std::cos(kPi * (float)fromEnd / (float)gn.rel);
                            x[0] += y0 * w * gn.gl; x[1] += y1 * w * gn.gr;
                            gn.pos += gn.inc; if (++gn.age >= gn.len) gn.on = false; }
                        x[0] *= gNorm; x[1] *= gNorm;
                    }
                } else if (gmode == 4) {
                    // ---- Wavefinder: two wavetable oscillators
                    const float wI = (float)(i + 1) / (float)m;
                    for (int o = 0; o < 2; ++o) {
                        const Wavetable* T = tb[o]; if (!T) continue;
                        const float lv = pl0[o] + (tLev[o] - pl0[o]) * wI; if (lv < 1e-4f) { for (int u = 0; u < U; ++u) { v.oph[o][u] += tInc[o] * uRat[u]; v.oph[o][u] -= std::floor(v.oph[o][u]); } continue; }
                        const float fr = (pp0[o] + (tPos[o] - pp0[o]) * wI) * (float)(T->frames - 1);
                        for (int u = 0; u < U; ++u) { double& ph = v.oph[o][u]; const float y = T->read(tLvl[o], fr, (float)ph) * lv * 0.5f;
                            ph += tInc[o] * uRat[u]; ph -= std::floor(ph); x[0] += y * uL[u]; x[1] += y * uR[u]; }
                    }
                } else if (gmode == 5) {
                    // ---- Waveswarmer: main oscillator + 6 detuned copies, noise
                    const float wI = (float)(i + 1) / (float)m; const Wavetable* T = tb[0];
                    const float nz = rng.bi();
                    if (T) {
                        const float fr = (pp0[0] + (tPos[0] - pp0[0]) * wI) * (float)(T->frames - 1);
                        const float mx = pm0 + (wMix - pm0) * wI, gm0 = swG0 + (swG1 - swG0) * wI, gS0 = jpSideGain(mx), nrm = 0.9978f / std::sqrt(gm0 * gm0 + 6.0f * gS0 * gS0), gm = gm0 * nrm, gS = gS0 * nrm;   // same loudness at every MIX
                        v.nmz += nmCoef * (nz - v.nmz); const double nmF = 1.0 + nmAmt * v.nmz * 0.8;
                        for (int u = 0; u < U; ++u) {
                            double& ph = v.oph[0][u]; const float y = T->read(tLvl[0], fr, (float)ph) * gm * 0.5f;
                            ph += tInc[0] * uRat[u]; ph -= std::floor(ph); x[0] += y * uL[u]; x[1] += y * uR[u];
                            if (gS > 1e-4f) for (int k = 0; k < 6; ++k) { double& sq = v.swPh[k][u]; float rp = (float)sq + swPm[k]; rp -= std::floor(rp);
                                const float z = T->read(tLvl[0], fr, rp) * gS * 0.5f; sq += tInc[1] * swRat[k] * uRat[u] * nmF; sq -= std::floor(sq);
                                x[0] += z * swL[k] * uL[u]; x[1] += z * swR[k] * uR[u]; }
                            else for (int k = 0; k < 6; ++k) { double& sq = v.swPh[k][u]; sq += tInc[1] * swRat[k] * uRat[u]; sq -= std::floor(sq); }
                        }
                    }
                    if (nzLvl > 0) { float n2 = nz;
                        if (nzCol < 0) { v.nzLp = n2 + nzA * (v.nzLp - n2); n2 = v.nzLp * (1.0f + 2.0f * -nzCol); }
                        else if (nzCol > 0) { v.nzHp = n2 + nzB * (v.nzHp - n2); n2 = n2 - v.nzHp; }
                        x[0] += n2 * nzLvl * 0.5f; x[1] += n2 * nzLvl * 0.5f; }
                } else if (gmode == 1) {
                    // ---- granular stretch: a head walks the region at the stretch speed, grains read at the pitch
                    const double dir = v.rev ? -1.0 : 1.0;
                    if (!v.headDone) {
                        bool hard = false;
                        if (algo == 1 && v.mach == M_STRETCHER && !v.rev) { // BEAT: restart sharply on each transient the head passes
                            const auto& on = s.onsets;
                            if (v.nextOnset < (int)on.size() && v.head >= on[(size_t)v.nextOnset]) { hard = v.nextOnset > 0 || v.spawnIn > 0; v.head = on[(size_t)v.nextOnset]; ++v.nextOnset; }
                        }
                        if (hard || --v.spawnIn <= 0) {
                            const int hop = G / ov; v.spawnIn = hop;
                            double st = v.head;
                            if (!hard) st = wsola(s, v.head, v.prevStart + hop * std::fabs(pitchRatio) * dir, (int)((ov == 4 ? 0.012 : 0.008) * s.sr));
                            int gi = 0; int oldest = -1; for (int k = 0; k < 4; ++k) { if (!v.gr[k].on) { gi = k; oldest = -2; break; } if (oldest == -1 || v.gr[k].age > v.gr[oldest].age) oldest = k; }
                            if (oldest >= 0) gi = oldest;
                            if (hard) for (auto& gg : v.gr) if (gg.on) gg.fadeStep = 1.0f / (0.003f * sr);
                            Grain& ng = v.gr[gi]; ng.on = true; ng.pos = st; ng.inc = pitchRatio * dir; ng.age = 0; ng.len = G; ng.fade = 1; ng.fadeStep = 0;
                            ng.atk = hard ? (int)(0.0008f * sr) : G / 2; ng.rel = G / 2;
                            v.prevStart = st;
                        }
                        v.head += headInc * dir;
                        if (dir > 0 ? v.head >= hi : v.head <= lo) {
                            if (play >= 2 && (!v.loopWhileGate || v.gate)) { v.head = dir > 0 ? lo + (v.head - hi) : hi - (lo - v.head); v.nextOnset = 0; const auto& on = s.onsets; while (v.nextOnset < (int)on.size() && on[(size_t)v.nextOnset] < v.head) ++v.nextOnset; }
                            else v.headDone = true;
                        }
                    }
                    bool any = false; const float norm = ov == 4 ? 0.5f : 1.0f;
                    for (auto& gn : v.gr) { if (!gn.on) continue; any = true; float y0, y1; rd(s, gn.pos, y0, y1); const float w = grainWin(gn) * norm; x[0] += y0 * w; x[1] += y1 * w;
                        gn.pos += gn.inc; if (++gn.age >= gn.len || gn.pos < 0 || gn.pos >= len - 1) gn.on = false;
                        if (gn.fadeStep > 0) { gn.fade -= gn.fadeStep; if (gn.fade <= 0) gn.on = false; } }
                    if (v.headDone && !any) { v.active = false; break; }
                } else {
                    // ---- Werp: segments of the sample, each played at normal speed, started every segPeriod
                    if (v.segT <= 0) {
                        const double R = hi - lo; const int N = std::max(1, (int)(R / segSrc));
                        if (v.segK >= N) { if (play >= 2 && (!v.loopWhileGate || v.gate)) v.segK = 0; else { v.active = false; break; } }
                        v.segStart = v.rev ? hi - (v.segK + 1) * segSrc : lo + v.segK * segSrc; if (v.segStart < lo) v.segStart = lo;
                        v.segSpan = segSrc; v.segPeriod = segPeriod; v.segT = segPeriod; ++v.segK;
                        const bool srev = smod == 1 || smod == 3; v.segPos = srev ? v.segStart + v.segSpan : v.segStart;
                    }
                    const bool srev = smod == 1 || smod == 3, sloop = smod >= 2;
                    const int elapsed = v.segPeriod - v.segT; const float fadeS = 0.0015f * sr;
                    float w = std::min(1.0f, (float)elapsed / fadeS) * std::min(1.0f, (float)v.segT / fadeS);
                    const double sp = std::fabs(pitchRatio);
                    double rel = srev ? (v.segStart + v.segSpan) - v.segPos : v.segPos - v.segStart;     // how far into the segment
                    if (rel >= v.segSpan) { if (sloop) { rel = std::fmod(rel, v.segSpan); v.segPos = srev ? v.segStart + v.segSpan - rel : v.segStart + rel; } else w = 0; }
                    else { const double left = (v.segSpan - rel) / sp; w *= (float)std::min(1.0, left / fadeS); }
                    if (w > 0) { rd(s, v.segPos, x[0], x[1]); x[0] *= w; x[1] *= w; }
                    v.segPos += srev ? -sp : sp; --v.segT;
                }
                if (v.chokeStep > 0) { v.choke -= v.chokeStep; if (v.choke <= 0) { v.active = false; break; } x[0] *= v.choke; x[1] *= v.choke; }
                for (int c = 0; c < 2; ++c) {
                    float y = x[c];
                    auto od = [&](float z) { return drive > 1.01f ? std::tanh(z * drive) * odComp : z; };
                    auto bw = [&](float z) { float l, b, h; if (hpHzE > 0) { v.bwH[c].tick(z, l, b, h); z = h; } if (bwLp) { v.bwL[c].tick(z, l, b, h); z = l; } return z; };
                    auto mmf = [&](float z) {
                        float l, b, h;
                        if (!mfOn) {
                            switch (fmach) {
                                case 1: { float l2, b2, h2; v.mm[c].tick(z, l, b, h); v.ma[c].tick(l, l2, b2, h2); return l2; }
                                case 2: v.mm[c].tick(z, l, b, h); return z + eqGain * eqK * b;
                                case 3: case 4: {
                                    float rp = (float)v.combW - combD; if (rp < 0) rp += (float)Voice::COMBN;
                                    int i0 = (int)rp; const float fr = rp - (float)i0; if (i0 >= Voice::COMBN) i0 -= Voice::COMBN; const int i1 = i0 + 1 >= Voice::COMBN ? 0 : i0 + 1;
                                    float* cb = combOf(v, c); const float dl = cb[i0] + (cb[i1] - cb[i0]) * fr;
                                    v.combLp[c] += combA * (dl - v.combLp[c]);
                                    float y2 = z + combFb * v.combLp[c];
                                    y2 = 1.5f * std::tanh(y2 / 1.5f);                     // keeps high FDBK from running away
                                    cb[v.combW] = y2; if (c == 1) v.combW = v.combW + 1 >= Voice::COMBN ? 0 : v.combW + 1;
                                    return y2 * combNorm; }
                                case 5: v.mm[c].tick(z, l, b, h); return typ < 0.5f ? l : h;
                                default: v.mm[c].tick(z, l, b, h); return typ < 0.5f ? l + (b - l) * typ * 2 : b + (h - b) * (typ - 0.5f) * 2;
                            }
                        }
                        if (shelvesOn) z = v.shHi[c].tick(v.shLo[c].tick(z));
                        float l2, b2, h2;
                        switch (mtyp) {
                            case 0: v.ma[c].tick(z, l, b, h); v.mb[c].tick(l, l2, b2, h2); return l2;
                            case 1: v.ma[c].tick(z, l, b, h); return l;
                            case 2: v.ma[c].tick(z, l, b, h); return b;
                            case 3: v.ma[c].tick(z, l, b, h); return h;
                            case 4: v.ma[c].tick(z, l, b, h); v.mb[c].tick(l, l2, b2, h2); return l2 + h2;
                            case 5: v.ma[c].tick(z, l, b, h); return l + h;
                            case 6: v.ma[c].tick(z, l, b, h); v.mb[c].tick(l + h, l2, b2, h2); return l2 + h2;
                            default: return z;
                        }
                    };
                    if (bits < 15.9f) y = std::round(y * q) / q;
                    switch (chain) { case 0: y = mmf(bw(od(y))); break; case 1: y = bw(mmf(od(y))); break; case 2: y = mmf(od(bw(y))); break;
                                     case 3: y = od(mmf(bw(y))); break; case 4: y = bw(od(mmf(y))); break; default: y = od(bw(mmf(y))); }
                    x[c] = y;
                }
                if (srr > 1) { if (++v.srrCnt >= srr) { v.srrCnt = 0; v.srrHold[0] = x[0]; v.srrHold[1] = x[1]; } x[0] = v.srrHold[0]; x[1] = v.srrHold[1]; }
                const float w = (float)i / (float)m;
                oL[ck + i] += x[0] * (gl0 + (gl - gl0) * w); oR[ck + i] += x[1] * (gr0 + (gr - gr0) * w);
            }
            if (gmode >= 4) { v.prevPos[0] = tPos[0]; v.prevPos[1] = tPos[1]; v.prevLev[0] = tLev[0]; v.prevLev[1] = tLev[1]; v.prevMix = wMix; v.prevDt = wDt; }
            if (!v.active) return;
        }
    }

    // Wavefinder / Waveswarmer animation: returns 0..1. One-shots restart with each note; loops follow the tempo.
    float runAnim(Voice::Anim& a, int shape, float spd, int n, const Wavetable* other, float otherPos) {
        float x;
        if (shape <= 4) {
            const float dur = 20.0f * std::pow(0.0005f, spd / 127.0f);
            a.t += (float)n / sr; const float u = std::min(1.0f, a.t / std::max(dur, 1e-3f));
            switch (shape) { case 0: x = (std::exp(-5 * u) - 0.006738f) / 0.993262f; break; case 1: x = 1 - u; break; case 2: x = u < 0.5f ? 2 * u : 2 - 2 * u; break;
                             case 3: x = u; break; default: x = (std::exp(5 * u) - 1) / 147.413f; break; }
        } else {
            const int idx = std::max(0, std::min(17, (int)std::lround(spd / 127.0f * 17.0f)));
            const float hz = curBpm / 60.0f / kAnimBeats[idx];
            float np = a.ph + hz * (float)n / sr; if (np >= 1) { np -= std::floor(np); a.r0 = a.r1; a.r1 = rng.next(); } a.ph = np;
            const float p = a.ph;
            switch (shape) { case 5: x = 1 - p; break; case 6: x = p < 0.5f ? 2 * p : 2 - 2 * p; break; case 7: x = p < 0.5f ? 1.0f : 0.0f; break; case 8: x = p; break;
                             case 9: x = a.r0 + (a.r1 - a.r0) * p * p * (3 - 2 * p); break; case 10: x = a.r1; break;
                             default: x = other ? 0.5f + 0.5f * other->read(std::min(6, other->nLev - 1), clampf(otherPos, 0, 1) * (float)(other->frames - 1), p) : 0.5f; break; }
        }
        a.out = x; return x;
    }

    // ---------------- sequencer ----------------
    struct Ev { int off; int t; int sub; long long k; int retrigIdx; };
    void applyLocks(int t, int sub, const Step& stp) {
        if (sub < 0) { for (int p = 0; p < NUM_P; ++p) ovl[t][p] = std::nanf(""); for (int i = 0; i < stp.nLocks; ++i) ovl[t][stp.lockId[i]] = stp.lockVal[i]; }
        else { for (int p = 0; p < NUM_P; ++p) subOvl[t][sub][p] = std::nanf(""); for (int i = 0; i < stp.nLocks; ++i) subOvl[t][sub][stp.lockId[i]] = stp.lockVal[i]; }
    }
    void fireTrig(int t, int sub, const Step& stp, float bpm, int retrigN, const float* fadeMul) {
        const TrackSeq& ts = pat.t[t];
        if (retrigN == 0) applyLocks(t, sub, stp);
        const bool subMach = t < 8 && machineOf(t) == M_SUB;
        // the supertrack lane (main lane of a Subtracks track) only carries locks for the shared settings
        if (stp.kind != 1 || kindOf(t) != TK_AUDIO || (subMach && sub < 0)) { if (retrigN == 0 && t < 8) for (auto& v : voices[t]) if (v.active && (sub < 0 || v.sub == sub)) v.l1.trig((int)vp(v, t, L1MOD), vp(v, t, L1SPH)); return; }
        Voice probe; probe.sub = sub;
        const float lenV = stp.len != NONE8 ? stp.len : vp(probe, t, LEN);
        const float stepSec = 60.0f / bpm / 4.0f / kSpeeds[ts.speed];
        int gateS = lenV >= 128 ? -1 : (int)(lenV / 8.0f * stepSec * sr);
        if (stp.rtrg) gateS = std::max(1, (int)(stepSec * 16.0f / kRetrigDiv[stp.rtim] * sr * 0.9f));
        float vel = (stp.vel != NONE8 ? stp.vel : vp(probe, t, VEL)) / 127.0f;
        if (fadeMul) vel *= *fadeMul;
        if (sub >= 0) { noteOn(t, kSubNotes[sub], clampf(vel, 0.01f, 1.0f), gateS < 0 ? 1 << 30 : gateS, true, sub); return; }
        for (int i = 0; i < 4; ++i) {
            int note = stp.notes[i];
            if (i == 0 && note == NONE8) note = (int)pv(t, NOTE);
            if (note == NONE8) continue;
            noteOn(t, note, clampf(vel, 0.01f, 1.0f), gateS < 0 ? 1 << 30 : gateS, true);
        }
    }

    bool evalCond(int t, int sub, const Step& s, long long loop) {
        bool& lc = sub < 0 ? lastCond[t] : lastCondSub[t][sub]; bool& hc = sub < 0 ? hadCond[t] : hadCondSub[t][sub];
        const int c = s.cond; bool ok = true; bool counts = true;
        Voice probe; probe.sub = sub;
        const float prob = (s.prob != NONE8 ? s.prob : (t < 8 ? vp(probe, t, PROB) : pv(t, PROB)));
        if (c == 1) ok = fill.load(); else if (c == 2) ok = !fill.load();
        else if (c == 3 || c == 4) { ok = (c == 3) == lc; counts = false; }
        else if (c == 5 || c == 6) {
            if (sub < 0) { const int nb = t - 1; ok = nb >= 0 && hadCond[nb] && ((c == 5) == lastCond[nb]); }
            else { const int nb = sub - 1; ok = nb >= 0 && hadCondSub[t][nb] && ((c == 5) == lastCondSub[t][nb]); }
        }
        else if (c == 7) ok = loop == 0; else if (c == 8) ok = loop != 0;
        else if (c >= 9) { const auto& ct = conds(); const bool hit = (loop % ct.b[c]) == ct.a[c] - 1; ok = ct.neg[c] ? !hit : hit; }
        if (ok && prob < 100) { ok = rng.next() * 100.0f < prob; }
        if (counts && (c != 0 || prob < 100)) { lc = ok; hc = true; }
        return ok;
    }

    // ---------------- block ----------------
    struct HostInfo { bool playing = false; double ppq = 0; double bpm = 120; };
    struct MidiEv { int off; int type; int ch; int note; float vel; }; // type 1 on, 0 off, 2 pitch bend (vel -1..1), 3 CC (note = CC number, vel 0..1), 4 channel aftertouch

    const Step& laneStep(int t, int sub, long long k) const { const int L = std::max<int>(1, pat.t[t].length); return sub < 0 ? pat.t[t].steps[k % L] : pat.sub[t][sub][k % L]; }
    // Euclidean mode: which steps the two generators fill (cached per track)
    bool eucMode(int t) const { return base[t][EUC].load(std::memory_order_relaxed) >= 0.5f; }
    bool eucStep(int t, int idx) {
        auto& c = euc[t]; const int L = std::max<int>(1, pat.t[t].length);
        const int key[6] = {L, (int)base[t][PL1].load(), (int)base[t][PL2].load(), (int)base[t][RO1].load() * 4 + (int)base[t][EOP].load(), (int)base[t][RO2].load(), (int)base[t][TRO].load()};
        if (std::memcmp(key, c.key, sizeof key) != 0) {
            std::memcpy(c.key, key, sizeof key); for (auto& b : c.bits) b = 0;
            const int p1 = key[1], p2 = key[2], op = (int)base[t][EOP].load(), r1 = (int)base[t][RO1].load(), r2 = key[4], tro = key[5];
            for (int j = 0; j < L; ++j) {
                const int jj = (((j - tro) % L) + L) % L;
                const bool a = eucHit(jj, p1, L, r1), b = eucHit(jj, p2, L, r2);
                const bool on = op == 0 ? (a || b) : op == 1 ? (a != b) : op == 2 ? (a && b) : (a && !b);
                if (on) c.bits[j >> 6] |= 1ull << (j & 63);
            }
        }
        return idx >= 0 && idx < MAX_STEPS && ((c.bits[idx >> 6] >> (idx & 63)) & 1);
    }
    // The step that plays at k: in Euclidean mode a generated step is always a note trig (with the step's own locks, if any).
    bool effStep(int t, int sub, long long k, Step& out) {
        const Step& st = laneStep(t, sub, k);
        if (sub < 0 && eucMode(t)) { const int idx = (int)(k % std::max<int>(1, pat.t[t].length)); if (!eucStep(t, idx)) return false; out = st; out.kind = 1; return true; }
        if (st.empty()) return false;
        out = st; return true;
    }

    // ---------------- pattern switching (audio thread) ----------------
    void switchTo(int slot) {
        slot = std::max(0, std::min(NUM_SLOTS - 1, slot));
        switchCount.fetch_add(1, std::memory_order_acq_rel);
        if (const PatSlot* ps = slots[slot].load(std::memory_order_acquire)) {
            for (int t = 0; t < NUM_TRACKS; ++t) for (int p = 0; p < NUM_P; ++p) if (p != LEVEL) base[t][p].store(ps->kit.base[t][p], std::memory_order_relaxed);
            for (int t = 0; t < 8; ++t) for (int sb = 0; sb < NUM_SUB; ++sb) for (int p = 0; p < NUM_P; ++p) subBase[t][sb][p].store(ps->kit.sub[t][sb][p], std::memory_order_relaxed);
            unpackPattern(*ps, pat, *blank);
        } else clearSequence(pat, *blank);
        curSlot = slot; playingSlot.store(slot);
        switchCount.fetch_add(1, std::memory_order_release);
        clearLocks();
        for (int t = 0; t < NUM_TRACKS; ++t) { lastCond[t] = hadCond[t] = false; lastPlayedK[t] = -1000000; }
        for (int t = 0; t < 8; ++t) for (int sb = 0; sb < NUM_SUB; ++sb) { lastCondSub[t][sb] = hadCondSub[t][sb] = false; lastPlayedKSub[t][sb] = -1000000; }
    }
    int slotChange(int s) const { if (s == curSlot) return patternChangeSteps(pat); const PatSlot* ps = slots[s].load(std::memory_order_acquire); return ps ? ps->changeSteps : 16; }
    // Where the sequencer is at song position m (in 1X steps from the start of FL's timeline): switches pattern if needed,
    // sets seqBase (where the tracks' step 1 is) and returns the next position where that could change.
    double locate(double m, bool jumped, double eps) {
        seqSilent = false; effMute = (uint16_t)(globalMute.load() & 0xFFFF);
        if (seqMode.load() == 1 && playList.n > 0) {               // chain or song: the position follows FL's timeline
            double total = 0; for (int r = 0; r < playList.n; ++r) { const auto& row = playList.rows[r]; total += (double)(row.len ? row.len : slotChange(row.pat)) * std::max<int>(1, row.reps); }
            if (total <= 0) total = 16;
            double mm = m;
            if (m < 0) mm = 0;
            if (mm >= total - eps) { if (!playList.loop) { seqSilent = true; songEnded.store(true); songRow.store(playList.n); return 1e18; } mm = std::fmod(mm, total); if (mm > total - eps) mm = 0; }
            songEnded.store(false);
            double acc = 0; int r = 0; double L = 16;
            for (; r < playList.n; ++r) { const auto& row = playList.rows[r]; L = (double)(row.len ? row.len : slotChange(row.pat)); const double tt = L * std::max<int>(1, row.reps); if (mm < acc + tt - eps) break; acc += tt; }
            if (r >= playList.n) { r = playList.n - 1; }
            const auto& row = playList.rows[r];
            if (row.pat != curSlot) { switchTo(row.pat); L = (double)(row.len ? row.len : slotChange(row.pat)); }
            const double off = std::max(0.0, mm - acc); const int rep = std::min(std::max<int>(1, row.reps) - 1, (int)std::floor((off + eps) / std::max(1.0, L)));
            patStartM = m - (off - rep * L);
            songRow.store(r); songRep.store(rep); rowProgress.store((float)((off) / std::max(1.0, L * std::max<int>(1, row.reps))));
            if (row.muteSet) effMute = (uint16_t)(effMute | row.mute); else effMute = (uint16_t)(effMute | pat.hdr.mute);
            double next = patStartM + L;
            seqBase = patStartM;
            if (pat.hdr.reset > 0) { const double R = pat.hdr.reset; seqBase = patStartM + std::floor((m - patStartM + eps) / R) * R; next = std::min(next, seqBase + R); }
            return next;
        }
        songRow.store(-1);
        double change = patternChangeSteps(pat);
        if (jumped) patStartM = std::floor((m + eps) / change) * change;
        const int c = cue.load();
        double next = 1e18;
        if (c >= 0 || tempReturn >= 0) {
            const int mode = c >= 0 ? transMode.load() : TR_SEQ;
            const double tol = 2.0 * eps;   // a block can start up to one sample after the boundary
            const double b = (mode == TR_SEQ) ? patStartM + std::ceil((m - patStartM - tol) / change) * change : std::ceil(m - tol);
            if (m >= b - eps) {
                const int target = c >= 0 ? c : tempReturn, from = curSlot;
                if (c >= 0) cue.store(-1);
                if (mode == TR_TEMP) { if (tempReturn < 0) tempReturn = from; } else tempReturn = -1;
                if (target != curSlot || mode == TR_START) switchTo(target);
                if (mode == TR_SEQ || mode == TR_START) patStartM = b;
                change = patternChangeSteps(pat);
            } else next = b;
        }
        if (tempReturn >= 0) next = std::min(next, patStartM + std::ceil((m - patStartM + eps) / change) * change);   // TEMP JUMP goes back at the pattern end
        effMute = (uint16_t)(effMute | pat.hdr.mute);
        seqBase = patStartM;
        if (pat.hdr.reset > 0) { const double R = pat.hdr.reset; seqBase = patStartM + std::floor((m - patStartM + eps) / R) * R; next = std::min(next, seqBase + R); }
        return next;
    }
    // Entry point for each host block: splits it where a pattern change or track reset falls, so the new pattern starts on the exact sample.
    void run(float** out, int numOutPairs, int n, const HostInfo& hi, const MidiEv* midi, int nMidi) {
        n = std::min(n, maxBlock);
        const int fs = forceSlot.exchange(-1); if (fs >= 0) { curSlot = fs; playingSlot.store(fs); }
        if (!hi.playing) {
            const int c = cue.load(); if (c >= 0 && seqMode.load() == 0) { cue.store(-1); tempReturn = -1; if (c != curSlot) switchTo(c); }
            effMute = (uint16_t)(globalMute.load() & 0xFFFF); expectM = -1e18;
            process(out, numOutPairs, n, hi, midi, nMidi); return;
        }
        const double bpm = std::max(20.0, hi.bpm), spb = 4.0 * bpm / 60.0 / sr, eps = spb * 0.5;
        const double m0 = hi.ppq * 4.0;
        bool jumped = !wasPlaying || std::fabs(m0 - expectM) > 0.25;
        int done = 0;
        while (done < n) {
            const double m = m0 + done * spb;
            const double next = locate(m, jumped, eps); jumped = false;
            int len = n - done;
            if (next < m + len * spb) len = std::max(1, std::min(n - done, (int)std::ceil((next - m) / spb - 1e-9)));
            int a = 0, cnt = 0; while (a < nMidi && midi[a].off < done) ++a; while (a + cnt < nMidi && midi[a + cnt].off < done + len) ++cnt;
            MidiEv mv[256]; const int cm = std::min(cnt, 256); for (int i = 0; i < cm; ++i) { mv[i] = midi[a + i]; mv[i].off -= done; }
            float* o[2 * NUM_OUTS]; for (int i = 0; i < 2 * numOutPairs && i < 2 * NUM_OUTS; ++i) o[i] = out[i] ? out[i] + done : nullptr;
            HostInfo h2 = hi; h2.ppq = m / 4.0;
            process(o, numOutPairs, len, h2, mv, cm);
            done += len;
        }
        expectM = m0 + n * spb;
    }

    void process(float** out, int numOutPairs, int n, const HostInfo& hi, const MidiEv* midi, int nMidi) {
        n = std::min(n, maxBlock);
        for (int t = 0; t < NUM_TRACKS; ++t) { std::fill(trk[t][0], trk[t][0] + n, 0.0f); std::fill(trk[t][1], trk[t][1] + n, 0.0f); }
        for (int o = 0; o < NUM_OUTS; ++o) { std::fill(outs[o][0], outs[o][0] + n, 0.0f); std::fill(outs[o][1], outs[o][1] + n, 0.0f); }
        for (int t = 0; t < 8; ++t) for (int k = 0; k < 3; ++k) for (int c = 0; c < 2; ++c) std::fill(inj[t][k][c], inj[t][k][c] + n, 0.0f);
        for (auto& a : altUsedAny) a = false;
        const float bpm = (float)std::max(20.0, hi.bpm); curBpm = bpm;
        if (wasPlaying && !hi.playing) { for (auto& tv : voices) for (auto& v : tv) if (v.active && v.gateLeft >= 0) releaseVoice(v);
            for (auto& a : arp) { int k = 0; for (int i = 0; i < a.n; ++i) if (a.gate[i] < 0) { a.note[k] = a.note[i]; a.gate[k] = a.gate[i]; a.vel[k] = a.vel[i]; ++k; } a.n = k; if (!k) a.run = false; } }
        if (!wasPlaying && hi.playing) {
            for (int t = 0; t < NUM_TRACKS; ++t) { lastCond[t] = hadCond[t] = false; lastPlayedK[t] = -1000000; }
            for (int t = 0; t < 8; ++t) for (int s = 0; s < NUM_SUB; ++s) { lastCondSub[t][s] = hadCondSub[t][s] = false; lastPlayedKSub[t][s] = -1000000; }
            clearLocks();
        }
        wasPlaying = hi.playing;

        // collect sequencer events (sample-accurate)
        Ev evs[768]; int nev = 0; bool trigged[NUM_TRACKS] = {};
        for (int t = 0; t < NUM_TRACKS; ++t) { trigged[t] = liveTrig[t]; liveTrig[t] = false; }
        if (hi.playing && !seqSilent) {
            const double ppqPerSample = bpm / 60.0 / sr;
            auto scanLane = [&](int t, int sub) {
                const TrackSeq& ts = pat.t[t]; const float spd = kSpeeds[ts.speed];
                const double s0 = (hi.ppq * 4.0 - seqBase) * spd, s1 = ((hi.ppq + ppqPerSample * n) * 4.0 - seqBase) * spd;
                for (long long k = (long long)std::floor(s0) - 17; k <= (long long)std::ceil(s1) + 1; ++k) {
                    if (k < 0) continue;
                    Step st; if (!effStep(t, sub, k, st)) continue;
                    double te = (double)k + st.micro / 24.0;
                    if ((k & 1) && pat.swing > 50) te += (pat.swing - 50.0) / 50.0;
                    if (te >= s0 && te < s1 && nev < 760) evs[nev++] = {(int)((te - s0) / (s1 - s0) * n), t, sub, k, 0};
                    if (st.kind == 1 && st.rtrg) {
                        Voice probe; probe.sub = sub;
                        const double iv = 16.0 / kRetrigDiv[st.rtim]; const float lenV = st.len != NONE8 ? st.len : (t < 8 ? vp(probe, t, LEN) : pv(t, LEN));
                        const double lenSteps = lenV >= 128 ? 1e9 : lenV / 8.0;
                        for (int j = 1; j < 256; ++j) { const double tr = te + j * iv; if (tr >= te + lenSteps || tr >= s1) break;
                            if (tr >= s0 && nev < 760) evs[nev++] = {(int)((tr - s0) / (s1 - s0) * n), t, sub, k, j}; }
                    }
                }
            };
            for (int t = 0; t < NUM_TRACKS; ++t) {
                if ((effMute >> t) & 1) continue;          // muted tracks don't trig (their sound still rings out)
                scanLane(t, -1);
                if (t < 8 && machineOf(t) == M_SUB) for (int s = 0; s < NUM_SUB; ++s) scanLane(t, s);
            }
            std::sort(evs, evs + nev, [](const Ev& a, const Ev& b) { return a.off < b.off || (a.off == b.off && (a.t < b.t || (a.t == b.t && a.sub < b.sub))); });
        }
        // render in segments between events
        int cur = 0, ei = 0, mi = 0;
        while (cur < n) {
            int next = n;
            if (ei < nev) next = std::min(next, evs[ei].off);
            if (mi < nMidi) next = std::min(next, midi[mi].off);
            for (int t = 0; t < 8; ++t) if (arp[t].run) next = std::min(next, cur + std::max(0, (int)std::ceil(arp[t].wait - 1e-9)));
            if (next > cur) { renderAudioTracks(cur, next - cur, bpm);
                const int d = next - cur;
                for (auto& a : arp) { if (!a.run && a.n == 0) continue; a.wait -= d;
                    int k = 0; for (int i = 0; i < a.n; ++i) { if (a.gate[i] >= 0) { a.gate[i] -= d; if (a.gate[i] <= 0) continue; } a.note[k] = a.note[i]; a.gate[k] = a.gate[i]; a.vel[k] = a.vel[i]; ++k; } a.n = k; }
                cur = next; }
            while (ei < nev && evs[ei].off <= cur) {
                const Ev& e = evs[ei++]; const TrackSeq& ts = pat.t[e.t]; Step st; if (!effStep(e.t, e.sub, e.k, st)) continue;
                long long& lp = e.sub < 0 ? lastPlayedK[e.t] : lastPlayedKSub[e.t][e.sub];
                if (e.retrigIdx == 0) {
                    const long long loop = e.k / std::max<int>(1, ts.length);
                    if (evalCond(e.t, e.sub, st, loop)) { lp = e.k; fireTrig(e.t, e.sub, st, bpm, 0, nullptr); trigged[e.t] = true; }
                } else if (lp == e.k) {
                    Voice probe; probe.sub = e.sub;
                    const float lenV = st.len != NONE8 ? st.len : (e.t < 8 ? vp(probe, e.t, LEN) : pv(e.t, LEN)); const double lenSteps = lenV >= 128 ? 16.0 : lenV / 8.0;
                    const float x = (float)clampf((float)(e.retrigIdx * 16.0 / kRetrigDiv[st.rtim] / lenSteps), 0, 1), rv = ((int)st.rvel - 128) / 127.0f;
                    const float mul = rv < 0 ? 1 + rv * x : 1 - rv + rv * x;
                    fireTrig(e.t, e.sub, st, bpm, e.retrigIdx, &mul);
                }
            }
            while (mi < nMidi && midi[mi].off <= cur) {
                const MidiEv& m = midi[mi++]; const int t = m.ch - 1;
                if (t < 0 || t >= 8) continue;
                if (m.type == 1) liveNoteOn(t, m.note, m.vel); else if (m.type == 0) liveNoteOff(t, m.note);
                else if (m.type == 2) ctl[t][0] = clampf(m.vel, -1, 1);
                else if (m.type == 4) ctl[t][1] = clampf(m.vel, 0, 1);
                else if (m.type == 3 && m.note == 1) ctl[t][2] = clampf(m.vel, 0, 1);
                else if (m.type == 3 && m.note == 2) ctl[t][3] = clampf(m.vel, 0, 1);
            }
            for (int t = 0; t < 8; ++t) { auto& a = arp[t]; if (!a.run) continue;
                if (!arpOn(t)) { a.run = false; a.n = 0; continue; }
                if (a.wait <= 0.5) { arpTick(t, bpm); a.wait += std::max(16.0, arpTickSamples(t, bpm)); } }
        }
        // FX, routing, mixing (block level)
        FxCtx ctx; ctx.sr = sr; ctx.bpm = bpm;
        // FX LFOs (block rate): LFO 2 first so it can move LFO 1's speed or depth
        for (int t = 0; t < NUM_TRACKS; ++t) {
            for (auto& m : xmod[t]) m = 0;
            if (pv(t, XL1DEP) == 0 && pv(t, XL2DEP) == 0) continue;
            const float sps = bpm / 60.0f * 4.0f * kSpeeds[pat.t[t].speed];
            if (trigged[t]) { xlfo[t][0].trig((int)pv(t, XL1MOD), pv(t, XL1SPH)); xlfo[t][1].trig((int)pv(t, XL2MOD), pv(t, XL2SPH)); }
            float spd1 = pv(t, XL1SPD), dep1 = pv(t, XL1DEP);
            const float o2 = xlfo[t][1].run(n, sr, sps, pv(t, XL2SPD), kMult[std::max(0, std::min(11, (int)pv(t, XL2MUL)))], pv(t, XL2FAD), (int)pv(t, XL2WAV), pv(t, XL2SPH), (int)pv(t, XL2MOD)) * pv(t, XL2DEP) / 64.0f;
            const int d2 = (int)pv(t, XL2DST);
            if (d2 == 20) spd1 = clampf(spd1 + o2 * 64.0f, -64, 63); else if (d2 == 21) dep1 = clampf(dep1 + o2 * 64.0f, -64, 63); else if (d2 >= 1 && d2 <= 19) xmod[t][d2 - 1] += o2 * 127.0f;
            const float o1 = xlfo[t][0].run(n, sr, sps, spd1, kMult[std::max(0, std::min(11, (int)pv(t, XL1MUL)))], pv(t, XL1FAD), (int)pv(t, XL1WAV), pv(t, XL1SPH), (int)pv(t, XL1MOD)) * dep1 / 64.0f;
            const int d1 = (int)pv(t, XL1DST); if (d1 >= 1 && d1 <= 19) xmod[t][d1 - 1] += o1 * 127.0f;
        }
        auto fxRun = [&](int t, int slot, FxSlot* unit = nullptr, float* bl = nullptr, float* br = nullptr) {
            const int type = (int)pv(t, slot == 0 ? FX1T : FX2T); if (type == FX_BYPASS) return;
            float p[8]; for (int i = 0; i < 8; ++i) p[i] = clampf(pv(t, (slot == 0 ? F1A : F2A) + i) + xmod[t][slot * 8 + i], 0, 127);
            ctx.stepsPerSec = bpm / 60.0f * 4.0f * kSpeeds[pat.t[t].speed]; ctx.noteTrig = trigged[t];
            ctx.loopSteps = pat.t[t].length; ctx.playing = hi.playing; ctx.stepPos = hi.playing ? (hi.ppq * 4.0 - seqBase) * kSpeeds[pat.t[t].speed] : -1.0;
            ctx.scL = ctx.scR = nullptr; ctx.pulse = pat.t[t].pulse[slot];
            if (type == FX_COMP && t >= 8 && kindOf(t) != TK_SEND) {   // sidechain source (bus and mix tracks): 1-8 tracks, 9-12 buses
                const int scs = std::max(0, std::min(12, (int)std::lround(p[5] / 127.0f * 12.0f)));
                const int src = scs == 0 ? -1 : scs <= 8 ? scs - 1 : 8 + (scs - 9);
                if (src >= 0 && src != t) { ctx.scL = trk[src][0]; ctx.scR = trk[src][1]; }
            }
            ctx.gate = false; if (t < 8) for (const auto& v : voices[t]) if (v.active && v.gate) { ctx.gate = true; break; }
            (unit ? *unit : fx[t][slot]).process(type, p, bl ? bl : trk[t][0], br ? br : trk[t][1], n, ctx, kindOf(t) == TK_SEND);
        };
        auto addTo = [&](int dst, float g, float* const* src) {   // dst: 0 MIX(track 15), 1-4 bus, 5-11 out 2-8
            float* dl; float* dr;
            if (dst == 0) { dl = trk[15][0]; dr = trk[15][1]; } else if (dst <= 4) { dl = trk[7 + dst][0]; dr = trk[7 + dst][1]; }
            else { const int o = std::min(NUM_OUTS - 1, dst - 4); dl = outs[o][0]; dr = outs[o][1]; }
            for (int i = 0; i < n; ++i) { dl[i] += src[0][i] * g; dr[i] += src[1][i] * g; }
        };
        auto routeTrack = [&](int t, bool allowBus) {
            int r = (int)pv(t, ROUT); if (!allowBus && r >= 1 && r <= 4) r = 0;
            const float lv = levelGain(pv(t, LEVEL));
            float* src[2] = {trk[t][0], trk[t][1]};
            for (int s = 0; s < 3; ++s) { if (kindOf(t) == TK_SEND && 12 + s <= t) continue;   // sends only feed later sends (Digitakt chorus > delay > reverb), so no loops
                const float g = clampf(pv(t, SND1 + s) + xmod[t][16 + s], 0, 127) / 127.0f; if (g > 0.001f && t != 12 + s) { float* d[2] = {trk[12 + s][0], trk[12 + s][1]}; for (int c = 0; c < 2; ++c) for (int i = 0; i < n; ++i) d[c][i] += src[c][i] * g * lv; } }
            addTo(r, lv, src);
        };
        auto addInj = [&](int t, int k) { for (int c = 0; c < 2; ++c) for (int i = 0; i < n; ++i) trk[t][c][i] += inj[t][k][c][i]; };
        for (int t = 0; t < 8; ++t) { fxRun(t, 0); addInj(t, 0); fxRun(t, 1); addInj(t, 1);
            if (altUsedAny[t]) { fxRun(t, 0, &fxAlt[t], inj[t][2][0], inj[t][2][1]); addInj(t, 2); }   // subtracks routed to FX 1 only
            routeTrack(t, true); }
        for (int t = 8; t < 12; ++t) { fxRun(t, 0); fxRun(t, 1); routeTrack(t, false); }
        for (int t = 12; t < 15; ++t) { fxRun(t, 0); routeTrack(t, false); }
        fxRun(15, 0);
        const float mixLv = levelGain(pv(15, LEVEL)), movd = pv(15, MOVD) / 127.0f;
        if (movd > 0.001f) {   // master overdrive: asymmetric soft clip, level-compensated so low settings stay at about the same loudness
            const float drv = 1.0f + movd * movd * 24.0f, comp = 1.0f / (1.0f + 0.35f * std::log2(drv));
            for (int c = 0; c < 2; ++c) for (int i = 0; i < n; ++i) { const float x = trk[15][c][i] * drv; trk[15][c][i] = (std::tanh(x + 0.08f * movd) - std::tanh(0.08f * movd)) * comp; }
        }
        for (int i = 0; i < n; ++i) { outs[0][0][i] = trk[15][0][i] * mixLv; outs[0][1][i] = trk[15][1][i] * mixLv; }
        if (recTap >= 0 && recTap < NUM_TRACKS && recDst[0] && recWrite < recCap) {   // the Recorder sampling a track (15 = the mix)
            const long long k = std::min<long long>(n, recCap - recWrite);
            for (long long i = 0; i < k; ++i) { recDst[0][recWrite + i] = trk[recTap][0][i] * (recTap == 15 ? mixLv : 1.0f); recDst[1][recWrite + i] = trk[recTap][1][i] * (recTap == 15 ? mixLv : 1.0f); }
            recWrite += k; }
        for (int o = 1; o < NUM_OUTS; ++o) if (o >= numOutPairs) for (int c = 0; c < 2; ++c) for (int i = 0; i < n; ++i) outs[0][c][i] += outs[o][c][i];
        for (int o = 0; o < numOutPairs && o < NUM_OUTS; ++o) for (int c = 0; c < 2; ++c) {
            float* d = out[o * 2 + c]; if (!d) continue;
            for (int i = 0; i < n; ++i) { float x = outs[o][c][i]; if (!(std::fabs(x) < 8.0f)) x = x == x ? clampf(x, -8, 8) : 0.0f; d[i] = x; }
        }
    }

    void renderAudioTracks(int off, int n, float bpm) {
        for (int t = 0; t < 8; ++t) {
            const float sps = bpm / 60.0f * 4.0f * kSpeeds[pat.t[t].speed];
            const float lv = levelGain(pv(t, LEVEL));
            for (auto& v : voices[t]) {
                if (!v.active) continue;
                if (v.sub < 0) { renderVoice(t, v, trk[t][0] + off, trk[t][1] + off, n, sps); continue; }
                // subtrack: render alone, then route into the track's inserts (FX 1+2 / FX 2 / none / off) and to its own sends
                std::fill(vbuf[0], vbuf[0] + n, 0.0f); std::fill(vbuf[1], vbuf[1] + n, 0.0f);
                renderVoice(t, v, vbuf[0], vbuf[1], n, sps);
                const int r = (int)spv(t, v.sub, SROUT);
                float* dl = nullptr; float* dr = nullptr;
                if (r == 0) { dl = trk[t][0] + off; dr = trk[t][1] + off; } else if (r == 1) { dl = inj[t][0][0] + off; dr = inj[t][0][1] + off; } else if (r == 2) { dl = inj[t][1][0] + off; dr = inj[t][1][1] + off; }
                else if (r == 4) { dl = inj[t][2][0] + off; dr = inj[t][2][1] + off; altUsedAny[t] = true; }
                if (dl) for (int i = 0; i < n; ++i) { dl[i] += vbuf[0][i]; dr[i] += vbuf[1][i]; }
                for (int s = 0; s < 3; ++s) { const float g = spv(t, v.sub, SND1 + s) / 127.0f * lv; if (g > 0.001f) { float* a = trk[12 + s][0] + off; float* b = trk[12 + s][1] + off; for (int i = 0; i < n; ++i) { a[i] += vbuf[0][i] * g; b[i] += vbuf[1][i] * g; } } }
            }
        }
    }
};

} // namespace dv
