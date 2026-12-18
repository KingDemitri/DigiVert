// Headless engine test: renders the starter pattern, checks levels/NaN, and measures worst-case CPU.
#include "Kit.h"
#include <chrono>
#include <cstdio>
using namespace dv;

static int fails = 0;
#define CHECK(c, msg) do { if (!(c)) { std::printf("FAIL: %s\n", msg); ++fails; } else std::printf("ok: %s\n", msg); } while (0)


// ---------- stage 2 helpers ----------
static SamplePtr sineSample(double sr, double secs, std::initializer_list<double> freqs, float amp = 0.5f) {
    auto s = std::make_shared<Sample>(); s->sr = sr; const int n = (int)(sr * secs); s->L.resize((size_t)n); s->R.resize((size_t)n);
    std::vector<double> fs(freqs); const int parts = (int)fs.size(); double ph = 0;
    for (int i = 0; i < n; ++i) { const double f = fs[(size_t)std::min(parts - 1, i * parts / n)]; ph += f / sr; const float x = (float)(std::sin(2 * M_PI * ph) * amp); s->L[(size_t)i] = x; s->R[(size_t)i] = x; }
    analyseSample(*s); return s;
}
static SamplePtr clickLoop(double sr, double secs, int hits) {   // a "drum loop": decaying noise bursts on a grid
    auto s = std::make_shared<Sample>(); s->sr = sr; const int n = (int)(sr * secs); s->L.assign((size_t)n, 0.0f); s->R.assign((size_t)n, 0.0f); Rng r;
    for (int h = 0; h < hits; ++h) { const int st = h * n / hits; for (int i = 0; i < n / hits; ++i) { const float x = r.bi() * 0.6f * std::exp(-i / (float)(sr * 0.03)); s->L[(size_t)(st + i)] = x; s->R[(size_t)(st + i)] = x; } }
    analyseSample(*s); return s;
}
struct Cap { std::vector<float> L; };
// render track t alone with the transport stopped; returns the left output
static Cap renderSolo(Engine& e, float sr, double secs, int B = 256) {
    std::vector<float> o((size_t)16 * B); float* out[16]; for (int i = 0; i < 16; ++i) out[i] = o.data() + i * B;
    Engine::HostInfo hi; hi.playing = false; hi.bpm = 120; Cap c;
    for (int b = 0; b < (int)(sr * secs / B); ++b) { e.process(out, 8, B, hi, nullptr, 0); c.L.insert(c.L.end(), out[0], out[0] + B); }
    return c;
}
static double lastAbove(const Cap& c, float sr, float thr = 0.003f) { int last = 0; for (int i = 0; i < (int)c.L.size(); ++i) if (std::fabs(c.L[(size_t)i]) > thr) last = i; return last / (double)sr; }
// strongest frequency in a window (DFT scan, 1 Hz steps): robust to grain overlaps and decays
static double freqAt(const Cap& c, float sr, double t0, double t1) {
    const int a = (int)(t0 * sr), b = std::min((int)c.L.size() - 1, (int)(t1 * sr)); if (b <= a + 16) return 0;
    double bestF = 0, bestP = -1;
    for (double f = 60; f < 2000; f += 1.0) {
        double re = 0, im = 0; const double w = 2 * M_PI * f / sr;
        for (int i = a; i < b; i += 2) { const double win = 0.5 - 0.5 * std::cos(2 * M_PI * (i - a) / (b - a)); re += c.L[(size_t)i] * win * std::cos(w * i); im += c.L[(size_t)i] * win * std::sin(w * i); }
        const double pw = re * re + im * im; if (pw > bestP) { bestP = pw; bestF = f; }
    }
    return bestF;
}
static void solo(Engine& e, int t) { for (int k = 0; k < NUM_TRACKS; ++k) e.base[k][LEVEL].store(k == t || k >= 8 ? 100.0f : 0.0f); }
static void freshTrack(Engine& e, int t) { for (int p = 0; p < NUM_P; ++p) e.base[t][p].store(Engine::defVal(t, p)); e.allOff(); e.clearLocks(); }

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

    // ================= stage 2: machines =================
    { auto e = std::make_unique<Engine>(); e->prepare(sr, B); solo(*e, 0);
      const auto sine = sineSample(sr, 1.0, {440.0});
      e->setTrackSample(0, sine);
      // Single Player baseline: 1 s sample at its own pitch
      { freshTrack(*e, 0); e->noteOn(0, 60, 1, -1, false); auto c = renderSolo(*e, sr, 3);
        std::printf("  single: %.2f s, %.0f Hz\n", lastAbove(c, sr), freqAt(c, sr, 0.2, 0.8));
        CHECK(std::fabs(lastAbove(c, sr) - 1.0) < 0.05 && std::fabs(freqAt(c, sr, 0.2, 0.8) - 440) < 5, "single player plays the sample once at its pitch"); }
      // Repitch: 1 s sample into 1 bar at 120 BPM = 2 s, an octave down
      { freshTrack(*e, 0); e->base[0][MACH].store(M_REPITCH); e->base[0][BARS].store(4); e->noteOn(0, 60, 1, -1, false); auto c = renderSolo(*e, sr, 3);
        std::printf("  repitch: %.2f s, %.0f Hz\n", lastAbove(c, sr), freqAt(c, sr, 0.3, 1.6));
        CHECK(std::fabs(lastAbove(c, sr) - 2.0) < 0.06 && std::fabs(freqAt(c, sr, 0.3, 1.6) - 220) < 4, "repitch fits 1 bar (2 s) and the pitch follows (220 Hz)"); }
      // Stretch: 2 s at the original pitch
      { freshTrack(*e, 0); e->base[0][MACH].store(M_STRETCH); e->base[0][BARS].store(4); e->noteOn(0, 60, 1, -1, false); auto c = renderSolo(*e, sr, 3);
        std::printf("  stretch: %.2f s, %.0f Hz\n", lastAbove(c, sr), freqAt(c, sr, 0.3, 1.6));
        CHECK(std::fabs(lastAbove(c, sr) - 2.0) < 0.08 && std::fabs(freqAt(c, sr, 0.3, 1.6) - 440) < 8, "stretch fits 2 s and keeps 440 Hz"); }
      // Stretch + TUNE +12: still 2 s, 880 Hz
      { freshTrack(*e, 0); e->base[0][MACH].store(M_STRETCH); e->base[0][TUNE].store(12); e->noteOn(0, 60, 1, -1, false); auto c = renderSolo(*e, sr, 3);
        CHECK(std::fabs(lastAbove(c, sr) - 2.0) < 0.08 && std::fabs(freqAt(c, sr, 0.3, 1.6) - 880) < 15, "stretch: tune is independent of time"); }
      // Werp: lasts the bar, segments at normal pitch
      { freshTrack(*e, 0); e->base[0][MACH].store(M_WERP); e->base[0][BARS].store(4); e->base[0][SMOD].store(2); e->noteOn(0, 60, 1, -1, false); auto c = renderSolo(*e, sr, 3);
        std::printf("  werp: %.2f s, %.0f Hz\n", lastAbove(c, sr), freqAt(c, sr, 0.3, 1.6));
        CHECK(std::fabs(lastAbove(c, sr) - 2.0) < 0.1 && std::fabs(freqAt(c, sr, 0.3, 1.6) - 440) < 25, "werp spreads segments over 2 s at normal pitch"); }
      // Stretcher: SYNC 16 steps = 1 bar; RPTCH drops the pitch, TONAL and BEAT keep it
      for (int algo = 0; algo < 3; ++algo) {
        freshTrack(*e, 0); e->base[0][MACH].store(M_STRETCHER); e->base[0][ALGO].store((float)algo); e->base[0][SYNC].store(16); e->noteOn(0, 60, 1, -1, false); auto c = renderSolo(*e, sr, 3);
        const double want = algo == 0 ? 220 : 440; std::printf("  stretcher %s: %.2f s, %.0f Hz\n", kAlgoNames[algo], lastAbove(c, sr), freqAt(c, sr, 0.3, 1.6));
        CHECK(std::fabs(lastAbove(c, sr) - 2.0) < 0.1 && std::fabs(freqAt(c, sr, 0.3, 1.6) - want) < want * 0.03, algo == 0 ? "stretcher RPTCH: 2 s, pitch follows" : algo == 1 ? "stretcher BEAT: 2 s, pitch kept" : "stretcher TONAL: 2 s, pitch kept"); }
      // Stretcher free STRC = 1x leaves the length alone; it is mono
      { freshTrack(*e, 0); e->base[0][MACH].store(M_STRETCHER); e->base[0][SYNC].store(0); e->base[0][STRC].store(106); e->noteOn(0, 60, 1, -1, false); e->noteOn(0, 64, 1, -1, false);
        int nv = 0; for (auto& v : e->voices[0]) nv += v.active; auto c = renderSolo(*e, sr, 2);
        CHECK(nv == 1, "stretcher is monophonic"); CHECK(std::fabs(lastAbove(c, sr) - 1.0) < 0.08, "stretcher free 1x keeps the length"); }
      // BEAT keeps transients sharp: a stretched click loop still has 4 clear hits per loop
      { const auto loop = clickLoop(sr, 1.0, 4); e->setTrackSample(0, loop);
        freshTrack(*e, 0); e->base[0][MACH].store(M_STRETCHER); e->base[0][ALGO].store(1); e->base[0][SYNC].store(16); e->noteOn(0, 60, 1, -1, false); auto c = renderSolo(*e, sr, 2.2);
        int hits = 0; float env = 0; bool hiS = false; for (float x : c.L) { env = std::max(std::fabs(x), env * 0.999f); if (!hiS && env > 0.25f) { ++hits; hiS = true; } if (hiS && env < 0.05f) hiS = false; }
        std::printf("  beat hits: %d (want 4)\n", hits); CHECK(hits == 4, "stretcher BEAT keeps every hit");
        e->setTrackSample(0, sine); }
      // Grid: 4 slices of a 4-tone sample; slice 3 plays the third tone
      { const auto four = sineSample(sr, 2.0, {200.0, 300.0, 400.0, 500.0}); e->setTrackSample(0, four);
        freshTrack(*e, 0); e->base[0][MACH].store(M_GRID); e->base[0][GRID].store(4); e->base[0][SLICE].store(3); e->noteOn(0, 60, 1, -1, false); auto c = renderSolo(*e, sr, 1.2);
        std::printf("  grid slice 3: %.2f s, %.0f Hz\n", lastAbove(c, sr), freqAt(c, sr, 0.05, 0.45));
        CHECK(std::fabs(lastAbove(c, sr) - 0.5) < 0.03 && std::fabs(freqAt(c, sr, 0.05, 0.45) - 400) < 6, "grid plays slice 3 only");
        // NOTE mode: C1 + 1 = slice 2; S.LEN 2 plays slices 2-3
        freshTrack(*e, 0); e->base[0][MACH].store(M_GRID); e->base[0][GRID].store(4); e->base[0][SLICE].store(0); e->base[0][SLEN].store(2); e->noteOn(0, 25, 1, -1, false); c = renderSolo(*e, sr, 1.5);
        CHECK(std::fabs(lastAbove(c, sr) - 1.0) < 0.03 && std::fabs(freqAt(c, sr, 0.05, 0.45) - 300) < 6, "grid NOTE mode: note picks the slice, S.LEN chains slices");
        // Slice machine with custom points
        auto& ss = e->pat.slices[0]; ss.n = 2; ss.st[0] = 0; ss.en[0] = 0.25f; ss.lp[0] = 0; ss.st[1] = 0.5f; ss.en[1] = 1.0f; ss.lp[1] = 0.5f;
        freshTrack(*e, 0); e->base[0][MACH].store(M_SLICE); e->base[0][SLICE].store(2); e->noteOn(0, 60, 1, -1, false); c = renderSolo(*e, sr, 1.5);
        CHECK(std::fabs(lastAbove(c, sr) - 1.0) < 0.03 && std::fabs(freqAt(c, sr, 0.05, 0.45) - 400) < 6, "slice machine plays the user's slice");
        e->setTrackSample(0, sine); }
      // Multi Player: two zones, velocity layers, round robin
      { auto in = std::make_shared<Instrument>(); auto mk = [&](int root, double f) { Region r; r.own = sineSample(sr, 0.6, {f}); r.s = r.own.get(); r.root = root; return r; };
        Zone z1; z1.root = 48; Layer soft; soft.lo = 0; soft.hi = 63; soft.regs.push_back(mk(48, 130.81)); Layer loud; loud.lo = 64; loud.hi = 127; loud.rr = 0;
        loud.regs.push_back(mk(48, 130.81)); loud.regs.push_back(mk(48, 131.81)); z1.layers = {soft, loud};
        Zone z2; z2.root = 72; Layer l2; l2.regs.push_back(mk(72, 523.25)); z2.layers = {l2};
        in->zones = {z1, z2}; e->setInstrument(0, in);
        freshTrack(*e, 0); e->base[0][MACH].store(M_MULTI);
        e->noteOn(0, 50, 1, -1, false); auto c = renderSolo(*e, sr, 0.8); const double f1 = freqAt(c, sr, 0.05, 0.5);
        e->noteOn(0, 70, 1, -1, false); c = renderSolo(*e, sr, 0.8); const double f2 = freqAt(c, sr, 0.05, 0.5);
        std::printf("  multi: note 50 -> %.1f Hz (want 146.8), note 70 -> %.1f Hz (want 466.2)\n", f1, f2);
        CHECK(std::fabs(f1 - 146.83) < 2 && std::fabs(f2 - 466.16) < 5, "multi player picks the nearest root zone and transposes from it");
        // round robin alternates the two loud samples
        const Region* a = e->pickRegion(0, *in, 0, 1.0f); const Region* b = e->pickRegion(0, *in, 0, 1.0f); const Region* s0 = e->pickRegion(0, *in, 0, 0.2f);
        CHECK(a != b && s0 == &in->zones[0].layers[0].regs[0], "velocity layers and forward round robin");
        // vibrato moves the pitch
        freshTrack(*e, 0); e->base[0][MACH].store(M_MULTI); e->base[0][VIBR].store(127); e->noteOn(0, 72, 1, -1, false); c = renderSolo(*e, sr, 0.6);
        double mn = 1e9, mx = 0; for (double t0 = 0.02; t0 < 0.5; t0 += 0.04) { const double f = freqAt(c, sr, t0, t0 + 0.04); mn = std::min(mn, f); mx = std::max(mx, f); }
        CHECK(mx - mn > 20, "multi player vibrato"); }
      // Subtracks: 8 lanes, own tune, choke, routing
      { auto in = std::make_shared<Instrument>(); in->subtracks = true;
        for (int st = 0; st < 8; ++st) { Zone z; Layer l; Region r; r.own = sineSample(sr, 1.0, {200.0 + 100 * st}); r.s = r.own.get(); l.regs.push_back(r); z.layers.push_back(l); in->zones.push_back(z); }
        e->setInstrument(0, in); freshTrack(*e, 0); e->base[0][MACH].store(M_SUB);
        for (int st = 0; st < 8; ++st) for (int p = 0; p < NUM_P; ++p) e->subBase[0][st][p].store(kParams[p].def);
        e->noteOn(0, kSubNotes[2], 1, -1, false); auto c = renderSolo(*e, sr, 0.5);
        CHECK(std::fabs(freqAt(c, sr, 0.05, 0.4) - 400) < 6, "MIDI note E (64) plays subtrack 3");
        e->allOff(); e->subBase[0][2][TUNE].store(12); e->noteOn(0, 64, 1, -1, false); c = renderSolo(*e, sr, 0.5);
        CHECK(std::fabs(freqAt(c, sr, 0.05, 0.4) - 800) < 10, "each subtrack has its own TUNE");
        e->allOff(); e->subBase[0][2][TUNE].store(0);
        // choke group: 1 and 2 in group A, playing 2 cuts 1
        e->subBase[0][0][CHOKE].store(1); e->subBase[0][1][CHOKE].store(1);
        e->noteOn(0, 60, 1, -1, false); renderSolo(*e, sr, 0.1); e->noteOn(0, 62, 1, -1, false); renderSolo(*e, sr, 0.05);
        CHECK(!e->voices[0][0].active && e->voices[0][1].active, "choke group cuts the other subtrack");
        e->allOff();
        // sequenced lanes: lane 4 on steps 0 and 8, supertrack trigs make no sound
        starterPattern(e->pat); e->pat.t[0].steps[0].kind = 1;
        e->pat.sub[0][3][0].kind = 1; e->pat.sub[0][3][8].kind = 1; e->pat.sub[0][3][8].setLock(TUNE, 12);
        std::vector<float> o2((size_t)16 * B); float* out2[16]; for (int i = 0; i < 16; ++i) out2[i] = o2.data() + i * B;
        Engine::HostInfo h2; h2.playing = true; h2.bpm = 120; Cap c2;
        for (int b = 0; b < (int)(sr * 2 / B); ++b) { h2.ppq = b * B * 2.0 / sr; e->process(out2, 8, B, h2, nullptr, 0); c2.L.insert(c2.L.end(), out2[0], out2[0] + B); }
        std::printf("  lane: %.0f Hz then %.0f Hz\n", freqAt(c2, sr, 0.01, 0.12), freqAt(c2, sr, 1.01, 1.12));
        CHECK(std::fabs(freqAt(c2, sr, 0.01, 0.12) - 500) < 8 && std::fabs(freqAt(c2, sr, 1.01, 1.12) - 1000) < 15, "subtrack lane plays, with its own locks");
        // OFF routing: only sends are heard (none here) -> silence; with SND3 the reverb gets it
        e->allOff(); e->subBase[0][3][SROUT].store(3); c = renderSolo(*e, sr, 0.01); e->noteOn(0, 65, 1, -1, false); c = renderSolo(*e, sr, 0.5);
        float pk = 0; for (float x : c.L) pk = std::max(pk, std::fabs(x)); CHECK(pk < 1e-4f, "subtrack routing OFF is silent without sends");
        e->allOff(); for (int k = 12; k < 15; ++k) e->fx[k][0].reset(); e->subBase[0][3][SND3].store(127); e->noteOn(0, 65, 1, -1, false); c = renderSolo(*e, sr, 0.8);
        pk = 0; for (float x : c.L) pk = std::max(pk, std::fabs(x)); CHECK(pk > 0.01f, "subtrack send reaches the send FX");
        e->subBase[0][3][SROUT].store(0); e->subBase[0][3][SND3].store(0); e->allOff(); starterPattern(e->pat); }
      // sample lock: a step locks SLOT to another pool sample
      { e->setPoolSample(20, sineSample(sr, 1.0, {660.0})); freshTrack(*e, 0); e->setTrackSample(0, sine);
        starterPattern(e->pat); for (auto& st : e->pat.t[0].steps) st = Step(); e->pat.t[0].steps[0].kind = 1; e->pat.t[0].steps[0].setLock(SLOT, 20);
        std::vector<float> o2((size_t)16 * B); float* out2[16]; for (int i = 0; i < 16; ++i) out2[i] = o2.data() + i * B;
        Engine::HostInfo h2; h2.playing = true; h2.bpm = 120; Cap c2;
        for (int b = 0; b < (int)(sr * 0.5 / B); ++b) { h2.ppq = b * B * 2.0 / sr; e->process(out2, 8, B, h2, nullptr, 0); c2.L.insert(c2.L.end(), out2[0], out2[0] + B); }
        CHECK(std::fabs(freqAt(c2, sr, 0.01, 0.12) - 660) < 8, "sample lock plays the locked pool sample"); }
      // swapping a sample while it plays stops the voice (no reading freed memory)
      { e->allOff(); freshTrack(*e, 0); e->setTrackSample(0, sine); e->noteOn(0, 60, 1, -1, false); renderSolo(*e, sr, 0.1);
        e->setTrackSample(0, sineSample(sr, 1.0, {300.0})); renderSolo(*e, sr, 0.02);
        CHECK(!e->voices[0][0].active, "replacing a pool sample stops voices that used it");
        for (int i = 0; i < 40; ++i) e->collectGarbage(); CHECK(e->graveyard.empty(), "retired samples are freed after the grace period"); }
      // NaN guard: every machine with extreme settings stays finite
      { bool bad2 = false;
        for (int mch = 0; mch < M_COUNT; ++mch) for (int k = 0; k < 3; ++k) {
            freshTrack(*e, 0); e->setTrackSample(0, k == 0 ? sine : clickLoop(sr, 0.3, 3)); e->base[0][MACH].store((float)mch);
            e->base[0][TUNE].store(k == 1 ? 60.0f : k == 2 ? -60.0f : 0.0f); e->base[0][BARS].store(k == 1 ? 0.0f : 13.0f); e->base[0][PLAY].store((float)k + 1);
            e->base[0][SEG].store(k == 1 ? 0.0f : 127.0f); e->base[0][STRC].store(k == 1 ? 0.0f : 127.0f); e->base[0][SYNC].store(k == 2 ? 0.0f : 1.0f); e->base[0][ALGO].store((float)k);
            e->base[0][STRT].store(k == 2 ? 127.0f : 0.0f); e->base[0][ENDP].store(k == 2 ? 0.0f : 127.0f); e->base[0][GRID].store(64); e->base[0][SLICE].store(k == 1 ? 64.0f : 0.0f);
            for (int nn = 0; nn < 4; ++nn) e->noteOn(0, 20 + nn * 30, 1, -1, false);
            auto c = renderSolo(*e, sr, 0.6); for (float x : c.L) if (!(std::fabs(x) < 8)) bad2 = true; }
        CHECK(!bad2, "every machine stays finite at extreme settings"); }
    }

    // worst case CPU, stage 2: all 64 voices on the TONAL stretcher's heavier cousin (Stretch, 8 voices) + Werp, every FX slot busy
    { auto e = std::make_unique<Engine>(); e->prepare(sr, B); const auto pad = makeKitSample(7, sr);
      for (int t = 0; t < 8; ++t) { e->setTrackSample(t, pad); e->base[t][MACH].store(t % 2 ? M_STRETCH : M_WERP); e->base[t][PLAY].store(2); e->base[t][LEN].store(128);
        e->base[t][FX1T].store(FX_CHORUS); e->base[t][FX2T].store(FX_COMB); e->base[t][SND3].store(60); e->base[t][OVER].store(40);
        for (int k = 0; k < 8; ++k) e->noteOn(t, 48 + k * 3, 1, -1, false); }
      for (int t = 8; t < 12; ++t) { e->base[t][FX1T].store(FX_REVERB); e->base[t][FX2T].store(FX_DELAY); }
      e->base[15][FX1T].store(FX_COMP);
      std::vector<float> o2((size_t)16 * B); float* out2[16]; for (int i = 0; i < 16; ++i) out2[i] = o2.data() + i * B;
      Engine::HostInfo h2; h2.playing = false; h2.bpm = 120; int maxV = 0;
      auto t0 = std::chrono::steady_clock::now();
      for (int b = 0; b < (int)(sr * 4 / B); ++b) { e->process(out2, 8, B, h2, nullptr, 0); int nv = 0; for (auto& tv : e->voices) for (auto& v : tv) nv += v.active; maxV = std::max(maxV, nv); }
      const double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
      std::printf("worst case stage 2 (64 Stretch/Werp voices + FX): %d voices, %.1f%% of one core\n", maxV, secs / 4.0 * 100.0);
      // TONAL stretcher is mono, so its worst case is 8 voices; measure it alone
      for (int t = 0; t < 8; ++t) { e->base[t][MACH].store(M_STRETCHER); e->base[t][ALGO].store(2); e->base[t][SYNC].store(0); e->base[t][STRC].store(40); e->noteOn(t, 60, 1, -1, false); }
      t0 = std::chrono::steady_clock::now();
      for (int b = 0; b < (int)(sr * 4 / B); ++b) e->process(out2, 8, B, h2, nullptr, 0);
      const double s2 = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
      std::printf("8 TONAL stretchers + FX: %.1f%% of one core\n", s2 / 4.0 * 100.0); }

    // ================= stage 3: synth machines =================
    {   auto e = std::make_unique<Engine>(); e->prepare(sr, B); solo(*e, 0);
        for (int k = 0; k < NUM_FACTORY_WT; ++k) e->setWavetable(k + 1, factoryWavetable(k));
        // a pure sine table for pitch checks
        { std::vector<std::vector<float>> fr(1, std::vector<float>(2048)); for (int i = 0; i < 2048; ++i) fr[0][(size_t)i] = (float)std::sin(2 * M_PI * i / 2048.0);
          e->setWavetable(20, makeWavetable(fr, false, "sine")); }
        // Wavefinder: osc 1 on the sine table plays the note's pitch
        freshTrack(*e, 0); e->base[0][MACH].store(M_WAVEFINDER); e->base[0][WT1].store(20); e->base[0][O2LV].store(0);
        e->noteOn(0, 69, 1, -1, false); auto c = renderSolo(*e, sr, 0.5);
        double f = freqAt(c, sr, 0.1, 0.4); std::printf("  wavefinder A4: %.0f Hz\n", f); CHECK(std::fabs(f - 440) < 3, "wavefinder plays the note's pitch (A4 = 440 Hz)");
        float pk = 0; for (float x : c.L) pk = std::max(pk, std::fabs(x)); std::printf("  wavefinder peak %.3f\n", pk); CHECK(pk > 0.1f && pk < 1.5f, "wavefinder level is sensible");
        // osc 2 detune +7 semitones on its own
        e->allOff(); e->base[0][O1LV].store(0); e->base[0][O2LV].store(100); e->base[0][WT2].store(20); e->base[0][O2DT].store(7);
        e->noteOn(0, 57, 1, -1, false); c = renderSolo(*e, sr, 0.5); f = freqAt(c, sr, 0.1, 0.4); std::printf("  osc 2 A3 +7: %.0f Hz\n", f);
        CHECK(std::fabs(f - 220 * std::pow(2.0, 7 / 12.0)) < 3, "wavefinder osc 2 detune moves its pitch");
        // animation: RAMP UP one-shot on POS through the Basic Shapes table brightens the sound over time
        auto bright = [&](const Cap& cc, double t0, double t1) { const int a = (int)(t0 * sr), b = (int)(t1 * sr); double d = 0, e2 = 1e-12;
            for (int i = a + 1; i < b; ++i) { const double dx = cc.L[(size_t)i] - cc.L[(size_t)i - 1]; d += dx * dx; e2 += (double)cc.L[(size_t)i] * cc.L[(size_t)i]; } return std::sqrt(d / e2); };
        freshTrack(*e, 0); e->base[0][MACH].store(M_WAVEFINDER); e->base[0][WT1].store(1); e->base[0][O2LV].store(0);
        e->base[0][O1AN].store(3); e->base[0][O1SP].store(40); e->base[0][O1AP].store(63);
        e->noteOn(0, 48, 1, -1, false); c = renderSolo(*e, sr, 2.5);
        const double b0 = bright(c, 0.02, 0.12), b1 = bright(c, 2.2, 2.4); std::printf("  anim brightness %.3f -> %.3f\n", b0, b1);
        CHECK(b1 > b0 * 3, "wavefinder animation moves through the table");
        // unison: 4 voices, detuned, spread
        freshTrack(*e, 0); e->base[0][MACH].store(M_WAVEFINDER); e->base[0][WT1].store(20); e->base[0][O2LV].store(0); e->base[0][UNI].store(4); e->base[0][UDTN].store(30);
        e->noteOn(0, 69, 1, -1, false); c = renderSolo(*e, sr, 1.0); f = freqAt(c, sr, 0.1, 0.9); std::printf("  unison centre %.0f Hz\n", f);
        CHECK(std::fabs(f - 440) < 5, "unison keeps the pitch centred");
        // Waveswarmer: main + swarm; M.OCT -1 puts strong energy an octave down
        freshTrack(*e, 0); e->base[0][MACH].store(M_WAVESWARMER); e->base[0][WT1].store(20); e->base[0][WMIX].store(0); e->base[0][MOCT].store(-1);
        e->noteOn(0, 69, 1, -1, false); c = renderSolo(*e, sr, 0.5); f = freqAt(c, sr, 0.1, 0.4); std::printf("  swarm main M.OCT -1: %.0f Hz\n", f);
        CHECK(std::fabs(f - 220) < 3, "waveswarmer M.OCT drops the main oscillator an octave");
        e->allOff(); e->base[0][MOCT].store(0); e->base[0][WMIX].store(127); e->base[0][WDTN].store(90); e->base[0][NLEV].store(60); e->base[0][NMOD].store(80); e->base[0][PHAS].store(127);
        e->noteOn(0, 69, 1, -1, false); c = renderSolo(*e, sr, 1.0); bool fin = true; pk = 0; for (float x : c.L) { if (!(std::fabs(x) < 8)) fin = false; pk = std::max(pk, std::fabs(x)); }
        std::printf("  swarm full peak %.3f\n", pk); CHECK(fin && pk > 0.1f && pk < 2.0f, "waveswarmer with swarm, noise and modulation is finite and sensible");
        // Grainer, OSC mode on a long sine: grains play at the note's pitch
        freshTrack(*e, 0); e->setTrackSample(0, sineSample(sr, 3.0, {330})); e->base[0][MACH].store(M_GRAINER); e->base[0][GMOD].store(2); e->base[0][GSIZ].store(40); e->base[0][DENS].store(64);
        e->noteOn(0, 72, 1, -1, false); c = renderSolo(*e, sr, 1.0); f = freqAt(c, sr, 0.2, 0.9); std::printf("  grainer C5 on 330 Hz: %.0f Hz\n", f);
        CHECK(std::fabs(f - 660) < 6, "grainer transposes grains with the note (+12 = double)");
        // Grainer SYNC at 1/16 with short grains: one burst per step (8 per second at 120 BPM)
        freshTrack(*e, 0); e->setTrackSample(0, sineSample(sr, 3.0, {330})); e->base[0][MACH].store(M_GRAINER); e->base[0][GMOD].store(1); e->base[0][GSIZ].store(16);
        e->base[0][DENS].store(16); e->base[0][GAMT].store(1); e->base[0][GFAD].store(127); e->base[0][GSHP].store(10);
        e->noteOn(0, 60, 1, -1, false); c = renderSolo(*e, sr, 2.0);
        { int bursts = 0; bool on = false; for (size_t i = (size_t)(0.25 * sr); i < c.L.size(); i += 48) { double en = 0; for (int k = 0; k < 48 && i + (size_t)k < c.L.size(); ++k) en += std::fabs(c.L[i + (size_t)k]);
              const bool now = en / 48 > 0.01; if (now && !on) ++bursts; on = now; }
          std::printf("  grainer SYNC bursts in 1.75 s: %d\n", bursts); CHECK(bursts >= 13 && bursts <= 15, "grainer SYNC 1/16 starts one grain per step"); }
        // SYNC: a bigger size halves the rate (DENS 16 / SIZE 32 = 1/8, as on Elektron's video: size and density set the division together)
        freshTrack(*e, 0); e->setTrackSample(0, sineSample(sr, 3.0, {330})); e->base[0][MACH].store(M_GRAINER); e->base[0][GMOD].store(1); e->base[0][GSIZ].store(32);
        e->base[0][DENS].store(16); e->base[0][GAMT].store(1); e->base[0][GFAD].store(127); e->base[0][GSHP].store(10);
        e->noteOn(0, 60, 1, -1, false); c = renderSolo(*e, sr, 2.0);
        { int bursts = 0; bool on = false; for (size_t i = (size_t)(0.25 * sr); i < c.L.size(); i += 48) { double en = 0; for (int k = 0; k < 48 && i + (size_t)k < c.L.size(); ++k) en += std::fabs(c.L[i + (size_t)k]);
              const bool now = en / 48 > 0.01; if (now && !on) ++bursts; on = now; }
          std::printf("  grainer SYNC 1/8 bursts in 1.75 s: %d\n", bursts); CHECK(bursts >= 6 && bursts <= 8, "grainer SYNC: bigger size = slower division (1/8)"); }
        CHECK(grainSyncIdx(16, 16) == 8 && grainSyncIdx(64, 16) == 14 && grainSyncIdx(0, 127) == 0 && grainSyncIdx(127, 0) == 15, "grainer SYNC division table from density and size");
        // machine filter on the Grainer: LP 4 at a low cutoff darkens it a lot
        freshTrack(*e, 0); e->setTrackSample(0, makeKitSample(7, sr)); e->base[0][MACH].store(M_GRAINER);
        e->noteOn(0, 60, 1, -1, false); auto open = renderSolo(*e, sr, 0.6); e->allOff();
        e->base[0][FREQ].store(30); e->noteOn(0, 60, 1, -1, false); auto shut = renderSolo(*e, sr, 0.6);
        std::printf("  machine filter brightness %.3f -> %.3f\n", bright(open, 0.1, 0.5), bright(shut, 0.1, 0.5));
        CHECK(bright(shut, 0.1, 0.5) < bright(open, 0.1, 0.5) * 0.5, "grainer filter page (LP 4) works");
        // Single Player unison stays finite and ends
        freshTrack(*e, 0); e->setTrackSample(0, makeKitSample(5, sr)); e->base[0][UNI].store(8); e->base[0][UDTN].store(127);
        e->noteOn(0, 60, 1, 1000, false); c = renderSolo(*e, sr, 1.5); fin = true; for (float x : c.L) if (!(std::fabs(x) < 8)) fin = false;
        CHECK(fin && lastAbove(c, sr) < 0.8, "single player unison plays and ends with the sample");
        // stress: every synth machine at extreme settings
        bool bad3 = false;
        for (int mch = M_GRAINER; mch <= M_WAVESWARMER; ++mch) for (int k = 0; k < 3; ++k) {
            freshTrack(*e, 0); e->setTrackSample(0, k == 1 ? clickLoop(sr, 0.05, 2) : makeKitSample(7, sr)); e->base[0][MACH].store((float)mch);
            const float ext = k == 0 ? 0.0f : 1.0f;
            for (int p = DENS; p <= OPHS; ++p) e->base[0][p].store(k == 2 ? kParams[p].def : (ext > 0 ? kParams[p].hi : kParams[p].lo));
            e->base[0][TUNE].store(k == 1 ? 60.0f : -60.0f); e->base[0][WT1].store(k == 0 ? 0.0f : 1.0f); e->base[0][WT2].store(8);
            for (int an = 0; an < 12; an += 5) { e->base[0][O1AN].store((float)an); e->base[0][O2AN].store((float)(11 - an));
                for (int nn = 0; nn < 4; ++nn) e->noteOn(0, 10 + nn * 35, 1, -1, false);
                auto cc = renderSolo(*e, sr, 0.3); for (float x : cc.L) if (!(std::fabs(x) < 8)) bad3 = true; } }
        CHECK(!bad3, "synth machines stay finite at extreme settings");
    }
    // worst case CPU, stage 3: 8 tracks x 8 voices of Waveswarmer with unison, every FX slot busy
    {   auto e = std::make_unique<Engine>(); e->prepare(sr, B);
        for (int k = 0; k < NUM_FACTORY_WT; ++k) e->setWavetable(k + 1, factoryWavetable(k));
        std::vector<float> o2((size_t)16 * B); float* out2[16]; for (int i = 0; i < 16; ++i) out2[i] = o2.data() + i * B;
        Engine::HostInfo h2; h2.playing = false; h2.bpm = 120;
        auto measure = [&](int mach, int uni) {
            for (int t = 0; t < 8; ++t) { freshTrack(*e, t); e->base[t][MACH].store((float)mach); e->base[t][UNI].store((float)uni); e->base[t][O2LV].store(100); e->base[t][WMIX].store(100);
                e->base[t][NLEV].store(30); e->base[t][O1AN].store(9); e->base[t][O1AP].store(40); e->base[t][FX1T].store(FX_CHORUS); e->base[t][FX2T].store(FX_COMB); e->base[t][SND3].store(60);
                e->base[t][OVER].store(40); e->base[t][LEN].store(128); e->setTrackSample(t, makeKitSample(7, sr));
                for (int k = 0; k < 8; ++k) e->noteOn(t, 48 + k * 3, 1, -1, false); }
            for (int t = 8; t < 12; ++t) { e->base[t][FX1T].store(FX_REVERB); e->base[t][FX2T].store(FX_DELAY); }
            e->base[15][FX1T].store(FX_COMP);
            auto t0 = std::chrono::steady_clock::now();
            for (int b = 0; b < (int)(sr * 2 / B); ++b) e->process(out2, 8, B, h2, nullptr, 0);
            const double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
            std::printf("worst case %s, unison %d, 64 voices + FX: %.1f%% of one core\n", kMachNames[mach], uni, secs / 2.0 * 100.0); return secs / 2.0;
        };
        measure(M_GRAINER, 1); measure(M_WAVEFINDER, 1); measure(M_WAVEFINDER, 8); measure(M_WAVESWARMER, 1); measure(M_WAVESWARMER, 4); measure(M_WAVESWARMER, 8);
    }
    return fails ? 1 : 0;
}
