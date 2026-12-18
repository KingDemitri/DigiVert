// Digivert — small DSP building blocks (no JUCE).
#pragma once
#include <cmath>
#include <cstdint>
#include <algorithm>
#include <vector>
#include <memory>

namespace dv {

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif
constexpr float kPi = 3.14159265358979f;

inline float clampf(float x, float lo, float hi) { if (!(x >= lo)) return lo; return x > hi ? hi : x; }
inline float dbToGain(float db) { return std::pow(10.0f, db * 0.05f); }
// 0..127 knob -> seconds (about 1 ms .. 10 s, exponential like the hardware feels)
inline float knobTime(float v) { return v <= 0.0f ? 0.0005f : 0.001f * std::pow(10000.0f, v / 127.0f); }
// 0..127 knob -> Hz (20 Hz .. 20.5 kHz)
inline float knobHz(float v) { return 20.0f * std::pow(2.0f, clampf(v, 0.0f, 140.0f) / 127.0f * 10.0f); }
inline float levelGain(float v) { const float x = v / 100.0f; return x * x; } // 100 = unity

struct Rng {
    uint32_t s = 0x9E3779B9u;
    float next() { s ^= s << 13; s ^= s >> 17; s ^= s << 5; return (float)(s & 0xFFFFFF) / 16777216.0f; } // 0..1
    float bi() { return next() * 2.0f - 1.0f; }
};

// Topology-preserving SVF (Zavalishin). One per channel.
struct SVF {
    float ic1 = 0, ic2 = 0, g = 0, k = 2, a1 = 0, a2 = 0, a3 = 0;
    void set(float hz, float sr, float kRes) {
        hz = clampf(hz, 10.0f, sr * 0.47f);
        g = std::tan(kPi * hz / sr); k = kRes;
        a1 = 1.0f / (1.0f + g * (g + k)); a2 = g * a1; a3 = g * a2;
    }
    inline void tick(float v0, float& lp, float& bp, float& hp) {
        const float v3 = v0 - ic2;
        const float v1 = a1 * ic1 + a2 * v3;
        const float v2 = ic2 + a2 * ic1 + a3 * v3;
        ic1 = 2 * v1 - ic1; ic2 = 2 * v2 - ic2;
        lp = v2; bp = v1; hp = v0 - k * v1 - v2;
        if (!(std::fabs(ic1) < 1e6f)) { ic1 = ic2 = 0; lp = bp = hp = 0; }
    }
    void reset() { ic1 = ic2 = 0; }
};

// RBJ biquad (shelves). Transposed direct form II.
struct Biquad {
    float b0 = 1, b1 = 0, b2 = 0, a1 = 0, a2 = 0, z1 = 0, z2 = 0;
    void shelf(bool high, float hz, float sr, float db) {
        hz = clampf(hz, 10.0f, sr * 0.45f); const float A = std::pow(10.0f, db / 40.0f), w = 2 * kPi * hz / sr, cw = std::cos(w), sw = std::sin(w);
        const float al = sw / 2 * std::sqrt(2.0f), sA = 2 * std::sqrt(A) * al; float B0, B1, B2, A0, A1, A2;
        if (!high) { B0 = A * ((A + 1) - (A - 1) * cw + sA); B1 = 2 * A * ((A - 1) - (A + 1) * cw); B2 = A * ((A + 1) - (A - 1) * cw - sA);
                     A0 = (A + 1) + (A - 1) * cw + sA; A1 = -2 * ((A - 1) + (A + 1) * cw); A2 = (A + 1) + (A - 1) * cw - sA; }
        else       { B0 = A * ((A + 1) + (A - 1) * cw + sA); B1 = -2 * A * ((A - 1) + (A + 1) * cw); B2 = A * ((A + 1) + (A - 1) * cw - sA);
                     A0 = (A + 1) - (A - 1) * cw + sA; A1 = 2 * ((A - 1) - (A + 1) * cw); A2 = (A + 1) - (A - 1) * cw - sA; }
        b0 = B0 / A0; b1 = B1 / A0; b2 = B2 / A0; a1 = A1 / A0; a2 = A2 / A0;
    }
    void peak(float hz, float sr, float db, float q) {
        hz = clampf(hz, 10.0f, sr * 0.45f); q = clampf(q, 0.1f, 30.0f);
        const float A = std::pow(10.0f, db / 40.0f), w = 2 * kPi * hz / sr, al = std::sin(w) / (2 * q), cw = std::cos(w), A0 = 1 + al / A;
        b0 = (1 + al * A) / A0; b1 = -2 * cw / A0; b2 = (1 - al * A) / A0; a1 = b1; a2 = (1 - al / A) / A0;
    }
    inline float tick(float x) { const float y = b0 * x + z1; z1 = b1 * x - a1 * y + z2; z2 = b2 * x - a2 * y; if (!(std::fabs(z1) < 1e6f)) { z1 = z2 = 0; return 0; } return y; }
    void reset() { z1 = z2 = 0; }
};

struct OnePole { float z = 0, a = 0; void setHz(float hz, float sr) { a = std::exp(-2.0f * kPi * clampf(hz, 1.0f, sr * 0.49f) / sr); }
    inline float lp(float x) { z = x + a * (z - x); return z; } inline float hp(float x) { return x - lp(x); } };

// Envelope: delay + ADSR, or AHD (hold = time or "while gate").
struct Env {
    enum St { IDLE, DELAY, ATK, HOLD, DEC, SUS, REL } st = IDLE;
    float v = 0, t = 0;
    void gate(bool reset) { if (reset) v = 0; st = DELAY; t = 0; }
    void release() { if (st != IDLE) st = REL; }
    // ahd: hold<127 = seconds hold, 127 = hold while gate. Returns value after nSamples (control rate).
    float run(int n, float sr, float del, float atk, float hold, float dec, float sus, float rel, bool ahd, bool gateOn) {
        const float dt = (float)n / sr;
        switch (st) {
            case IDLE: v = 0; break;
            case DELAY: t += dt; if (t >= del) { st = ATK; t = 0; } break;
            case ATK: { v += dt / std::max(atk, 1e-4f); if (v >= 1) { v = 1; st = ahd ? HOLD : DEC; t = 0; } break; }
            case HOLD: { t += dt; const bool noteHold = hold < 0; if ((noteHold && !gateOn) || (!noteHold && t >= hold)) st = DEC; break; }
            case DEC: { const float target = ahd ? 0.0f : sus; v = target + (v - target) * std::exp(-dt * 4.6f / std::max(dec, 1e-4f));
                        if (ahd) { if (v < 1e-4f) { v = 0; st = IDLE; } } else if (std::fabs(v - sus) < 1e-4f) { v = sus; st = SUS; } break; }
            case SUS: v = sus; break;
            case REL: { if (ahd) { v *= std::exp(-dt * 4.6f / std::max(dec, 1e-4f)); }
                        else v *= std::exp(-dt * 4.6f / std::max(rel, 1e-4f));
                        if (v < 1e-4f) { v = 0; st = IDLE; } break; }
        }
        return v;
    }
    bool idle() const { return st == IDLE; }
};

// Elektron-style LFO. Phase 0..1. Speed: one cycle = 2048 / (|spd| * mult) sequencer steps.
struct Lfo {
    float ph = 0, held = 0, out = 0, rnd = 0, rndPrev = 0, fadeT = 0; bool stopped = false; Rng rng;
    void trig(int mode, float sph) {
        fadeT = 0;
        if (mode == 0) return;                      // FREE
        if (mode == 2) { held = out; return; }      // HOLD
        ph = sph / 128.0f; stopped = false;
    }
    float wave(int w, float p) {
        switch (w) {
            case 0: return p < 0.25f ? p * 4 : p < 0.75f ? 2 - p * 4 : p * 4 - 4;  // tri
            case 1: return std::sin(2 * kPi * p);
            case 2: return p < 0.5f ? 1.0f : -1.0f;
            case 3: return 1.0f - 2.0f * p;                                      // saw (falling)
            case 4: return std::exp(-p * 5.0f);                                  // exp (unipolar)
            case 5: return p;                                                     // ramp (unipolar)
            default: return 0;
        }
    }
    // stepsPerSec: sequencer steps per second at the track speed. Returns -1..1 (or 0..1 for unipolar waves) * fade.
    float run(int n, float sr, float stepsPerSec, float spd, int mult, float fade, int w, float sph, int mode) {
        if (spd != 0 && !stopped) {
            const float cycSteps = 2048.0f / (std::fabs(spd) * (float)mult);
            float inc = stepsPerSec / cycSteps * (float)n / sr; if (spd < 0) inc = -inc;
            float np = ph + inc;
            if (w == 6 && (np >= 1 || np < 0)) { rndPrev = rnd; rnd = rng.bi(); }
            if ((mode == 3 && (np >= 1 || np < 0)) || (mode == 4 && ((ph < 0.5f && np >= 0.5f) || (ph > 0.5f && np <= 0.5f)))) stopped = true;
            np -= std::floor(np); ph = np;
        }
        float v;
        if (w == 6) { const float slew = sph / 127.0f; v = slew > 0 ? rndPrev + (rnd - rndPrev) * std::min(1.0f, ph / std::max(slew, 1e-3f)) : rnd; }
        else v = wave(w, ph);
        out = v;
        if (mode == 2) v = held;
        fadeT += (float)n / sr * stepsPerSec;                   // fade measured in steps
        if (fade != 0) { const float len = std::fabs(fade) / 4.0f; const float x = clampf(fadeT / std::max(len, 0.01f), 0, 1); v *= fade < 0 ? x : 1 - x; }
        return v;
    }
};

// 4-point Hermite read from a buffer (no bounds wrap: caller clamps)
inline float hermite(const float* d, int len, double pos) {
    int i = (int)std::floor(pos); const float f = (float)(pos - i);
    auto at = [&](int k) { k = k < 0 ? 0 : (k >= len ? len - 1 : k); return d[k]; };
    const float xm = at(i - 1), x0 = at(i), x1 = at(i + 1), x2 = at(i + 2);
    const float c = (x1 - xm) * 0.5f, v = x0 - x1, w = c + v, a = w + v + (x2 - x0) * 0.5f, b = w + a;
    return ((((a * f) - b) * f + c) * f + x0);
}

struct DelayLine {
    std::vector<float> b; int w = 0, n = 0;
    void alloc(int len) { b.assign((size_t)std::max(len, 4), 0.0f); n = (int)b.size(); w = 0; }
    inline void push(float x) { b[(size_t)w] = x; if (++w >= n) w = 0; }
    inline float read(float d) const { // d samples back (fractional)
        if (!(d >= 1.0f)) d = 1.0f;
        if (d > n - 2) d = (float)(n - 2);
        float rp = (float)w - d; while (rp < 0) rp += (float)n;
        int i0 = (int)rp; if (i0 >= n) i0 -= n; int i1 = i0 + 1; if (i1 >= n) i1 = 0;
        const float f = rp - (float)(int)rp; return b[(size_t)i0] + (b[(size_t)i1] - b[(size_t)i0]) * f;
    }
    void clear() { std::fill(b.begin(), b.end(), 0.0f); }
};

} // namespace dv
