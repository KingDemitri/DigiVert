// Digivert — engine: 16 tracks (8 audio, 4 bus, 3 send, 1 mix), voices, sequencer, routing. No JUCE.
#pragma once
#include "Params.h"
#include "Dsp.h"
#include "Fx.h"
#include <atomic>
#include <array>
#include <cstring>

namespace dv {

struct Sample { std::vector<float> L, R; double sr = 48000; int len() const { return (int)L.size(); } };
using SamplePtr = std::shared_ptr<const Sample>;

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
    bool setLock(int id, float v) { if (auto* p = findLock(id)) { *p = v; return true; } if (nLocks >= MAX_LOCKS) return false; lockId[nLocks] = (uint16_t)id; lockVal[nLocks++] = v; return true; }
    void clearLock(int id) { for (int i = 0; i < nLocks; ++i) if (lockId[i] == id) { lockId[i] = lockId[nLocks - 1]; lockVal[i] = lockVal[nLocks - 1]; --nLocks; return; } }
};
inline const float kSpeeds[7] = {0.125f, 0.25f, 0.5f, 0.75f, 1.0f, 1.5f, 2.0f};
inline const char* kSpeedNames[7] = {"1/8X", "1/4X", "1/2X", "3/4X", "1X", "3/2X", "2X"};
inline const float kRetrigDiv[17] = {1, 2, 3, 4, 5, 6, 8, 10, 12, 16, 20, 24, 32, 40, 48, 64, 80}; // rate 1/x, 1/16 = one per step
struct TrackSeq { uint16_t length = 16; uint8_t speed = 4; Step steps[MAX_STEPS]; };
struct Pattern { TrackSeq t[NUM_TRACKS]; float swing = 50; };   // swing 50..80 %

// ---------------- voice ----------------
struct Voice {
    bool active = false, gate = false, rev = false; int note = 60; float vel = 1; uint32_t age = 0;
    double pos = 0; float pitch = 0, pitchTarget = 0; int gateLeft = -1;  // -1 = held until note-off
    Env amp, fenv, menv; Lfo l1, l2;
    SVF mm[2], bwH[2], bwL[2]; float srrHold[2] = {0, 0}; int srrCnt = 0;
    float gL = 0, gR = 0, fadeOut = 1;
};

struct Engine {
    // ---- shared state (UI writes, audio reads)
    std::atomic<float> base[NUM_TRACKS][NUM_P];
    std::atomic<bool> fill{false};
    SamplePtr sample[8];                 // swapped with std::atomic_load/store
    // ---- audio-thread state
    float sr = 48000; int maxBlock = 512;
    Pattern pat;                         // audio copy (UI pushes a new copy via setPattern)
    float ovl[NUM_TRACKS][NUM_P];        // current parameter locks (NaN = none)
    Voice voices[8][MAX_VOICES];
    FxSlot fx[NUM_TRACKS][2];
    Lfo trackLfo[8][2];
    bool lastCond[NUM_TRACKS] = {}, hadCond[NUM_TRACKS] = {};
    long long lastPlayedK[NUM_TRACKS]; uint32_t ageCounter = 0;
    std::vector<float> buf;              // scratch: per track stereo, buses, sends, outs
    float* trk[NUM_TRACKS][2]; float* outs[NUM_OUTS][2];
    double lastSeqPos = -1; bool wasPlaying = false; Rng rng;

    // default value of a parameter on a track (send tracks start with chorus / delay / reverb, like the Digitakt)
    static float defVal(int t, int p) {
        if (t == 12 && p == FX1T) return FX_CHORUS; if (t == 13 && p == FX1T) return FX_DELAY; if (t == 14 && p == FX1T) return FX_REVERB;
        if (t == 13 && p == F1A) return 16; if (t == 13 && p == F1D) return 50;
        if (t == 14 && p == F1B) return 80; if (t == 14 && p == F1C) return 90; if (t == 14 && p == F1D) return 70;
        if (t == 12 && p == F1A) return 70; if (t == 12 && p == F1B) return 30; if (t == 12 && p == F1D) return 100;
        return kParams[p].def;
    }
    void resetParams() { for (int t = 0; t < NUM_TRACKS; ++t) for (int p = 0; p < NUM_P; ++p) base[t][p].store(defVal(t, p)); }
    Engine() {
        resetParams();
        clearLocks();
        for (auto& k : lastPlayedK) k = -1000000;
    }
    void clearLocks() { for (auto& t : ovl) for (auto& v : t) v = std::nanf(""); }

