// Digivert — wavetables: band-limited tables (one copy per octave), file import, built-in tables, and a
// generator that turns a recording into a wavetable. No JUCE.
#pragma once
#include "Dsp.h"
#include <complex>
#include <string>

namespace dv {

// ---------------- FFT (radix 2, in place) ----------------
inline void fft(std::vector<std::complex<double>>& a, bool inverse) {
    const size_t n = a.size();
    for (size_t i = 1, j = 0; i < n; ++i) { size_t bit = n >> 1; for (; j & bit; bit >>= 1) j ^= bit; j ^= bit; if (i < j) std::swap(a[i], a[j]); }
    for (size_t len = 2; len <= n; len <<= 1) {
        const double ang = 2 * M_PI / (double)len * (inverse ? 1 : -1); const std::complex<double> wl(std::cos(ang), std::sin(ang));
        for (size_t i = 0; i < n; i += len) { std::complex<double> w(1); for (size_t k = 0; k < len / 2; ++k) { auto u = a[i + k], v = a[i + k + len / 2] * w; a[i + k] = u + v; a[i + k + len / 2] = u - v; w *= wl; } }
    }
    if (inverse) for (auto& x : a) x /= (double)n;
}

// ---------------- the table ----------------
// Each frame is stored once per mip level. Level l keeps harmonics up to 1024 >> l, at a power-of-two size that
// holds them with headroom for linear interpolation. Raw tables ("_r" files) keep their frames as they are and
// are read without interpolation (the lo-fi, stepped sound of short waves).
struct Wavetable {
    int frames = 1, N = 2048, nLev = 1; bool raw = false;
    int size[12] = {}, mask[12] = {}, maxH[12] = {}; size_t off[12] = {};
    std::vector<float> d; std::string name;
    int levelFor(float hz, float sr) const {
        if (raw) return 0;
        int l = 0; const float lim = 0.45f * sr;
        while (l < nLev - 1 && (float)maxH[l] * hz > lim) ++l;
        return l;
    }
    // frame: 0 .. frames-1 (blended), ph: 0..1
    inline float read(int lev, float frame, float ph) const {
        if (!(frame >= 0)) frame = 0;
        if (frame > (float)(frames - 1)) frame = (float)(frames - 1);
        const int f0 = (int)frame; const int f1 = f0 + 1 < frames ? f0 + 1 : f0; const float ff = frame - (float)f0;
        const int sz = size[lev], m = mask[lev]; const float* b0 = d.data() + off[lev] + (size_t)f0 * (size_t)sz; const float* b1 = d.data() + off[lev] + (size_t)f1 * (size_t)sz;
        if (raw) { const int i = (int)(ph * (float)sz) & m; return b0[i] + (b1[i] - b0[i]) * ff; }
        const float x = ph * (float)sz; const int i = (int)x & m; const int j = (i + 1) & m; const float t = x - std::floor(x);
        const float a = b0[i] + (b0[j] - b0[i]) * t, b = b1[i] + (b1[j] - b1[i]) * t;
        return a + (b - a) * ff;
    }
};
using WtPtr = std::shared_ptr<const Wavetable>;

inline int nextPow2(int n) { int p = 1; while (p < n) p <<= 1; return p; }

// Build a table from single-cycle frames (any length each). DC is removed, and the whole table is scaled to a peak of 1.
inline WtPtr makeWavetable(const std::vector<std::vector<float>>& framesIn, bool raw, const std::string& name) {
    auto w = std::make_shared<Wavetable>(); w->name = name;
    std::vector<std::vector<float>> fr;
    for (auto& f : framesIn) if (f.size() >= 4) fr.push_back(f);
    if (fr.empty()) fr.push_back(std::vector<float>(2048, 0.0f));
    if (fr.size() > 64) { std::vector<std::vector<float>> pick; for (int i = 0; i < 64; ++i) pick.push_back(fr[(size_t)std::llround((double)i * (double)(fr.size() - 1) / 63.0)]); fr.swap(pick); }
    w->frames = (int)fr.size();
    if (raw) {
        const int N = std::max(4, std::min(4096, nextPow2((int)fr[0].size())));
        w->raw = true; w->N = N; w->nLev = 1; w->size[0] = N; w->mask[0] = N - 1; w->maxH[0] = N / 2; w->off[0] = 0;
        w->d.assign((size_t)N * (size_t)w->frames, 0.0f);
        float pk = 1e-9f;
        for (int k = 0; k < w->frames; ++k) { const auto& f = fr[(size_t)k]; double mean = 0; for (float x : f) mean += x; mean /= (double)f.size();
            for (int i = 0; i < N; ++i) { const float x = f[(size_t)((long long)i * (long long)f.size() / N)] - (float)mean; w->d[(size_t)k * (size_t)N + (size_t)i] = x; pk = std::max(pk, std::fabs(x)); } }
        for (auto& x : w->d) x /= pk;
        return w;
    }
    w->N = 2048; w->nLev = 11;
    size_t total = 0;
    for (int l = 0; l < w->nLev; ++l) { w->maxH[l] = 1024 >> l; w->size[l] = std::min(2048, std::max(128, 4 * w->maxH[l])); w->mask[l] = w->size[l] - 1; w->off[l] = total; total += (size_t)w->size[l] * (size_t)w->frames; }
    w->d.assign(total, 0.0f);
    std::vector<std::complex<double>> spec, buf;
    for (int k = 0; k < w->frames; ++k) {
        const auto& f = fr[(size_t)k]; const int n = nextPow2((int)f.size());
        // resample the frame to a power of two (linear; frames are usually already powers of two)
        spec.assign((size_t)n, 0.0);
        for (int i = 0; i < n; ++i) { const double pos = (double)i * (double)f.size() / n; const int a = (int)pos; const double t = pos - a;
            spec[(size_t)i] = f[(size_t)a % f.size()] * (1 - t) + f[(size_t)(a + 1) % f.size()] * t; }
        fft(spec, false);
        const int hAvail = n / 2 - 1;
        for (int l = 0; l < w->nLev; ++l) {
            const int sz = w->size[l], H = std::min({w->maxH[l], hAvail, sz / 2 - 1});
            buf.assign((size_t)sz, 0.0);
            for (int h = 1; h <= H; ++h) { const auto c = spec[(size_t)h] * ((double)sz / n); buf[(size_t)h] = c; buf[(size_t)(sz - h)] = std::conj(c); }
            fft(buf, true);
            float* dst = w->d.data() + w->off[l] + (size_t)k * (size_t)sz;
            for (int i = 0; i < sz; ++i) dst[i] = (float)buf[(size_t)i].real();
        }
    }
    float pk = 1e-9f; for (size_t i = 0; i < (size_t)w->size[0] * (size_t)w->frames; ++i) pk = std::max(pk, std::fabs(w->d[i]));
    for (auto& x : w->d) x /= pk;
    return w;
}

// A file read as a wavetable: frames of N samples one after another (N from "_wt<N>" in the name, else 2048).
// Files with more than 64 frames get 64 evenly spaced ones; a file shorter than one frame becomes one frame.
inline void wtNameInfo(const std::string& stem, int& N, bool& raw) {
    N = 2048; raw = false;
    const auto p = stem.rfind("_wt"); if (p == std::string::npos) return;
    size_t i = p + 3; int v = 0; int digits = 0; while (i < stem.size() && stem[i] >= '0' && stem[i] <= '9') { v = v * 10 + (stem[i] - '0'); ++i; ++digits; }
    if (!digits) return;
    if (v == 32 || v == 64 || v == 128 || v == 256 || v == 512 || v == 1024 || v == 2048 || v == 4096) N = v;
    if (i < stem.size() && (stem[i] == 'r' || stem[i] == 'R') && N <= 512) raw = true;
}
inline WtPtr wavetableFromAudio(const std::vector<float>& mono, int N, bool raw, const std::string& name) {
    std::vector<std::vector<float>> fr;
    const int count = (int)(mono.size() / (size_t)N);
    if (count < 1) fr.push_back(mono);
    else for (int k = 0; k < count; ++k) fr.emplace_back(mono.begin() + (long)k * N, mono.begin() + (long)(k + 1) * N);
    return makeWavetable(fr, raw, name);
}

// ---------------- generator: a wavetable that sounds like a recording ----------------
// 64 points spread over the audible part of the recording. At each point the local pitch period is found
// (normalised autocorrelation); one period is cut at a rising zero crossing and resampled to 2048. Every frame is
// then turned so its fundamental starts at the same phase, so moving through the table morphs instead of
// flanging. Where no clear pitch is found, a 2048-sample piece is made loopable with a circular crossfade.
inline int findPeriod(const std::vector<float>& x, int at, double sr, float& clarity) {
    const int minP = std::max(8, (int)(sr / 2000.0)), maxP = std::min(4096, (int)(sr / 30.0)), W = std::min(4096, std::max(1024, maxP * 2));
    clarity = 0; if (at < 0 || at + W + maxP >= (int)x.size()) return 0;
    double e0 = 0; for (int i = 0; i < W; ++i) e0 += (double)x[(size_t)(at + i)] * x[(size_t)(at + i)];
    if (e0 < 1e-9) return 0;
    std::vector<double> r((size_t)maxP + 1, 0.0);
    for (int p = minP; p <= maxP; ++p) { double acc = 0, e1 = 0; for (int i = 0; i < W; i += 2) { const double a = x[(size_t)(at + i)], b = x[(size_t)(at + i + p)]; acc += a * b; e1 += b * b; }
        r[(size_t)p] = acc / std::sqrt(e0 * 0.5 * e1 + 1e-12); }
    double best = -1; for (int p = minP; p <= maxP; ++p) best = std::max(best, r[(size_t)p]);
    // the first peak close to the best (avoids picking a multiple of the period)
    for (int p = minP + 1; p < maxP; ++p) if (r[(size_t)p] >= 0.9 * best && r[(size_t)p] >= r[(size_t)p - 1] && r[(size_t)p] >= r[(size_t)p + 1]) { clarity = (float)r[(size_t)p]; return p; }
    return 0;
}
inline WtPtr generateWavetable(const std::vector<float>& monoIn, double sr, const std::string& name) {
    std::vector<float> x = monoIn; if (x.size() < 64) x.resize(64, 0.0f);
    // audible region: from the first to the last 10 ms block above -40 dB of the peak
    float pk = 1e-9f; for (float v : x) pk = std::max(pk, std::fabs(v));
    const int blk = std::max(64, (int)(sr * 0.01)); int first = -1, last = 0;
    for (int b = 0; b + blk <= (int)x.size(); b += blk) { double e = 0; for (int i = 0; i < blk; ++i) e += (double)x[(size_t)(b + i)] * x[(size_t)(b + i)];
        if (std::sqrt(e / blk) > pk * 0.01) { if (first < 0) first = b; last = b + blk; } }
    if (first < 0) { first = 0; last = (int)x.size(); }
    std::vector<std::vector<float>> frames;
    for (int k = 0; k < 64; ++k) {
        const int span = std::max(1, last - first - 8192);
        const int at = first + (int)((long long)span * k / 63);
        float clar = 0; const int P = findPeriod(x, at, sr, clar);
        std::vector<float> f(2048, 0.0f);
        if (P > 0 && clar > 0.6f) {
            int z = at; for (int i = at; i < at + P && i + 1 < (int)x.size(); ++i) if (x[(size_t)i] <= 0 && x[(size_t)i + 1] > 0) { z = i; break; }
            for (int i = 0; i < 2048; ++i) { const double pos = z + (double)i * P / 2048.0; if ((int)pos + 2 < (int)x.size()) f[(size_t)i] = hermite(x.data(), (int)x.size(), pos); }
            // close the loop: blend the cycle's end into its start (tiny, removes the step if the pitch drifts)
            const int xf = 128; const float step = f[0] - (2.0f * f[2047] - f[2046]);     // jump between the cycle's end and its start
            for (int i = 0; i < xf; ++i) f[(size_t)(2048 - xf + i)] += step * (float)(i + 1) / xf;
        } else {
            const int L = 2048, X = 512; const int a = std::min(at, (int)x.size() - (L + X));
            if (a >= 0) for (int i = 0; i < L; ++i) { float v = x[(size_t)(a + X + i)]; if (i >= L - X) { const float w = (float)(i - (L - X)) / X; v = v * (1 - w) + x[(size_t)(a + i - (L - X))] * w; } f[(size_t)i] = v; }
        }
        frames.push_back(std::move(f));
    }
    // align: rotate each frame so the fundamental (bin 1) has phase -pi/2 (starts like a sine)
    std::vector<std::complex<double>> sp(2048);
    for (auto& f : frames) {
        for (int i = 0; i < 2048; ++i) sp[(size_t)i] = f[(size_t)i];
        fft(sp, false); const double ph = std::arg(sp[1]) + M_PI / 2; const double a = std::abs(sp[1]);
        if (a < 1e-6) continue;
        const double shift = ph / (2 * M_PI) * 2048.0; std::vector<float> g(2048);
        for (int i = 0; i < 2048; ++i) { double pos = i + shift; pos -= 2048.0 * std::floor(pos / 2048.0); const int i0 = (int)pos % 2048, i1 = (i0 + 1) % 2048; const float t = (float)(pos - std::floor(pos));
            g[(size_t)i] = f[(size_t)i0] * (1 - t) + f[(size_t)i1] * t; }
        f.swap(g);
    }
    return makeWavetable(frames, false, name);
}

// ---------------- built-in tables (made from harmonic recipes; no outside content) ----------------
inline const char* kFactoryWtNames[NUM_FACTORY_WT] = {"Basic Shapes", "Harmonic Sweep", "Vowels", "Pulse Width", "Sync Sweep", "Fold", "Drawbars", "Grit"};
inline WtPtr factoryWavetable(int k) {
    const int N = 2048; std::vector<std::vector<float>> fr(64, std::vector<float>((size_t)N, 0.0f));
    auto additive = [&](std::vector<float>& f, auto amp) { for (int h = 1; h <= 256; ++h) { const double a = amp(h); if (a == 0) continue; for (int i = 0; i < N; ++i) f[(size_t)i] += (float)(a * std::sin(2 * M_PI * h * i / N)); } };
    Rng rng; rng.s = 0xC0FFEEu;
    for (int j = 0; j < 64; ++j) {
        auto& f = fr[(size_t)j]; const double u = j / 63.0;
        switch (k) {
            default: case 0: { // sine -> triangle -> saw -> square -> narrow pulse
                const double s = u * 4; const int seg = std::min(3, (int)s); const double t = s - seg;
                auto shape = [&](int which, int h) -> double {
                    switch (which) { case 0: return h == 1 ? 1.0 : 0.0; case 1: return (h % 2) ? 0.81 / (h * h) * ((h / 2) % 2 ? -1 : 1) : 0.0;
                                     case 2: return 0.6 / h; case 3: return (h % 2) ? 0.8 / h : 0.0; default: { const double d = 0.1; return 0.6 * std::sin(M_PI * h * d) / (M_PI * h * d) * 2 * d; } } };
                additive(f, [&](int h) { return shape(seg, h) * (1 - t) + shape(seg + 1, h) * t; }); break; }
            case 1: { const double c = 1 + u * 40; additive(f, [&](int h) { return std::exp(-0.5 * std::pow((h - c) / (1.5 + u * 4), 2)) + (h == 1 ? 0.3 : 0.0); }); break; }
            case 2: { // saw through two formants moving a -> e -> i -> o -> u
                static const double F1[5] = {800, 400, 270, 450, 300}, F2[5] = {1200, 2000, 2300, 800, 870};
                const double s = u * 4; const int a = std::min(3, (int)s); const double t = s - a; const double f1 = F1[a] * (1 - t) + F1[a + 1] * t, f2 = F2[a] * (1 - t) + F2[a + 1] * t;
                const double f0 = 110; additive(f, [&](int h) { const double hz = h * f0; return (1.0 / h) * (1.0 / (1 + std::pow((hz - f1) / 90, 2)) + 0.6 / (1 + std::pow((hz - f2) / 120, 2)) + 0.02); }); break; }
            case 3: { const double d = 0.5 - u * 0.48; additive(f, [&](int h) { return std::sin(M_PI * h * d) / (M_PI * h); }); break; }
            case 4: { // hard-synced saw, slave ratio 1 -> 8 (band-limited when the table is built)
                const double ratio = 1 + u * 7; for (int i = 0; i < N; ++i) { const double p = std::fmod((double)i / N * ratio, 1.0); f[(size_t)i] = (float)(1 - 2 * p); } break; }
            case 5: { const double g = 1 + u * 7; for (int i = 0; i < N; ++i) { double x = std::sin(2 * M_PI * i / N) * g; for (int r = 0; r < 6 && std::fabs(x) > 1; ++r) x = x > 1 ? 2 - x : -2 - x; f[(size_t)i] = (float)x; } break; }
            case 6: { static const int bars[9] = {1, 2, 3, 4, 6, 8, 10, 12, 16};
                additive(f, [&](int h) { double a = 0; for (int b = 0; b < 9; ++b) if (bars[b] == h) { const double on = clampf((float)(u * 9 - b), 0, 1); a = (b < 3 ? 1.0 : on) * (b == 0 ? 1.0 : 0.7); } return a; }); break; }
            case 7: { // stepped, bit-crushed shapes getting coarser
                const int steps = std::max(2, (int)(64 - u * 60)); for (int i = 0; i < N; ++i) { const double ph = (double)i / N; const double x = std::sin(2 * M_PI * ph) + 0.5 * std::sin(6 * M_PI * ph + u * 3);
                    f[(size_t)i] = (float)(std::round(x * steps / 2) / (steps / 2.0)); } break; }
        }
    }
    (void)rng;
    return makeWavetable(fr, false, kFactoryWtNames[std::max(0, std::min(NUM_FACTORY_WT - 1, k))]);
}

} // namespace dv
