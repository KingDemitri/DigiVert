// Digivert — FX machines (stage 1 set). One FxSlot holds the state for every type so switching type never allocates.
#pragma once
#include "Dsp.h"
#include "Params.h"

namespace dv {

struct FxCtx { float sr = 48000, bpm = 120, stepsPerSec = 8; bool noteTrig = false; };

struct FxSlot {
    DelayLine dl[2];          // delay / chorus / comb / freeze buffer
    DelayLine rv[8], pre[2];  // reverb FDN + pre-delay
    SVF f[4]; OnePole op[6];
    Lfo lfo; float env = 0, ph = 0, ringPh = 0, hold[2] = {0, 0}, holdCnt = 0;
    Rng rng; int dropLeft = 0, frzLeft = 0, frzLen = 0, frzPos = 0; float frzBuf = 0;
    int lastType = -1; float sr = 48000;

    void prepare(float sampleRate, float maxDelaySec) {
        sr = sampleRate;
        for (auto& d : dl) d.alloc((int)(sr * maxDelaySec) + 8);
        static const float lens[8] = {0.0297f, 0.0371f, 0.0411f, 0.0437f, 0.0533f, 0.0617f, 0.0713f, 0.0791f};
        for (int i = 0; i < 8; ++i) rv[i].alloc((int)(sr * lens[i] * 2.2f) + 8);
        for (auto& p : pre) p.alloc((int)(sr * 0.5f) + 8);
        reset();
    }
    void reset() {
        for (auto& d : dl) d.clear();
        for (auto& d : rv) d.clear();
        for (auto& q : pre) q.clear();
        for (auto& s : f) s.reset();
        for (auto& o : op) o.z = 0;
        env = 0; dropLeft = frzLeft = 0;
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
                    float sc = (L[i] + R[i]) * 0.5f; sc = scf < -1 ? op[0].lp(sc) : scf > 1 ? op[0].hp(sc) : sc;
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
        }
    }
};

} // namespace dv