    void prepare(float sampleRate, int block) {
        sr = sampleRate; maxBlock = std::max(block, 32);
        buf.assign((size_t)(NUM_TRACKS + NUM_OUTS) * 2 * (size_t)maxBlock, 0.0f);
        float* p = buf.data();
        for (int t = 0; t < NUM_TRACKS; ++t) for (int c = 0; c < 2; ++c) { trk[t][c] = p; p += maxBlock; }
        for (int o = 0; o < NUM_OUTS; ++o) for (int c = 0; c < 2; ++c) { outs[o][c] = p; p += maxBlock; }
        for (int t = 0; t < NUM_TRACKS; ++t) for (int s = 0; s < 2; ++s) fx[t][s].prepare(sr, t < 8 ? 2.0f : 4.0f);
        for (auto& tv : voices) for (auto& v : tv) v = Voice();
    }

    inline float pv(int t, int p) const { const float o = ovl[t][p]; return o == o ? o : base[t][p].load(std::memory_order_relaxed); }

    // ---------------- voices ----------------
    struct Mods { int dst[3] = {-1, -1, -1}; float amt[3] = {0, 0, 0}; };
    inline float mp(int t, int p, const Mods& m) const {
        float v = pv(t, p);
        for (int i = 0; i < 3; ++i) if (m.dst[i] == p) v += m.amt[i] * (kParams[p].hi - kParams[p].lo) * 0.5f;
        return clampf(v, kParams[p].lo, kParams[p].hi);
    }

    void noteOn(int t, int note, float vel, int gateSamples, bool fromSeq) {
        const SamplePtr s = std::atomic_load(&sample[t]); if (!s || s->len() < 4) return;
        const int poly = std::max(1, (int)pv(t, POLY)), pmode = (int)pv(t, PMODE);
        const bool mono = pmode >= 2 || poly == 1;
        Voice* v = nullptr;
        if (mono) {
            v = &voices[t][0];
            for (int i = 1; i < MAX_VOICES; ++i) if (voices[t][i].active) voices[t][i].gate = false, voices[t][i].amp.release();
            if (pmode == 3 && v->active && v->gate) { // legato: glide, no retrigger
                v->note = note; v->pitchTarget = (float)note; if (pv(t, PORT) < 0.5f) v->pitch = (float)note;
                v->gateLeft = gateSamples; return;
            }
        } else {
            if (pv(t, REUSE) >= 0.5f) for (int i = 0; i < poly; ++i) if (voices[t][i].active && voices[t][i].note == note) { v = &voices[t][i]; break; }
            if (!v) for (int i = 0; i < poly; ++i) if (!voices[t][i].active) { v = &voices[t][i]; break; }
            if (!v) { uint32_t best = UINT32_MAX; for (int i = 0; i < poly; ++i) if (voices[t][i].age < best) { best = voices[t][i].age; v = &voices[t][i]; } }
        }
        const bool wasActive = v->active;
        const float prevPitch = v->pitch;
        v->active = true; v->gate = true; v->note = note; v->vel = vel; v->age = ++ageCounter; v->gateLeft = gateSamples; v->fadeOut = 1;
        v->pitchTarget = (float)note; v->pitch = (wasActive && pv(t, PORT) >= 0.5f && mono) ? prevPitch : (float)note;
        const int play = (int)pv(t, PLAY); const int len = s->len();
        const double st = pv(t, STRT) / 127.0 * (len - 1), en = pv(t, ENDP) / 127.0 * (len - 1), le = pv(t, LEND) / 127.0 * (len - 1);
        v->rev = (play == 1 || play == 3);
        v->pos = play == 1 ? std::max(st, en) : play == 3 ? le : std::min(st, en);
        v->amp.gate(true); v->fenv.gate(true); v->menv.gate(pv(t, MRST) >= 0.5f || !wasActive);
        v->l1.trig((int)pv(t, L1MOD), pv(t, L1SPH)); v->l2.trig((int)pv(t, L2MOD), pv(t, L2SPH));
        if (pmode == 1) { trackLfo[t][0].trig((int)pv(t, L1MOD), pv(t, L1SPH)); trackLfo[t][1].trig((int)pv(t, L2MOD), pv(t, L2SPH)); }
        if (!wasActive) for (int c = 0; c < 2; ++c) { v->mm[c].reset(); v->bwH[c].reset(); v->bwL[c].reset(); }
        (void)fromSeq;
    }
    void noteOff(int t, int note) { for (auto& v : voices[t]) if (v.active && v.gate && v.note == note && v.gateLeft < 0) { v.gate = false; v.amp.release(); v.fenv.release(); v.menv.release(); } }
    void allOff() { for (auto& tv : voices) for (auto& v : tv) v.active = false; }

