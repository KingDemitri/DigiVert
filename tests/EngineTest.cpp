// Headless engine test: renders the starter pattern, checks levels/NaN, and measures worst-case CPU.
#include "Kit.h"
#include <chrono>
#include <cstdio>
using namespace dv;

static int fails = 0;
#define CHECK(c, msg) do { if (!(c)) { std::printf("FAIL: %s\n", msg); ++fails; } else std::printf("ok: %s\n", msg); } while (0)

int main() {
    const float sr = 48000; const int B = 256;
    auto eng = std::make_unique<Engine>(); eng->prepare(sr, B);
    for (int t = 0; t < 8; ++t) eng->setTrackSample(t, makeKitSample(t, sr));
    starterPattern(eng->pat);
    std::vector<float> o((size_t)16 * B); float* out[16]; for (int i = 0; i < 16; ++i) out[i] = o.data() + i * B;
    Engine::HostInfo hi; hi.playing = true; hi.bpm = 120;
    double peak = 0, sum = 0; long cnt = 0; bool bad = false;
    for (int b = 0; b < (int)(sr * 4 / B); ++b) {
        hi.ppq = b * B * (hi.bpm / 60.0) / sr;
        eng->process(out, 8, B, hi, nullptr, 0);
        for (int i = 0; i < B; ++i) { const float x = out[0][i]; if (!(std::fabs(x) < 100)) bad = true; peak = std::max(peak, (double)std::fabs(x)); sum += x * x; ++cnt; }
    }
    std::printf("peak %.3f rms %.4f\n", peak, std::sqrt(sum / cnt));
    CHECK(!bad, "no NaN/inf");
    CHECK(peak > 0.05 && peak < 4.0, "starter pattern is audible and not clipping wildly");

    // locks + conditions + sends: lock the kick's TUNE on step 8, send snare to reverb
    eng->pat.t[0].steps[8].setLock(TUNE, 12); eng->base[1][SND3].store(80);
    eng->pat.t[1].steps[12].cond = 9; // 1:2
    for (int b = 0; b < (int)(sr * 2 / B); ++b) { hi.ppq = 8 + b * B * 2.0 / sr; eng->process(out, 8, B, hi, nullptr, 0);
        for (int i = 0; i < B; ++i) if (!(std::fabs(out[0][i]) < 100)) bad = true; }
    CHECK(!bad, "locks/conditions/sends stay finite");

    // worst case CPU: 8 tracks x 8 voices, long chord sample looping, all filters + drive, every FX slot busy
    for (int t = 0; t < 8; ++t) {
        eng->setTrackSample(t, makeKitSample(7, sr)); eng->base[t][PLAY].store(2); eng->base[t][LEN].store(128); eng->base[t][OVER].store(60);
        eng->base[t][BASE].store(20); eng->base[t][WDTH].store(90); eng->base[t][FX1T].store(FX_CHORUS); eng->base[t][FX2T].store(FX_COMB);
        eng->base[t][L1DST].store(FREQ + 1); eng->base[t][L1DEP].store(30); eng->base[t][SND3].store(60);
        for (int s = 0; s < 16; ++s) { auto& st = eng->pat.t[t].steps[s]; st = Step(); }
        auto& st = eng->pat.t[t].steps[0]; st.kind = 1; st.notes[0] = 48; st.notes[1] = 55; st.notes[2] = 60; st.notes[3] = 63;
        auto& st2 = eng->pat.t[t].steps[8]; st2.kind = 1; st2.notes[0] = 50; st2.notes[1] = 57; st2.notes[2] = 62; st2.notes[3] = 65;
    }
    for (int t = 8; t < 12; ++t) { eng->base[t][FX1T].store(FX_REVERB); eng->base[t][FX2T].store(FX_DELAY); }
    eng->base[15][FX1T].store(FX_COMP);
    const int blocks = (int)(sr * 8 / B);
    auto t0 = std::chrono::steady_clock::now(); int maxVoices = 0;
    for (int b = 0; b < blocks; ++b) { hi.ppq = 100 + b * B * 2.0 / sr; eng->process(out, 8, B, hi, nullptr, 0);
        int nv = 0; for (auto& tv : eng->voices) for (auto& v : tv) nv += v.active; maxVoices = std::max(maxVoices, nv); }
    const double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    std::printf("worst case: %d voices max, %.1f%% of one core (8 s of audio in %.3f s)\n", maxVoices, secs / 8.0 * 100.0, secs);
    return fails ? 1 : 0;
}
