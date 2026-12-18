// Digivert — FX machines (stage 1 set). One FxSlot holds the state for every type so switching type never allocates.
#pragma once
#include "Dsp.h"
#include "Params.h"

namespace dv {

struct FxCtx { float sr = 48000, bpm = 120, stepsPerSec = 8; bool noteTrig = false, gate = false, playing = false; double stepPos = -1; int loopSteps = 16; const float* scL = nullptr; const float* scR = nullptr; const uint8_t* pulse = nullptr; };

struct FxSlot {
    DelayLine dl[2];          // delay / chorus / comb / freeze buffer
    DelayLine rv[8], pre[2];  // reverb FDN + pre-delay
    SVF f[4]; OnePole op[6];
    Lfo lfo; float env = 0, ph = 0, ringPh = 0, hold[2] = {0, 0}, holdCnt = 0;
    Rng rng; int dropLeft = 0, frzLeft = 0, frzLen = 0, frzPos = 0; float frzBuf = 0;
    int lastType = -1; float sr = 48000;
    // ---- stage 4 state
    DelayLine xd[4], ad[6];   // flanger / pitch / steel box tank, diffusers
    SVF sv[16]; Biquad bq[10]; OnePole dmp[8], nzf[2];
    float apz[2][6] = {}, hx1[2][8] = {}, hy1[2][8] = {}, hx2[2][8] = {}, hy2[2][8] = {}, hdly[2] = {};
    float ph2 = 0, envA = 0, envS = 0, envG = 0, mmEnv = 0, gateLvl = 0, warbV = 0, warbT = 0, warbTgt = 0;
    double pgPos = 0; uint16_t pgRand = 0x5555; int mmStage = 0; bool mmWasGate = false, wasPlaying = false; int lastCycle = -1;

    void prepare(float sampleRate, float maxDelaySec) {
        sr = sampleRate;
        for (auto& d : dl) d.alloc((int)(sr * maxDelaySec) + 8);
        static const float lens[8] = {0.0297f, 0.0371f, 0.0411f, 0.0437f, 0.0533f, 0.0617f, 0.0713f, 0.0791f};
        for (int i = 0; i < 8; ++i) rv[i].alloc((int)(sr * lens[i] * 2.2f) + 8);
        for (auto& p : pre) p.alloc((int)(sr * 0.5f) + 8);
        for (int i = 0; i < 4; ++i) xd[i].alloc((int)(sr * 0.35f) + 8);
        for (int i = 0; i < 6; ++i) ad[i].alloc((int)(sr * 0.03f) + 8);
        reset();
    }
    void reset() {
        for (auto& d : dl) d.clear();
        for (auto& d : rv) d.clear();
        for (auto& q : pre) q.clear();
        for (auto& s : f) s.reset();
        for (auto& o : op) o.z = 0;
        env = 0; dropLeft = frzLeft = 0;
        for (auto& d : xd) d.clear();
        for (auto& d : ad) d.clear();
        for (auto& s2 : sv) s2.reset();
        for (auto& b : bq) b.reset();
        for (auto& o : dmp) o.z = 0;
        nzf[0].z = nzf[1].z = 0;
        for (int c2 = 0; c2 < 2; ++c2) { hdly[c2] = 0; for (int k = 0; k < 6; ++k) apz[c2][k] = 0; for (int k = 0; k < 8; ++k) hx1[c2][k] = hy1[c2][k] = hx2[c2][k] = hy2[c2][k] = 0; }
        envA = envS = envG = mmEnv = gateLvl = 0; mmStage = 0; mmWasGate = false; pgPos = 0; lastCycle = -1;
    }
    // Multimode filter types shared with the Grainer page: LP4, LP2, BP2, HP2, LP-notch, notch 1, notch 2.
    static inline float mmFilter(SVF& a, SVF& b, float x, int type) {
        float lp, bp, hp, lp2, bp2, hp2; a.tick(x, lp, bp, hp);
        switch (type) {
            case 0: b.tick(lp, lp2, bp2, hp2); return lp2;
            case 1: return lp; case 2: return bp; case 3: return hp;
            case 4: b.tick(lp + hp, lp2, bp2, hp2); return lp2;          // notch, then low-pass
            case 5: return lp + hp;
            default: b.tick(x, lp2, bp2, hp2); return (lp + hp) * 0.5f + (lp2 + hp2) * 0.5f;   // wider notch
        }
    }
    // 90-degree phase splitter (two 4-stage allpass chains, Niemitalo coefficients).
    inline void hilbert(int ch, float x, float& re, float& im) {
        static const float ca[4] = {0.6923878f, 0.9360654322959f, 0.9882295226860f, 0.9987488452737f};
        static const float cb[4] = {0.4021921162426f, 0.8561710882420f, 0.9722909545651f, 0.9952884791278f};
        float a = x, b = x;
        for (int k = 0; k < 4; ++k) { const float c2 = ca[k] * ca[k]; const float y = c2 * (a + hy2[ch][k]) - hx2[ch][k]; hx2[ch][k] = hx1[ch][k]; hx1[ch][k] = a; hy2[ch][k] = hy1[ch][k]; hy1[ch][k] = y; a = y; }
        for (int k = 0; k < 4; ++k) { const float c2 = cb[k] * cb[k]; const float y = c2 * (b + hy2[ch][4 + k]) - hx2[ch][4 + k]; hx2[ch][4 + k] = hx1[ch][4 + k]; hx1[ch][4 + k] = b; hy2[ch][4 + k] = hy1[ch][4 + k]; hy1[ch][4 + k] = y; b = y; }
        re = a; im = hdly[ch]; hdly[ch] = b;
    }