    void renderVoice(int t, Voice& v, const Sample& s, float* oL, float* oR, int n, float stepsPerSec) {
        const int CR = 32;
        for (int o = 0; o < n; o += CR) {
            const int m = std::min(CR, n - o);
            // gate timing (sequencer trigs have a length)
            if (v.gateLeft >= 0) { v.gateLeft -= m; if (v.gateLeft <= 0 && v.gate) { v.gate = false; v.amp.release(); v.fenv.release(); v.menv.release(); v.gateLeft = -1; } }
            // modulation: mod env -> LFO2 -> LFO1 (each can target the next)
            Mods md; const bool ahd = pv(t, EMODE) < 0.5f;
            const float me = v.menv.run(m, sr, 0, knobTime(pv(t, MATK)), 0, knobTime(pv(t, MDEC)), pv(t, MSUS) / 127.0f, knobTime(pv(t, MREL)), false, v.gate);
            md.dst[0] = (int)pv(t, MDST) - 1; md.amt[0] = me * pv(t, MDEP) / 64.0f;
            const bool shared = pv(t, PMODE) == 1;
            Lfo& la = shared ? trackLfo[t][1] : v.l2; Lfo& lb = shared ? trackLfo[t][0] : v.l1;
            const float o2 = la.run(m, sr, stepsPerSec, mp(t, L2SPD, md), kMult[(int)mp(t, L2MUL, md)], mp(t, L2FAD, md), (int)pv(t, L2WAV), pv(t, L2SPH), (int)pv(t, L2MOD));
            md.dst[1] = (int)pv(t, L2DST) - 1; md.amt[1] = o2 * mp(t, L2DEP, md) / 64.0f;
            const float o1 = lb.run(m, sr, stepsPerSec, mp(t, L1SPD, md), kMult[(int)mp(t, L1MUL, md)], mp(t, L1FAD, md), (int)pv(t, L1WAV), pv(t, L1SPH), (int)pv(t, L1MOD));
            md.dst[2] = (int)pv(t, L1DST) - 1; md.amt[2] = o1 * mp(t, L1DEP, md) / 64.0f;

            const float hold = mp(t, AHLD, md) >= 126.5f ? -1.0f : knobTime(mp(t, AHLD, md));
            const float a = v.amp.run(m, sr, 0, knobTime(mp(t, AATK, md)), hold, knobTime(mp(t, ADEC, md)), mp(t, ASUS, md) / 127.0f, knobTime(mp(t, AREL, md)), ahd, v.gate);
            const float fe = v.fenv.run(m, sr, knobTime(mp(t, FDEL, md)) * (mp(t, FDEL, md) > 0), knobTime(mp(t, FATK, md)), 0, knobTime(mp(t, FDEC, md)), mp(t, FSUS, md) / 127.0f, knobTime(mp(t, FREL, md)), false, v.gate);
            if (v.amp.idle() && !v.gate) { v.active = false; return; }

            // pitch (+portamento)
            const float pt = knobTime(pv(t, PTIM)) * 0.5f;
            v.pitch += (v.pitchTarget - v.pitch) * (1.0f - std::exp(-(float)m / sr / std::max(pt, 1e-4f)));
            const float semis = v.pitch - 60.0f + mp(t, TUNE, md) + 12.0f * pv(t, OCT);
            const double inc = std::pow(2.0, semis / 12.0) * s.sr / sr * (v.rev ? -1.0 : 1.0);
            // filters
            const float kt = (v.note - 60) * 1.058f * mp(t, KEYT, md) / 127.0f;
            const float fq = knobHz(mp(t, FREQ, md) + mp(t, FENV, md) / 64.0f * fe * 127.0f + kt);
            const float kRes = 2.0f - 1.95f * mp(t, RESO, md) / 127.0f; const float typ = mp(t, FTYP, md) / 127.0f;
            const float baseV = mp(t, BASE, md), wid = mp(t, WDTH, md);
            const float hpHz = baseV <= 0.5f ? 0.0f : knobHz(baseV), lpHz = knobHz(baseV) * std::pow(2.0f, wid / 127.0f * 10.0f);
            for (int c = 0; c < 2; ++c) { v.mm[c].set(fq, sr, kRes); if (hpHz > 0) v.bwH[c].set(hpHz, sr, 1.414f); v.bwL[c].set(std::min(lpHz, sr * 0.45f), sr, 1.414f); }
            const bool bwLp = lpHz < 19000.0f;
            const float drive = 1.0f + mp(t, OVER, md) / 127.0f * 24.0f, odComp = 1.0f / std::sqrt(drive);
            const int chain = (int)pv(t, CHAIN);
            const float bits = 16.0f - mp(t, BR, md) / 127.0f * 15.0f, q = std::pow(2.0f, bits - 1); const int srr = 1 + (int)(mp(t, SRR, md) / 127.0f * 40.0f);
            // gains
            const int vc = (int)pv(t, VCURV); const float vv = v.vel;
            const float velG = vc == 0 ? 1.0f : vc == 1 ? std::sqrt(vv) : vc == 2 ? vv : vc == 3 ? vv * vv : 0.2f + 0.8f * vv * vv;
            const float g = a * velG * levelGain(mp(t, VOL, md)) * levelGain(mp(t, SLEV, md));
            const float pan = mp(t, PAN, md) / 64.0f; const float gl = g * std::cos((pan + 1) * kPi * 0.25f) * 1.414f, gr = g * std::sin((pan + 1) * kPi * 0.25f) * 1.414f;
            const float gl0 = v.gL, gr0 = v.gR; v.gL = gl; v.gR = gr;
            // sample bounds
            const int len = s.len(); const int play = (int)pv(t, PLAY);
            const double st = mp(t, STRT, md) / 127.0 * (len - 1), en = mp(t, ENDP, md) / 127.0 * (len - 1);
            double ls = mp(t, LSTR, md) / 127.0 * (len - 1), le = mp(t, LEND, md) / 127.0 * (len - 1); if (le < ls + 8) le = ls + 8;
            const double lo = std::min(st, en), hi = std::max(st, en), loopLen = le - ls, xf = mp(t, XFAD, md) / 127.0 * loopLen * 0.5;
            const float* dL = s.L.data(); const float* dR = s.R.empty() ? dL : s.R.data();
            for (int i = 0; i < m; ++i) {
                if (!v.active) break;
                // loop / end handling
                if (play == 2 && v.pos >= le) v.pos -= loopLen;
                else if (play == 3 && v.pos <= ls) v.pos += loopLen;
                else if ((play == 0 && v.pos >= hi) || (play == 1 && v.pos <= lo) || v.pos >= len - 1 || v.pos < 0) { v.active = false; break; }
                float x[2] = {hermite(dL, len, v.pos), hermite(dR, len, v.pos)};
                if (xf > 1 && play >= 2) {
                    const double into = play == 2 ? v.pos - (le - xf) : (ls + xf) - v.pos;
                    if (into > 0) { const float w = (float)(into / xf); const double p2 = play == 2 ? v.pos - loopLen : v.pos + loopLen;
                        x[0] = x[0] * (1 - w) + hermite(dL, len, p2) * w; x[1] = x[1] * (1 - w) + hermite(dR, len, p2) * w; }
                }
                v.pos += inc;
                for (int c = 0; c < 2; ++c) {
                    float y = x[c];
                    auto od = [&](float z) { return drive > 1.01f ? std::tanh(z * drive) * odComp : z; };
                    auto bw = [&](float z) { float l, b, h; if (hpHz > 0) { v.bwH[c].tick(z, l, b, h); z = h; } if (bwLp) { v.bwL[c].tick(z, l, b, h); z = l; } return z; };
                    auto mmf = [&](float z) { float l, b, h; v.mm[c].tick(z, l, b, h); return typ < 0.5f ? l + (b - l) * typ * 2 : b + (h - b) * (typ - 0.5f) * 2; };
                    if (bits < 15.9f) y = std::round(y * q) / q;
                    switch (chain) { case 0: y = mmf(bw(od(y))); break; case 1: y = bw(mmf(od(y))); break; case 2: y = mmf(od(bw(y))); break;
                                     case 3: y = od(mmf(bw(y))); break; case 4: y = bw(od(mmf(y))); break; default: y = od(bw(mmf(y))); }
                    x[c] = y;
                }
                if (srr > 1) { if (++v.srrCnt >= srr) { v.srrCnt = 0; v.srrHold[0] = x[0]; v.srrHold[1] = x[1]; } x[0] = v.srrHold[0]; x[1] = v.srrHold[1]; }
                const float w = (float)i / (float)m;
                oL[o + i] += x[0] * (gl0 + (gl - gl0) * w); oR[o + i] += x[1] * (gr0 + (gr - gr0) * w);
            }
            if (!v.active) return;
        }
    }

    // ---------------- sequencer ----------------
    struct Ev { int off; int t; long long k; int retrigIdx; };
    void fireTrig(int t, const Step& stp, long long k, int off, float bpm, int retrigN, const float* fadeMul) {
        (void)off; (void)k;
        const TrackSeq& ts = pat.t[t];
        if (retrigN == 0) { for (int p = 0; p < NUM_P; ++p) ovl[t][p] = std::nanf(""); for (int i = 0; i < stp.nLocks; ++i) ovl[t][stp.lockId[i]] = stp.lockVal[i]; }
        if (stp.kind != 1 || kindOf(t) != TK_AUDIO) { if (retrigN == 0) for (auto& v : voices[t]) if (v.active) { v.l1.trig((int)pv(t, L1MOD), pv(t, L1SPH)); } return; }
        const float lenV = stp.len != NONE8 ? stp.len : pv(t, LEN);
        const float stepSec = 60.0f / bpm / 4.0f / kSpeeds[ts.speed];
        int gateS = lenV >= 128 ? -1 : (int)(lenV / 8.0f * stepSec * sr);
        if (stp.rtrg) gateS = std::max(1, (int)(stepSec * 16.0f / kRetrigDiv[stp.rtim] * sr * 0.9f));
        float vel = (stp.vel != NONE8 ? stp.vel : pv(t, VEL)) / 127.0f;
        if (fadeMul) vel *= *fadeMul;
        for (int i = 0; i < 4; ++i) {
            int note = stp.notes[i];
            if (i == 0 && note == NONE8) note = (int)pv(t, NOTE);
            if (note == NONE8) continue;
            noteOn(t, note, clampf(vel, 0.01f, 1.0f), gateS < 0 ? 1 << 30 : gateS, true);
        }
    }