    // p = the 8 knob values (0..127). Processes L/R in place.
    void process(int type, const float* p, float* L, float* R, int n, const FxCtx& c, bool isSend) {
        if (type != lastType) { if (lastType >= 0) reset(); lastType = type; }
        const float mix = isSend ? 1.0f : p[7] / 127.0f;
        switch (type) {
            default: case FX_BYPASS: return;
            case FX_CHORUS: {
                const float dep = p[0] / 127.0f, spd = 0.05f + p[1] / 127.0f * 4.0f, width = p[3] / 127.0f;
                op[0].setHz(20.0f + p[2] / 127.0f * 2000.0f, sr); op[1].a = op[0].a;
                for (int i = 0; i < n; ++i) {
                    ph += spd / sr; if (ph >= 1) ph -= 1;
                    const float inL = op[0].hp(L[i]), inR = op[1].hp(R[i]);
                    dl[0].push(inL); dl[1].push(inR);
                    const float m1 = std::sin(2 * kPi * ph), m2 = std::sin(2 * kPi * (ph + 0.25f));
                    const float base = 0.012f * sr, d = 0.006f * sr * dep;
                    const float wl = dl[0].read(base + d * m1) * 0.7f + dl[1].read(base * 1.3f + d * m2) * 0.3f * (1 - width);
                    const float wr = dl[1].read(base + d * m2) * 0.7f + dl[0].read(base * 1.3f + d * m1) * 0.3f * (1 - width);
                    L[i] = L[i] * (1 - mix) + wl * mix * 1.2f; R[i] = R[i] * (1 - mix) + wr * mix * 1.2f;
                }
                return;
            }
            case FX_DELAY: {
                const float t128 = std::max(1.0f, p[0]);                       // 128ths of a bar
                const float dSamp = clampf(t128 / 128.0f * 4.0f * 60.0f / c.bpm * sr, 1.0f, (float)dl[0].n - 4);
                const bool ping = p[1] >= 64; const float wid = (p[2] - 64) / 64.0f, fb = std::min(p[3] / 127.0f * 1.1f, 1.08f);
                op[0].setHz(knobHz(p[4] * 0.6f), sr); op[2].setHz(knobHz(p[5]), sr); op[1].a = op[0].a; op[3].a = op[2].a;
                for (int i = 0; i < n; ++i) {
                    float yl = dl[0].read(dSamp), yr = dl[1].read(dSamp);
                    yl = op[2].lp(op[0].hp(yl)); yr = op[3].lp(op[1].hp(yr));
                    const float in = (L[i] + R[i]) * 0.5f;
                    float fl, fr;
                    if (ping) { fl = in + yr * fb; fr = yl * fb; }          // bounces left -> right -> left
                    else { fl = in + yl * fb; fr = in + yr * fb; }
                    dl[0].push(std::tanh(fl)); dl[1].push(std::tanh(fr));
                    // WID: bipolar stereo width / position of the repeats (0 = centre mono, +- = spread or swapped)
                    const float a = 0.5f + 0.5f * wid, b = 0.5f - 0.5f * wid;
                    const float ol = yl * a + yr * b, orr = yr * a + yl * b;
                    L[i] = L[i] * (1 - mix) + ol * mix; R[i] = R[i] * (1 - mix) + orr * mix;
                }
                return;
            }
            case FX_REVERB: {
                const float preS = 1.0f + p[0] / 127.0f * 0.4f * sr;
                const float dec = p[1] >= 127 ? 1.0f : 0.70f + 0.299f * std::pow(p[1] / 127.0f, 0.5f);
                op[0].setHz(knobHz(p[2]), sr); const float shelf = p[3] / 127.0f;   // feedback shelving: GAIN max keeps treble
                op[4].setHz(knobHz(p[4] * 0.6f), sr); op[5].setHz(knobHz(p[5]), sr);
                for (int i = 0; i < n; ++i) {
                    pre[0].push(L[i]); pre[1].push(R[i]);
                    float inL = pre[0].read(preS), inR = pre[1].read(preS);
                    float in = op[5].lp(op[4].hp((inL + inR) * 0.5f));
                    float x[8], s = 0;
                    for (int k = 0; k < 8; ++k) { x[k] = rv[k].read((float)rv[k].n * 0.45f - 4); s += x[k]; }
                    s *= 0.25f; // Householder
                    float outL = 0, outR = 0;
                    for (int k = 0; k < 8; ++k) {
                        float y = (x[k] - s) * dec;
                        if (k == 0) { const float lo = op[0].lp(y); y = lo + (y - lo) * shelf; }
                        rv[k].push(y + in * ((k & 1) ? 0.35f : -0.35f));
                        if (k & 1) outR += x[k]; else outL += x[k];
                    }
                    L[i] = L[i] * (1 - mix) + outL * 0.35f * mix; R[i] = R[i] * (1 - mix) + outR * 0.35f * mix;
                }
                return;
            }
            case FX_LPF: {
                const float spd = p[0] - 64, dep = (p[1] - 64) / 64.0f, lag = p[3] / 127.0f * 0.5f, spr = (p[6] - 64) / 64.0f * 12.0f;
                const float k = 2.0f - 1.9f * p[5] / 127.0f;
                if (c.noteTrig && p[2] > 0) lfo.ph = (p[2] - 1) / 127.0f;
                // built-in LFO: SPD in steps per cycle (approx.)
                const float cyc = spd == 0 ? 0 : 64.0f / std::fabs(spd);
                if (cyc > 0) { lfo.ph += (spd > 0 ? 1 : -1) * c.stepsPerSec / cyc * n / sr; lfo.ph -= std::floor(lfo.ph); }
                const float mL = std::sin(2 * kPi * lfo.ph), mR = std::sin(2 * kPi * (lfo.ph + lag));
                const float fl = knobHz(p[4] + mL * dep * 40 - spr), fr = knobHz(p[4] + mR * dep * 40 + spr);
                f[0].set(fl, sr, k); f[1].set(fl, sr, 1.414f); f[2].set(fr, sr, k); f[3].set(fr, sr, 1.414f);
                for (int i = 0; i < n; ++i) {
                    float lp, bp, hp, l2, r2;
                    f[0].tick(L[i], lp, bp, hp); f[1].tick(lp, l2, bp, hp);
                    f[2].tick(R[i], lp, bp, hp); f[3].tick(lp, r2, bp, hp);
                    L[i] = l2; R[i] = r2;
                }
                return;
            }
            case FX_DEGRADE: {
                const float bits = 16.0f - p[0] / 127.0f * 15.0f, q = std::pow(2.0f, bits - 1);
                const float drive = 1.0f + p[1] / 127.0f * 20.0f; const int holdN = 1 + (int)(p[2] / 127.0f * 40.0f);
                const float dropP = p[3] / 127.0f, ringHz = 20.0f * std::pow(2.0f, p[4] / 127.0f * 9.0f), ringD = p[5] / 127.0f;
                const float frzP = p[6] / 127.0f; const int frzSteps = 1 + (int)(p[7] / 127.0f * 7.0f);
                for (int i = 0; i < n; ++i) {
                    float l = L[i], r = R[i];
                    if (drive > 1.01f) { l = std::tanh(l * drive) / std::sqrt(drive); r = std::tanh(r * drive) / std::sqrt(drive); }
                    if (bits < 15.9f) { l = std::round(l * q) / q; r = std::round(r * q) / q; }
                    if (++holdCnt >= holdN) { holdCnt = 0; hold[0] = l; hold[1] = r; } l = hold[0]; r = hold[1];
                    if (ringD > 0) { ringPh += ringHz / sr; if (ringPh > 1) ringPh -= 1; const float m = 1 - ringD + ringD * std::sin(2 * kPi * ringPh); l *= m; r *= m; }
                    // freeze: record into dl, then replay a captured slice
                    dl[0].push(l); dl[1].push(r);
                    if (frzLeft > 0) { --frzLeft; const float back = (float)frzLen - (float)(frzPos++ % std::max(frzLen, 1)); l = dl[0].read(back + frzLen); r = dl[1].read(back + frzLen); }
                    else if (frzP > 0 && rng.next() < frzP * 2.0f / sr) { frzLen = std::min((int)(sr / c.stepsPerSec * frzSteps / 4.0f), dl[0].n / 3); frzLeft = frzLen * 3; frzPos = 0; }
                    if (dropLeft > 0) { --dropLeft; l = r = 0; } else if (rng.next() < dropP * dropP * 20.0f / sr) dropLeft = (int)(sr * (0.01f + 0.08f * rng.next()));
                    L[i] = l; R[i] = r;
                }
                return;
            }
            case FX_COMP: {
                static const float ratios[8] = {1.5f, 2, 3, 4, 6, 8, 16, 20};
                const float thr = -60.0f + p[0] / 127.0f * 60.0f, atk = knobTime(p[1] * 0.6f), rel = knobTime(p[2] * 0.8f + 20);
                const float mup = p[3] / 127.0f * 24.0f, ratio = ratios[std::min(7, (int)(p[4] / 16.0f))];
                const float scf = p[6] - 64; op[0].setHz(knobHz(64 + scf * 1.9f), sr);
                const float ca = std::exp(-1.0f / (atk * sr)), cr = std::exp(-1.0f / (rel * sr)), g0 = dbToGain(mup);
                for (int i = 0; i < n; ++i) {
                    float sc = c.scL ? (c.scL[i] + c.scR[i]) * 0.5f : (L[i] + R[i]) * 0.5f; sc = scf < -1 ? op[0].lp(sc) : scf > 1 ? op[0].hp(sc) : sc;
                    const float lv = std::fabs(sc); env = lv > env ? lv + (env - lv) * ca : lv + (env - lv) * cr;
                    const float db = 20.0f * std::log10(env + 1e-9f); const float over = db - thr;
                    const float gr = over > 0 ? dbToGain(-over * (1.0f - 1.0f / ratio)) : 1.0f;
                    L[i] = L[i] * (1 - mix) + L[i] * gr * g0 * mix; R[i] = R[i] * (1 - mix) + R[i] * gr * g0 * mix;
                }
                return;
            }
            case FX_COMB: {
                const float spd = p[0] - 64, dep = p[1] / 127.0f, dt = (p[3] - 64) / 64.0f * 0.5f;
                const float hz = 30.0f * std::pow(2.0f, p[4] / 127.0f * 7.5f), fb = (p[5] - 64) / 64.0f * 0.97f;
                op[0].setHz(knobHz(p[6]), sr); op[1].a = op[0].a;
                if (c.noteTrig && p[2] > 0) ph = (p[2] - 1) / 127.0f;
                if (spd != 0) { ph += c.stepsPerSec / (64.0f / std::fabs(spd)) * n / sr; ph -= std::floor(ph); }
                const float m = 1.0f + dep * 0.5f * std::sin(2 * kPi * ph);
                const float dL = sr / (hz * m * std::pow(2.0f, dt / 12.0f)), dR = sr / (hz * m * std::pow(2.0f, -dt / 12.0f));
                for (int i = 0; i < n; ++i) {
                    const float yl = op[0].lp(dl[0].read(dL)), yr = op[1].lp(dl[1].read(dR));
                    dl[0].push(L[i] + yl * fb); dl[1].push(R[i] + yr * fb);
                    const float sl = 0.6f * std::tanh(yl / 0.6f), sr2 = 0.6f * std::tanh(yr / 0.6f);
                    L[i] = L[i] * (1 - mix) + sl * mix; R[i] = R[i] * (1 - mix) + sr2 * mix;
                }
                return;
            }
            case FX_CHEQ: {   // HPF > low shelf > mid > high shelf > LPF
                bq[0].shelf(false, knobHz(p[4]), sr, (p[0] - 64) / 64.0f * 18.0f); bq[1].shelf(false, knobHz(p[4]), sr, (p[0] - 64) / 64.0f * 18.0f);
                bq[2].peak(knobHz(p[5]), sr, (p[1] - 64) / 64.0f * 18.0f, 0.7f); bq[3].peak(knobHz(p[5]), sr, (p[1] - 64) / 64.0f * 18.0f, 0.7f);
                bq[4].shelf(true, knobHz(p[6]), sr, (p[2] - 64) / 64.0f * 18.0f); bq[5].shelf(true, knobHz(p[6]), sr, (p[2] - 64) / 64.0f * 18.0f);
                sv[0].set(p[3] <= 0 ? 10.0f : knobHz(p[3]), sr, 1.414f); sv[1].set(p[3] <= 0 ? 10.0f : knobHz(p[3]), sr, 1.414f);
                const float lpHz = p[7] >= 127 ? sr * 0.47f : knobHz(p[7]); sv[2].set(lpHz, sr, 1.414f); sv[3].set(lpHz, sr, 1.414f);
                for (int i = 0; i < n; ++i) {
                    float lp, bp, hp, l = L[i], r = R[i];
                    if (p[3] > 0) { sv[0].tick(l, lp, bp, hp); l = hp; sv[1].tick(r, lp, bp, hp); r = hp; }
                    l = bq[4].tick(bq[2].tick(bq[0].tick(l))); r = bq[5].tick(bq[3].tick(bq[1].tick(r)));
                    if (p[7] < 127) { sv[2].tick(l, lp, bp, hp); l = lp; sv[3].tick(r, lp, bp, hp); r = lp; }
                    L[i] = l; R[i] = r;
                }
                return;
            }
            case FX_PEQ: {
                const float g1 = (p[0] - 64) / 64.0f * 18.0f, g2 = (p[1] - 64) / 64.0f * 18.0f, g3 = (p[2] - 64) / 64.0f * 18.0f;
                const float q3 = 0.3f * std::pow(40.0f, p[3] / 127.0f), q2 = 0.3f * std::pow(40.0f, p[7] / 127.0f);
                for (int c2 = 0; c2 < 2; ++c2) { bq[c2 * 3].shelf(false, knobHz(p[4]), sr, g1); bq[c2 * 3 + 1].peak(knobHz(p[5]), sr, g2, q2); bq[c2 * 3 + 2].peak(knobHz(p[6]), sr, g3, q3); }
                for (int i = 0; i < n; ++i) { L[i] = bq[2].tick(bq[1].tick(bq[0].tick(L[i]))); R[i] = bq[5].tick(bq[4].tick(bq[3].tick(R[i]))); }
                return;
            }
            case FX_FBANK: {
                static const float fq[8] = {90, 121.9f, 224.8f, 418.0f, 777.4f, 1445.8f, 2688.6f, 4000};
                for (int c2 = 0; c2 < 2; ++c2) for (int b = 0; b < 8; ++b) sv[c2 * 8 + b].set(fq[b], sr, b == 0 || b == 7 ? 1.414f : 0.55f);
                float g[8]; for (int b = 0; b < 8; ++b) { const float x = p[b] / 64.0f; g[b] = x * x; }
                for (int i = 0; i < n; ++i) {
                    float sum[2] = {0, 0}; const float in[2] = {L[i], R[i]};
                    for (int c2 = 0; c2 < 2; ++c2) for (int b = 0; b < 8; ++b) {
                        float lp, bp, hp; sv[c2 * 8 + b].tick(in[c2], lp, bp, hp);
                        sum[c2] += g[b] * (b == 0 ? lp : b == 7 ? hp : bp * 0.55f * 1.25f);
                    }
                    L[i] = sum[0]; R[i] = sum[1];
                }
                return;
            }
            case FX_CHRONO: {   // two-tap granular pitch shifter with feedback and LFO
                const float semis = clampf(std::round(p[0]) - 64.0f, -24.0f, 24.0f), win = (0.01f + 0.19f * p[1] / 127.0f) * sr;
                const float fbk = p[2] / 127.0f * 0.95f, dep = p[3] / 127.0f, lfoHz = 0.05f * std::pow(200.0f, p[6] / 127.0f);
                sv[0].set(p[4] <= 0 ? 10.0f : knobHz(p[4]), sr, 1.414f); sv[1].set(p[4] <= 0 ? 10.0f : knobHz(p[4]), sr, 1.414f);
                sv[2].set(p[5] >= 127 ? sr * 0.47f : knobHz(p[5]), sr, 1.414f); sv[3].set(p[5] >= 127 ? sr * 0.47f : knobHz(p[5]), sr, 1.414f);
                for (int i = 0; i < n; ++i) {
                    ph2 += lfoHz / sr; if (ph2 >= 1) ph2 -= 1;
                    const float rate = std::pow(2.0f, (semis + dep * 1.0f * std::sin(2 * kPi * ph2)) / 12.0f);
                    ph += (1.0f - rate) / win; ph -= std::floor(ph);
                    float o[2];
                    for (int c2 = 0; c2 < 2; ++c2) {
                        const float pa = ph, pb = pa + 0.5f - std::floor(pa + 0.5f);
                        const float wa = std::sin(kPi * pa), wb = std::sin(kPi * pb);
                        o[c2] = xd[c2].read(1.0f + pa * win) * wa * wa + xd[c2].read(1.0f + pb * win) * wb * wb;
                        float lp, bp, hp; sv[c2].tick(o[c2], lp, bp, hp); if (p[4] > 0) o[c2] = hp;
                        sv[2 + c2].tick(o[c2], lp, bp, hp); if (p[5] < 127) o[c2] = lp;
                    }
                    xd[0].push(L[i] + std::tanh(o[0] * fbk)); xd[1].push(R[i] + std::tanh(o[1] * fbk));
                    L[i] = L[i] * (1 - mix) + o[0] * mix; R[i] = R[i] * (1 - mix) + o[1] * mix;
                }
                return;
            }
            case FX_DAISY: {
                const float drv = 1.0f + p[0] / 127.0f * 12.0f, t128 = std::max(1.0f, p[1]);
                const float base = clampf(t128 / 128.0f * 4.0f * 60.0f / c.bpm * sr, 2.0f, (float)dl[0].n - 8);
                const float fbk = std::min(p[2] / 127.0f * 1.05f, 1.02f), wid = p[3] / 127.0f, md = p[4] / 127.0f, sk = (p[5] - 64) / 64.0f;
                const float tilt = (p[6] - 64) / 64.0f;
                op[0].setHz(tilt < 0 ? 18000.0f * std::pow(0.02f, -tilt) : 20.0f, sr); op[1].a = op[0].a;
                op[2].setHz(tilt > 0 ? 20.0f * std::pow(100.0f, tilt) : 10.0f, sr); op[3].a = op[2].a;
                const float dL = clampf(base * (1.0f + 0.5f * std::max(0.0f, sk)), 2.0f, (float)dl[0].n - 8), dR = clampf(base * (1.0f + 0.5f * std::max(0.0f, -sk)), 2.0f, (float)dl[0].n - 8);
                for (int i = 0; i < n; ++i) {
                    ph += 0.37f / sr; if (ph >= 1) ph -= 1; ph2 += 0.23f / sr; if (ph2 >= 1) ph2 -= 1;
                    const float wob = md * 0.004f * sr * (std::sin(2 * kPi * ph) + 0.5f * std::sin(2 * kPi * ph2));
                    float yl = dl[0].read(dL + wob), yr = dl[1].read(dR - wob);
                    yl = op[0].lp(yl); yr = op[1].lp(yr); if (tilt > 0) { yl = op[2].hp(yl); yr = op[3].hp(yr); }
                    const float inL = std::tanh(L[i] * drv) / std::sqrt(drv), inR = std::tanh(R[i] * drv) / std::sqrt(drv);
                    // WDTH: 0 = input and feedback stay on their own side, 127 = both cross over (ping-pong-like)
                    const float a = 1 - 0.5f * wid, b = 0.5f * wid;
                    dl[0].push(std::tanh(inL * a + inR * b + (yl * a + yr * b) * fbk)); dl[1].push(std::tanh(inR * a + inL * b + (yr * a + yl * b) * fbk));
                    L[i] = L[i] * (1 - mix) + yl * mix; R[i] = R[i] * (1 - mix) + yr * mix;
                }
                return;
            }
            case FX_DIRT: {
                const float drv = 1.0f + std::pow(p[0] / 127.0f, 2.0f) * 60.0f, rect = p[1] / 127.0f, hpv = (p[2] - 64) / 64.0f;
                op[0].setHz(20.0f * std::pow(150.0f, std::fabs(hpv)), sr); op[1].a = op[0].a;
                sv[0].set(p[3] >= 127 ? sr * 0.47f : knobHz(p[3]), sr, 1.414f); sv[1].set(p[3] >= 127 ? sr * 0.47f : knobHz(p[3]), sr, 1.414f);
                const float nz = p[4] / 127.0f; sv[2].set(knobHz(p[5]), sr, 2.0f - 1.9f * p[6] / 127.0f); sv[3] = sv[2]; sv[3].reset();
                for (int i = 0; i < n; ++i) {
                    float io[2] = {L[i], R[i]};
                    for (int c2 = 0; c2 < 2; ++c2) {
                        float x = io[c2]; if (hpv < -0.02f) x = op[c2].hp(x);
                        float y = std::tanh(x * drv) / std::pow(drv, 0.35f); y = y * (1 - rect) + std::fabs(y) * rect * 1.4f;
                        if (hpv > 0.02f) y = op[c2].hp(y);
                        if (nz > 0) { float lp, bp, hp; sv[2 + c2].tick(rng.bi(), lp, bp, hp); y += nz * 2.0f * lp * y; }
                        float lp, bp, hp; sv[c2].tick(y, lp, bp, hp); if (p[3] < 127) y = lp;
                        io[c2] = io[c2] * (1 - mix) + y * mix;
                    }
                    L[i] = io[0]; R[i] = io[1];
                }
                return;
            }
            case FX_FOLDER: {   // in > HP > fold > multimode > dist > out
                const float in = dbToGain((p[0] - 64) / 64.0f * 18.0f), out = dbToGain((p[3] - 64) / 64.0f * 18.0f), fold = 1.0f + p[2] / 127.0f * 8.0f;
                const float dist = p[7] / 127.0f; op[0].setHz(p[1] <= 0 ? 5.0f : knobHz(p[1]), sr); op[1].a = op[0].a;
                const int ftype = std::min(7, (int)(p[6] / 16.0f)); const float k = 2.0f - 1.9f * p[5] / 127.0f;
                for (int c2 = 0; c2 < 2; ++c2) { sv[c2 * 2].set(knobHz(p[4]), sr, k); sv[c2 * 2 + 1].set(knobHz(p[4]), sr, ftype == 6 ? 0.5f : 1.414f); }
                for (int i = 0; i < n; ++i) {
                    float io[2] = {L[i], R[i]};
                    for (int c2 = 0; c2 < 2; ++c2) {
                        float x = op[c2].hp(io[c2] * in);
                        if (fold >= 1.05f) x = std::sin(x * fold * 1.5707963f);
                        if (ftype < 7) x = mmFilter(sv[c2 * 2], sv[c2 * 2 + 1], x, ftype);
                        if (dist > 0) { const float d = 1 + dist * 20; x = std::tanh(x * d) / std::sqrt(d); }
                        io[c2] = x * out;
                    }
                    L[i] = io[0]; R[i] = io[1];
                }
                return;
            }
            case FX_WARPER: {   // frequency shifter (Hilbert pair)
                const float shift = (p[4] - 64) / 64.0f, hz = (shift < 0 ? -1.0f : 1.0f) * 2000.0f * shift * shift, sprd = (p[5] - 64) / 64.0f * 40.0f;
                const float sb = p[6] / 127.0f, dep = p[1] / 127.0f, lag = p[3] / 127.0f * 0.5f, spd = 0.03f * std::pow(300.0f, p[0] / 127.0f);
                if (c.noteTrig && p[2] > 0) ph2 = (p[2] - 1) / 127.0f;
                for (int i = 0; i < n; ++i) {
                    ph2 += spd / sr; if (ph2 >= 1) ph2 -= 1;
                    float io[2] = {L[i], R[i]};
                    for (int c2 = 0; c2 < 2; ++c2) {
                        const float m = std::sin(2 * kPi * (ph2 + (c2 ? lag : 0.0f)));
                        const float fsh = hz + (c2 ? sprd : -sprd) + dep * 300.0f * m;
                        float& osc = c2 ? ringPh : ph; osc += fsh / sr; osc -= std::floor(osc);
                        float re, im; hilbert(c2, io[c2], re, im);
                        const float cs = std::cos(2 * kPi * osc), sn = std::sin(2 * kPi * osc);
                        const float up = re * cs - im * sn, dn = re * cs + im * sn;
                        io[c2] = io[c2] * (1 - mix) + (up * (1 - sb) + dn * sb) * mix;
                    }
                    L[i] = io[0]; R[i] = io[1];
                }
                return;
            }
            case FX_FLANGER: {   // barber-pole: 4 sweeping taps with overlapping windows
                const float spd = (p[0] - 64) / 64.0f, dep = p[1] / 127.0f, maxD = (0.004f + 0.08f * std::pow(p[2] / 127.0f, 2.0f)) * sr;
                const float fbk = (p[3] - 64) / 64.0f * 0.9f; op[0].setHz(knobHz(p[4]), sr); op[1].a = op[0].a;
                const float rate = spd * std::fabs(spd) * 0.5f;   // cycles per second of the sweep
                for (int i = 0; i < n; ++i) {
                    ph -= rate / sr; ph -= std::floor(ph);   // rising pitch motion = shrinking delay
                    float w[2] = {0, 0};
                    for (int k = 0; k < 4; ++k) {
                        float q = ph + k * 0.25f; q -= std::floor(q);
                        const float win = std::sin(kPi * q); const float g = win * win * 0.5f;
                        w[0] += xd[0].read(1.0f + q * maxD) * g; w[1] += xd[1].read(1.0f + q * maxD) * g;
                    }
                    xd[0].push(L[i] + op[0].lp(w[0]) * fbk); xd[1].push(R[i] + op[1].lp(w[1]) * fbk);
                    L[i] = L[i] * (1 - dep * 0.5f) + w[0] * dep * 0.5f; R[i] = R[i] * (1 - dep * 0.5f) + w[1] * dep * 0.5f;
                }
                return;
            }
            case FX_MMF: {
                const float atk = knobTime(p[0]), dec = knobTime(p[1]), sus = p[2] / 127.0f, rel = knobTime(p[3]), envD = (p[7] - 64) / 64.0f;
                if (c.noteTrig) { mmStage = 1; }
                if (!c.gate && mmWasGate && mmStage > 0 && mmStage < 4) mmStage = 4;
                mmWasGate = c.gate;
                const float dt = (float)n / sr;
                if (mmStage == 1) { mmEnv += dt / std::max(atk, 1e-4f); if (mmEnv >= 1) { mmEnv = 1; mmStage = 2; } }
                else if (mmStage == 2) { mmEnv = sus + (mmEnv - sus) * std::exp(-dt / std::max(dec * 0.3f, 1e-4f)); if (mmEnv - sus < 0.001f) mmStage = 3; }
                else if (mmStage == 4) { mmEnv *= std::exp(-dt / std::max(rel * 0.3f, 1e-4f)); if (mmEnv < 1e-4f) { mmEnv = 0; mmStage = 0; } }
                const float hz = knobHz(p[4] + envD * mmEnv * 127.0f), k = 2.0f - 1.9f * p[5] / 127.0f, morph = p[6] / 127.0f;
                sv[0].set(hz, sr, k); sv[1].set(hz, sr, k);
                for (int i = 0; i < n; ++i) {
                    float io[2] = {L[i], R[i]};
                    for (int c2 = 0; c2 < 2; ++c2) {
                        float lp, bp, hp; sv[c2].tick(io[c2], lp, bp, hp);
                        io[c2] = morph < 0.5f ? lp * (1 - morph * 2) + bp * morph * 2 : bp * (2 - morph * 2) + hp * (morph * 2 - 1);
                    }
                    L[i] = io[0]; R[i] = io[1];
                }
                return;
            }
            case FX_PHASE98: {
                const float spd = 0.02f * std::pow(400.0f, p[0] / 127.0f), dep = p[1] / 127.0f, shp = p[2] / 127.0f, lag = p[3] / 127.0f * 0.5f;
                const float fbk = (p[5] - 64) / 64.0f * 0.85f, stg = p[6] / 127.0f;
                for (int i = 0; i < n; ++i) {
                    ph += spd / sr; if (ph >= 1) ph -= 1;
                    float io[2] = {L[i], R[i]};
                    for (int c2 = 0; c2 < 2; ++c2) {
                        float q = ph + (c2 ? lag : 0.0f); q -= std::floor(q);
                        // SHP: 0 falling ramp, 0.5 triangle, 1 rising ramp (peak moves from 0 to 1)
                        const float pk = clampf(shp, 0.001f, 0.999f); const float m = q < pk ? q / pk : (1 - q) / (1 - pk);
                        const float hz = knobHz(p[4] + (m - 0.5f) * dep * 90.0f); const float tn = std::tan(kPi * clampf(hz, 20.0f, sr * 0.45f) / sr), a = (tn - 1) / (tn + 1);
                        float x = io[c2] + hold[c2] * fbk, y4 = 0;
                        for (int k = 0; k < 6; ++k) { const float y = a * x + apz[c2][k]; apz[c2][k] = x - a * y; x = y; if (k == 3) y4 = x; }
                        const float wet = y4 * (1 - stg) + x * stg; hold[c2] = std::tanh(wet);
                        io[c2] = io[c2] * (1 - mix * 0.5f) + wet * mix * 0.5f;
                    }
                    L[i] = io[0]; R[i] = io[1];
                }
                return;
            }
            case FX_PULSE: {
                static const float spdMul[5] = {0.25f, 0.5f, 1, 2, 4};
                const int len = std::max(1, std::min(16, (int)p[6])); const int patt = std::min(12, (int)(p[5] / 127.0f * 12.0f + 0.5f));   // 0 = EDIT (the track's own pattern)
                const int startMode = std::min(2, (int)(p[4] / 43.0f)); const float depth = p[3] / 127.0f;
                const float stepsPerSec = c.bpm / 60.0f * 4.0f * spdMul[std::min(4, (int)(p[7] / 26.0f))];
                const float atk = std::max(0.0005f, knobTime(p[0] * 0.7f)), rel = std::max(0.001f, knobTime(p[2] * 0.7f)), gateFrac = p[1] / 127.0f;
                // restart rules
                if (c.noteTrig && startMode <= 1) pgPos = 0;
                if (c.playing && !wasPlaying && startMode >= 1) pgPos = 0;
                if (startMode == 2 && c.playing && c.stepPos >= 0 && c.loopSteps > 0) {
                    const double inLoop = std::fmod(c.stepPos, (double)c.loopSteps); pgPos = inLoop * stepsPerSec / std::max(0.01f, c.stepsPerSec);
                }
                wasPlaying = c.playing;
                for (int i = 0; i < n; ++i) {
                    const int cyc = (int)(pgPos / len); const int st = (int)pgPos % len; const float within = (float)(pgPos - std::floor(pgPos));
                    if (patt == 12 && cyc != lastCycle) { pgRand = 0; for (int b = 0; b < 16; ++b) if (rng.next() < 0.55f) pgRand |= (uint16_t)(1 << b); if (!pgRand) pgRand = 1; }
                    lastCycle = cyc;
                    float lvNow, lvNext;
                    if (patt == 0) { lvNow = c.pulse ? c.pulse[st] / 127.0f : (st % 2 == 0 ? 1.0f : 0.0f); const int nx = (st + 1) % len; lvNext = c.pulse ? c.pulse[nx] / 127.0f : (nx % 2 == 0 ? 1.0f : 0.0f); }
                    else { const uint16_t bits = patt == 12 ? pgRand : kPulsePats[patt - 1]; lvNow = (bits >> st) & 1 ? 1.0f : 0.0f; lvNext = (bits >> ((st + 1) % len)) & 1 ? 1.0f : 0.0f; }
                    // adjacent open gates merge into one longer gate: the strength can change, the envelope does not retrigger
                    const bool open = lvNow > 0 && (within < gateFrac || lvNext > 0);
                    const float target = open ? lvNow : 0.0f;
                    gateLvl += (target - gateLvl) * (target > gateLvl ? 1.0f / (atk * sr) : 1.0f / (rel * sr));
                    gateLvl = clampf(gateLvl, 0, 1);
                    const float g = 1 - depth + depth * gateLvl;
                    L[i] *= g; R[i] *= g;
                    pgPos += stepsPerSec / sr;
                }
                return;
            }
            case FX_RUMSK: {   // large hall: early reflections + damped 8-line FDN, long sizes
                const float preS = 1.0f + p[0] / 127.0f * 0.3f * sr, early = p[1] / 127.0f, damp = p[2] / 127.0f;
                const float rt60 = 0.4f * std::pow(50.0f, p[3] / 127.0f);   // SIZE: about 0.4 s to 20 s
                op[4].setHz(p[4] <= 0 ? 5.0f : knobHz(p[4] * 0.7f), sr); op[5].setHz(p[5] >= 127 ? sr * 0.45f : knobHz(p[5]), sr);
                for (auto& o : dmp) o.setHz(18000.0f * std::pow(0.04f, damp), sr);
                static const float erT[6] = {0.011f, 0.019f, 0.027f, 0.037f, 0.049f, 0.061f}, erG[6] = {0.8f, -0.6f, 0.5f, -0.45f, 0.35f, -0.3f};
                for (int i = 0; i < n; ++i) {
                    pre[0].push(L[i]); pre[1].push(R[i]);
                    const float inL = pre[0].read(preS), inR = pre[1].read(preS);
                    float erL = 0, erR = 0;
                    for (int k = 0; k < 6; ++k) { erL += pre[k & 1].read(preS + erT[k] * sr) * erG[k]; erR += pre[(k + 1) & 1].read(preS + erT[k] * sr * 1.07f) * erG[k]; }
                    const float in = op[5].lp(op[4].hp((inL + inR) * 0.5f));
                    float x[8], s2 = 0;
                    for (int k = 0; k < 8; ++k) { x[k] = rv[k].read((float)rv[k].n * 0.9f - 4); s2 += x[k]; }
                    s2 *= 0.25f; float outL = 0, outR = 0;
                    for (int k = 0; k < 8; ++k) { const float y = dmp[k].lp((x[k] - s2) * std::pow(10.0f, -3.0f * ((float)rv[k].n * 0.9f / sr) / rt60)); rv[k].push(y + in * ((k & 1) ? 0.3f : -0.3f)); if (k & 1) outR += x[k]; else outL += x[k]; }
                    outL = outL * 0.3f + erL * early * 0.4f; outR = outR * 0.3f + erR * early * 0.4f;
                    L[i] = L[i] * (1 - mix) + outL * mix; R[i] = R[i] * (1 - mix) + outR * mix;
                }
                return;
            }
            case FX_STEEL: {   // plate-style: input diffusers into a 4-line tank
                const float preS = 1.0f + p[0] / 127.0f * 0.25f * sr, fbk = std::min(0.995f, p[1] / 127.0f * 1.0f);
                const float brit = p[2] / 127.0f, size = 0.25f + 0.75f * p[3] / 127.0f, diff = p[5] / 127.0f * 0.75f, wid = p[6] / 127.0f;
                for (int k = 0; k < 4; ++k) dmp[k].setHz(1500.0f * std::pow(12.0f, brit), sr);
                for (int k = 4; k < 8; ++k) dmp[k].setHz(10.0f + 400.0f * std::pow(p[4] / 127.0f, 2.0f), sr);
                static const float tl[4] = {0.1491f, 0.1953f, 0.1251f, 0.1693f}, dfl[4] = {0.0047f, 0.0036f, 0.0127f, 0.0093f};
                for (int i = 0; i < n; ++i) {
                    pre[0].push((L[i] + R[i]) * 0.5f); float x = pre[0].read(preS);
                    for (int k = 0; k < 4; ++k) { const float d = ad[k].read(dfl[k] * sr); const float v = x - diff * d; ad[k].push(v); x = d + diff * v; }
                    float y[4]; for (int k = 0; k < 4; ++k) y[k] = xd[k].read(tl[k] * size * sr);
                    // Hadamard mix of the tank
                    const float a = y[0] + y[1], b = y[0] - y[1], c3 = y[2] + y[3], d = y[2] - y[3];
                    const float m[4] = {(a + c3) * 0.5f, (b + d) * 0.5f, (a - c3) * 0.5f, (b - d) * 0.5f};
                    for (int k = 0; k < 4; ++k) { float v = dmp[k].lp(m[k] * fbk); v = v - dmp[4 + k].lp(v); xd[k].push(std::tanh(v + x * 0.5f)); }
                    const float oL = (y[0] - y[2] * 0.6f) * 0.6f, oR = (y[1] - y[3] * 0.6f) * 0.6f, mid = (oL + oR) * 0.5f;
                    const float wl = mid + (oL - mid) * wid * 1.5f, wr = mid + (oR - mid) * wid * 1.5f;
                    L[i] = L[i] * (1 - mix) + wl * mix; R[i] = R[i] * (1 - mix) + wr * mix;
                }
                return;
            }
            case FX_TRANS: {
                // Signal flow (Elektron OS 1.5 video + manual): PRE = gate > transient shaping > GAIN, then MIX blends with the untouched input.
                // POST = transient shaping > GAIN > MIX > gate, so the gate acts on the whole output and hears the shaped sound.
                // BAND and SENS steer both the transient detector and the gate.
                const float atkG = (p[0] - 64) / 64.0f, susG = (p[1] - 64) / 64.0f, sens = 0.25f + 1.5f * p[5] / 127.0f;
                const bool post = p[2] >= 64; const float gateDb = p[3] <= 0 ? -200.0f : -80.0f + p[3] / 127.0f * 70.0f;
                const float band = (p[4] - 64) / 64.0f, gain = dbToGain((p[6] - 64) / 64.0f * 12.0f);
                const float bandHz = band < 0 ? 18000.0f * std::pow(0.01f, -band) : 20.0f * std::pow(100.0f, band);
                op[0].setHz(bandHz, sr); op[1].a = op[0].a;
                const float fa = std::exp(-1.0f / (0.001f * sr)), fr = std::exp(-1.0f / (0.030f * sr)), sa = std::exp(-1.0f / (0.030f * sr)), srl = std::exp(-1.0f / (0.200f * sr));
                const float gtA = std::exp(-1.0f / (0.0005f * sr)), gtR = std::exp(-1.0f / (0.05f * sr));
                const float gdFall = std::exp(-1.0f / (0.010f * sr));
                auto bandOf = [&](OnePole& flt, float x) { return band < -0.02f ? flt.lp(x) : band > 0.02f ? flt.hp(x) : x; };
                auto gateStep = [&](float l, float r) {   // returns the gate gain for this sample, from the band-filtered level of (l, r)
                    const float lv = std::fabs(bandOf(op[1], (l + r) * 0.5f)) * sens;
                    gateLvl = lv > gateLvl ? lv : lv + (gateLvl - lv) * gdFall;     // fast peak detector
                    const float open = 20.0f * std::log10(gateLvl + 1e-9f) > gateDb ? 1.0f : 0.0f;
                    envG = open > envG ? open + (envG - open) * gtA : open + (envG - open) * gtR;
                    return envG;
                };
                for (int i = 0; i < n; ++i) {
                    const float dryL = L[i], dryR = R[i];
                    float l = dryL, r = dryR;
                    if (!post && p[3] > 0) { const float g = gateStep(l, r); l *= g; r *= g; }
                    const float lv = std::fabs(bandOf(op[0], (l + r) * 0.5f));
                    envA = lv > envA ? lv + (envA - lv) * fa : lv + (envA - lv) * fr;
                    envS = lv > envS ? lv + (envS - lv) * sa : lv + (envS - lv) * srl;
                    const float tAmt = clampf(20.0f * std::log10((envA + 1e-6f) / (envS + 1e-6f)) * sens / 12.0f, 0, 1);   // 1 during attacks
                    const float g = dbToGain(atkG * 15.0f * tAmt + susG * 15.0f * (1 - tAmt)) * gain;
                    l = dryL * (1 - mix) + l * g * mix; r = dryR * (1 - mix) + r * g * mix;
                    if (post && p[3] > 0) { const float gg = gateStep(l, r); l *= gg; r *= gg; }
                    L[i] = l; R[i] = r;
                }
                return;
            }
            case FX_WARBLE: {
                const float dep = p[1] / 127.0f, base = knobHz(p[2] * 0.7f), top = std::min(sr * 0.45f, base * std::pow(2.0f, 1.0f + p[3] / 127.0f * 9.0f));
                const float nLev = p[4] / 127.0f, sw = p[6] / 127.0f;
                op[0].setHz(base, sr); op[1].a = op[0].a; sv[0].set(top, sr, 1.2f); sv[1].set(top, sr, 1.2f);
                nzf[0].setHz(20.0f * std::pow(400.0f, p[5] / 127.0f), sr); nzf[1].a = nzf[0].a;
                const float spdHz = p[0] <= 0 ? 0.0f : 0.1f * std::pow(80.0f, p[0] / 127.0f);
                for (int i = 0; i < n; ++i) {
                    float m;
                    if (spdHz > 0) { ph += spdHz / sr; if (ph >= 1) ph -= 1; m = std::sin(2 * kPi * ph) * 0.7f + 0.3f * std::sin(2 * kPi * ph * 3.1f); }
                    else { warbT -= 1.0f / sr; if (warbT <= 0) { warbT = 0.1f + 0.6f * rng.next(); warbTgt = rng.bi(); } warbV += (warbTgt - warbV) * (3.0f / sr); m = warbV; }
                    const float d0 = 0.004f * sr, d = 0.003f * sr * dep;
                    xd[0].push(L[i]); xd[1].push(R[i]);
                    float wl = xd[0].read(d0 + d * m), wr = xd[1].read(d0 + d * (m * (1 - sw) - m * sw));
                    float lp, bp, hp; wl = op[0].hp(wl); wr = op[1].hp(wr); sv[0].tick(wl, lp, bp, hp); wl = lp; sv[1].tick(wr, lp, bp, hp); wr = lp;
                    const float hiss = nLev * 0.08f;
                    L[i] = L[i] * (1 - mix) + wl * mix + nzf[0].hp(rng.bi()) * hiss; R[i] = R[i] * (1 - mix) + wr * mix + nzf[1].hp(rng.bi()) * hiss;
                }
                return;
            }
        }
    }
};

} // namespace dv