    bool evalCond(int t, const Step& s, long long loop) {
        const int c = s.cond; bool ok = true; bool counts = true;
        const float prob = (s.prob != NONE8 ? s.prob : pv(t, PROB));
        if (c == 1) ok = fill.load(); else if (c == 2) ok = !fill.load();
        else if (c == 3 || c == 4) { ok = (c == 3) == lastCond[t]; counts = false; }
        else if (c == 5 || c == 6) { const int nb = t - 1; ok = nb >= 0 && hadCond[nb] && ((c == 5) == lastCond[nb]); }
        else if (c == 7) ok = loop == 0; else if (c == 8) ok = loop != 0;
        else if (c >= 9) { const auto& ct = conds(); const bool hit = (loop % ct.b[c]) == ct.a[c] - 1; ok = ct.neg[c] ? !hit : hit; }
        if (ok && prob < 100) { ok = rng.next() * 100.0f < prob; }
        if (counts && (c != 0 || prob < 100)) { lastCond[t] = ok; hadCond[t] = true; }
        return ok;
    }

    // ---------------- block ----------------
    struct HostInfo { bool playing = false; double ppq = 0; double bpm = 120; };
    struct MidiEv { int off; int type; int ch; int note; float vel; }; // type 1 on, 0 off

    void setTrackSample(int t, SamplePtr s) { std::atomic_store(&sample[t], std::move(s)); }

    void process(float** out, int numOutPairs, int n, const HostInfo& hi, const MidiEv* midi, int nMidi) {
        n = std::min(n, maxBlock);
        for (int t = 0; t < NUM_TRACKS; ++t) { std::fill(trk[t][0], trk[t][0] + n, 0.0f); std::fill(trk[t][1], trk[t][1] + n, 0.0f); }
        for (int o = 0; o < NUM_OUTS; ++o) { std::fill(outs[o][0], outs[o][0] + n, 0.0f); std::fill(outs[o][1], outs[o][1] + n, 0.0f); }
        const float bpm = (float)std::max(20.0, hi.bpm);
        if (wasPlaying && !hi.playing) { for (auto& tv : voices) for (auto& v : tv) if (v.active && v.gateLeft >= 0) { v.gate = false; v.amp.release(); } }
        if (!wasPlaying && hi.playing) { for (int t = 0; t < NUM_TRACKS; ++t) { lastCond[t] = hadCond[t] = false; lastPlayedK[t] = -1000000; } clearLocks(); }
        wasPlaying = hi.playing;

        // collect sequencer events (sample-accurate)
        Ev evs[512]; int nev = 0; bool trigged[NUM_TRACKS] = {};
        if (hi.playing) {
            const double ppqPerSample = bpm / 60.0 / sr;
            for (int t = 0; t < NUM_TRACKS; ++t) {
                const TrackSeq& ts = pat.t[t]; const float spd = kSpeeds[ts.speed]; const int L = std::max<int>(1, ts.length);
                const double s0 = hi.ppq * 4.0 * spd, s1 = (hi.ppq + ppqPerSample * n) * 4.0 * spd;
                for (long long k = (long long)std::floor(s0) - 17; k <= (long long)std::ceil(s1) + 1; ++k) {
                    if (k < 0) continue;
                    const Step& st = ts.steps[k % L]; if (st.empty()) continue;
                    double te = (double)k + st.micro / 24.0;
                    if ((k & 1) && pat.swing > 50) te += (pat.swing - 50.0) / 50.0;
                    if (te >= s0 && te < s1 && nev < 500) evs[nev++] = {(int)((te - s0) / (s1 - s0) * n), t, k, 0};
                    if (st.kind == 1 && st.rtrg) {
                        const double iv = 16.0 / kRetrigDiv[st.rtim]; const float lenV = st.len != NONE8 ? st.len : pv(t, LEN);
                        const double lenSteps = lenV >= 128 ? 1e9 : lenV / 8.0;
                        for (int j = 1; j < 256; ++j) { const double tr = te + j * iv; if (tr >= te + lenSteps || tr >= s1) break;
                            if (tr >= s0 && nev < 500) evs[nev++] = {(int)((tr - s0) / (s1 - s0) * n), t, k, j}; }
                    }
                }
            }
            std::sort(evs, evs + nev, [](const Ev& a, const Ev& b) { return a.off < b.off || (a.off == b.off && a.t < b.t); });
        }
        // render in segments between events
        int cur = 0, ei = 0, mi = 0;
        while (cur < n) {
            int next = n;
            if (ei < nev) next = std::min(next, evs[ei].off);
            if (mi < nMidi) next = std::min(next, midi[mi].off);
            if (next > cur) { renderAudioTracks(cur, next - cur, bpm); cur = next; }
            while (ei < nev && evs[ei].off <= cur) {
                const Ev& e = evs[ei++]; const TrackSeq& ts = pat.t[e.t]; const Step& st = ts.steps[e.k % std::max<int>(1, ts.length)];
                if (e.retrigIdx == 0) {
                    const long long loop = e.k / std::max<int>(1, ts.length);
                    if (evalCond(e.t, st, loop)) { lastPlayedK[e.t] = e.k; fireTrig(e.t, st, e.k, e.off, bpm, 0, nullptr); trigged[e.t] = true; }
                } else if (lastPlayedK[e.t] == e.k) {
                    const float lenV = st.len != NONE8 ? st.len : pv(e.t, LEN); const double lenSteps = lenV >= 128 ? 16.0 : lenV / 8.0;
                    const float x = (float)clampf((float)(e.retrigIdx * 16.0 / kRetrigDiv[st.rtim] / lenSteps), 0, 1), rv = ((int)st.rvel - 128) / 127.0f;
                    const float mul = rv < 0 ? 1 + rv * x : 1 - rv + rv * x;
                    fireTrig(e.t, st, e.k, e.off, bpm, e.retrigIdx, &mul);
                }
            }
            while (mi < nMidi && midi[mi].off <= cur) {
                const MidiEv& m = midi[mi++]; const int t = m.ch - 1;
                if (t < 0 || t >= 8) continue;
                if (m.type == 1) noteOn(t, m.note, m.vel, -1, false); else noteOff(t, m.note);
            }
        }
        // FX, routing, mixing (block level)
        FxCtx ctx; ctx.sr = sr; ctx.bpm = bpm;
        auto fxRun = [&](int t, int slot) {
            const int type = (int)pv(t, slot == 0 ? FX1T : FX2T); if (type == FX_BYPASS) return;
            float p[8]; for (int i = 0; i < 8; ++i) p[i] = pv(t, (slot == 0 ? F1A : F2A) + i);
            ctx.stepsPerSec = bpm / 60.0f * 4.0f * kSpeeds[pat.t[t].speed]; ctx.noteTrig = trigged[t];
            fx[t][slot].process(type, p, trk[t][0], trk[t][1], n, ctx, kindOf(t) == TK_SEND);
        };
        auto addTo = [&](int dst, int t, float g, float* const* src) {   // dst: 0 MIX(track 15), 1-4 bus, 5-11 out 2-8
            float* dl; float* dr;
            if (dst == 0) { dl = trk[15][0]; dr = trk[15][1]; } else if (dst <= 4) { dl = trk[7 + dst][0]; dr = trk[7 + dst][1]; }
            else { const int o = dst - 4; dl = outs[o][0]; dr = outs[o][1]; }
            (void)t; for (int i = 0; i < n; ++i) { dl[i] += src[0][i] * g; dr[i] += src[1][i] * g; }
        };
        auto routeTrack = [&](int t, bool allowBus) {
            int r = (int)pv(t, ROUT); if (!allowBus && r >= 1 && r <= 4) r = 0;
            const float lv = levelGain(pv(t, LEVEL));
            float* src[2] = {trk[t][0], trk[t][1]};
            if (kindOf(t) != TK_SEND) for (int s = 0; s < 3; ++s) { const float g = pv(t, SND1 + s) / 127.0f; if (g > 0.001f && t != 12 + s) { float* d[2] = {trk[12 + s][0], trk[12 + s][1]}; for (int c = 0; c < 2; ++c) for (int i = 0; i < n; ++i) d[c][i] += src[c][i] * g * lv; } }
            addTo(r, t, lv, src);
        };
        for (int t = 0; t < 8; ++t) { fxRun(t, 0); fxRun(t, 1); routeTrack(t, true); }
        for (int t = 8; t < 12; ++t) { fxRun(t, 0); fxRun(t, 1); routeTrack(t, false); }
        for (int t = 12; t < 15; ++t) { fxRun(t, 0); routeTrack(t, false); }
        fxRun(15, 0);
        // main = mix track
        const float mixLv = levelGain(pv(15, LEVEL));
        for (int i = 0; i < n; ++i) { outs[0][0][i] = trk[15][0][i] * mixLv; outs[0][1][i] = trk[15][1][i] * mixLv; }
        // hand out (outputs the host doesn't have fall back into main)
        for (int o = 1; o < NUM_OUTS; ++o) if (o >= numOutPairs) for (int c = 0; c < 2; ++c) for (int i = 0; i < n; ++i) outs[0][c][i] += outs[o][c][i];
        for (int o = 0; o < numOutPairs && o < NUM_OUTS; ++o) for (int c = 0; c < 2; ++c) {
            float* d = out[o * 2 + c]; if (!d) continue;
            for (int i = 0; i < n; ++i) { float x = outs[o][c][i]; if (!(std::fabs(x) < 8.0f)) x = x == x ? clampf(x, -8, 8) : 0.0f; d[i] = x; }
        }
    }

    void renderAudioTracks(int off, int n, float bpm) {
        for (int t = 0; t < 8; ++t) {
            const SamplePtr s = std::atomic_load(&sample[t]); if (!s) continue;
            const float sps = bpm / 60.0f * 4.0f * kSpeeds[pat.t[t].speed];
            for (auto& v : voices[t]) if (v.active) renderVoice(t, v, *s, trk[t][0] + off, trk[t][1] + off, n, sps);
        }
    }
};

} // namespace dv
