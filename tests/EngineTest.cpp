#include <string>
#include <memory>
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

// ---------- stage 5 ----------
struct Run5 { Engine& e; float sr; int B; std::vector<float> o; float* out[16]; double ppq = 0; double bpm = 120;
    Run5(Engine& en, float s, int b) : e(en), sr(s), B(b), o((size_t)16 * b) { for (int i = 0; i < 16; ++i) out[i] = o.data() + i * b; }
    void block(bool playing, const Engine::MidiEv* m = nullptr, int nm = 0) { Engine::HostInfo hi; hi.playing = playing; hi.bpm = bpm; hi.ppq = ppq;
        e.run(out, 8, B, hi, m, nm); if (playing) ppq += B * (bpm / 60.0) / sr; }
    // run until song position (1X steps) reaches m; returns notes started on track t meanwhile
    int until(double m, int t = 0) { const uint32_t a0 = e.ageCounter; (void)t; while (ppq * 4.0 < m - 1e-9) block(true); return (int)(e.ageCounter - a0); }
};
static int newestNote(Engine& e, int t) { int best = -1; uint32_t age = 0; for (auto& v : e.voices[t]) if (v.active && v.age >= age) { age = v.age; best = v.note; } return best; }
static void clearPat(Engine& e) { std::memcpy((void*)&e.pat, (const void*)e.blank.get(), sizeof(Pattern)); }
static void stage5(float sr) {
    std::printf("-- stage 5 --\n");
    const int B = 64;
    auto eng = std::make_unique<Engine>(); Engine& e = *eng; e.prepare(sr, 256);
    for (int t = 0; t < 8; ++t) e.setTrackSample(t, makeKitSample(t, sr));
    for (int t = 1; t < 16; ++t) e.base[t][LEVEL].store(0);
    // Euclidean: 3 over 8 = tresillo; generators combine with OR / XOR / AND / SUB
    {   clearPat(e); e.pat.t[0].length = 8; e.base[0][EUC].store(1); e.base[0][PL1].store(3); e.base[0][PL2].store(0);
        Run5 r(e, sr, B); CHECK(r.until(8.0) == 3, "euclidean 3 pulses over 8 steps play 3 trigs");
        bool hits[8]; for (int j = 0; j < 8; ++j) hits[j] = eucHit(j, 3, 8, 0); CHECK(hits[0] && hits[3] && hits[6] && !hits[1] && !hits[2], "euclidean 3/8 lands on steps 1, 4 and 7");
        e.base[0][PL1].store(4); e.base[0][PL2].store(2);
        int n[4]; for (int op = 0; op < 4; ++op) { e.base[0][EOP].store((float)op); Run5 q(e, sr, B); q.ppq = 0; e.allOff(); n[op] = q.until(8.0); }
        std::printf("  OR %d XOR %d AND %d SUB %d\n", n[0], n[1], n[2], n[3]);
        CHECK(n[0] == 4 && n[1] == 2 && n[2] == 2 && n[3] == 2, "euclidean OR/XOR/AND/SUB combine the generators");
        e.base[0][EOP].store(0); e.base[0][PL2].store(0); e.base[0][PL1].store(1); e.base[0][TRO].store(3);
        bool h3 = false; { Run5 q(e, sr, B); while (q.ppq * 4 < 2.9) q.block(true); const uint32_t a = e.ageCounter; while (q.ppq * 4 < 3.5) q.block(true); h3 = e.ageCounter == a + 1; }
        CHECK(h3, "track rotation moves the euclidean trig to step 4");
        e.base[0][EUC].store(0); e.base[0][TRO].store(0); e.allOff(); }
    // Arpeggiator: hold C E G live (FL), UP at 1/16 plays C E G C ...; range 2 adds the octave; offsets and muted steps
    {   clearPat(e); e.base[0][ARPM].store(2); e.base[0][ASPD].store(3); e.base[0][ARNG].store(1); e.base[0][ALEN].store(16); e.base[0][ANLN].store(4);
        Run5 r(e, sr, B);
        auto grab = [&](int count) { std::vector<int> ns; uint32_t last = e.ageCounter; int guard = 0;
            while ((int)ns.size() < count && guard++ < 20000) { r.block(false); if (e.ageCounter != last) { last = e.ageCounter; ns.push_back(newestNote(e, 0)); } } return ns; };
        Engine::MidiEv on[3] = {{0, 1, 1, 64, 0.8f}, {0, 1, 1, 60, 0.8f}, {0, 1, 1, 67, 0.8f}};
        r.block(false, on, 3);
        auto ns = grab(6);
        std::printf("  arp up:"); for (int x : ns) std::printf(" %d", x); std::printf("\n");
        CHECK(ns.size() == 6 && ns[0] == 64 && ns[1] == 67 && ns[2] == 60 && ns[3] == 64 && ns[4] == 67 && ns[5] == 60, "arp UP cycles the held notes in pitch order (the first key starts it)");
        // timing: 1/16 at 120 BPM = 125 ms between notes
        { uint32_t a = e.ageCounter; int blocks = 0; while (e.ageCounter == a && blocks < 1000) { r.block(false); ++blocks; } a = e.ageCounter; int b2 = 0; while (e.ageCounter == a && b2 < 1000) { r.block(false); ++b2; }
          const double ms = b2 * B * 1000.0 / sr; std::printf("  arp step %.1f ms\n", ms); CHECK(std::fabs(ms - 125) < 3, "arp speed 1/16 = 125 ms at 120 BPM"); }
        Engine::MidiEv off[3] = {{0, 0, 1, 60, 0}, {0, 0, 1, 64, 0}, {0, 0, 1, 67, 0}};
        r.block(false, off, 3); for (int i = 0; i < 120; ++i) r.block(false);
        CHECK(!e.arp[0].run && e.arp[0].n == 0, "releasing the keys stops the arpeggio");
        e.base[0][ARNG].store(2); e.base[0][ARPM].store(2); e.base[0][AO2].store(12); e.base[0][AMSK].store(4.0f);   // step 2 +12, step 3 muted
        Engine::MidiEv on2[2] = {{0, 1, 1, 60, 0.8f}, {0, 1, 1, 64, 0.8f}};
        r.block(false, on2, 2); ns = grab(4);
        std::printf("  arp range 2 + offset + mute:"); for (int x : ns) std::printf(" %d", x); std::printf("\n");
        CHECK(ns.size() == 4 && ns[0] == 76 && ns[1] == 76 && ns[2] == 60 && ns[3] == 64, "arp range adds an octave per pass; step offsets transpose; muted steps skip");
        r.block(false, off, 3); e.base[0][ARPM].store(0); e.base[0][AO2].store(0); e.base[0][AMSK].store(0); e.allOff();
        // sequencer trigs feed the arp too
        clearPat(e); e.pat.t[0].steps[0].kind = 1; e.pat.t[0].steps[0].notes[0] = 48; e.pat.t[0].steps[0].notes[1] = 55; e.pat.t[0].steps[0].len = 64;   // 8 steps long
        e.base[0][ARPM].store(4); e.base[0][ARNG].store(1);
        Run5 q(e, sr, B); const int cnt = q.until(8.0); std::printf("  arp from a sequencer chord: %d notes in 8 steps\n", cnt);
        CHECK(cnt >= 7 && cnt <= 9, "a long sequencer trig is arpeggiated (one note per step)");
        e.base[0][ARPM].store(0); e.allOff(); }
    // Chord mode: D in C major with 1-3-5 = D F A; FILTER drops notes outside the scale
    {   clearPat(e); e.pat.hdr.chordOn = 1; e.pat.hdr.scale = 1; e.pat.hdr.root = 0; e.pat.hdr.shape = 0; e.base[0][POLY].store(8);
        Run5 r(e, sr, B); Engine::MidiEv on[1] = {{0, 1, 1, 62, 0.8f}}; r.block(false, on, 1);
        int got[3] = {0, 0, 0}; for (auto& v : e.voices[0]) if (v.active && v.gate) { if (v.note == 62) got[0]++; if (v.note == 65) got[1]++; if (v.note == 69) got[2]++; }
        CHECK(got[0] == 1 && got[1] == 1 && got[2] == 1, "chord mode: D in C major plays D F A");
        Engine::MidiEv off[1] = {{0, 0, 1, 62, 0}}; r.block(false, off, 1); int held = 0; for (auto& v : e.voices[0]) if (v.active && v.gate) ++held;
        CHECK(held == 0, "releasing the key releases the whole chord");
        e.pat.hdr.chordOn = 0; e.pat.hdr.guide = 3; const uint32_t a = e.ageCounter; Engine::MidiEv cs[1] = {{0, 1, 1, 61, 0.8f}}; r.block(false, cs, 1);
        CHECK(e.ageCounter == a, "GUIDE FILTER drops notes outside the scale");
        e.pat.hdr.guide = 2; Engine::MidiEv cs2[1] = {{0, 1, 1, 61, 0.8f}}; r.block(false, cs2, 1); CHECK(newestNote(e, 0) == 60, "GUIDE SNAP moves C# to C in C major");
        int out4[4]; PatHdr h; h.chordOn = 1; h.scale = 0; h.shape = 10; CHECK(chordNotes(60, h, out4) == 4 && out4[3] == 70, "chromatic MIN7 on C = C Eb G Bb");
        e.pat.hdr = PatHdr(); Engine::MidiEv offs[1] = {{0, 0, 1, 61, 0}}; r.block(false, offs, 1); e.allOff(); }
    // Pattern slots: pack/unpack round trip
    {   auto a = std::make_unique<Pattern>(), b = std::make_unique<Pattern>(); Rng rr;
        for (int i = 0; i < 300; ++i) { const int t = (int)(rr.next() * 16), k = (int)(rr.next() * 256); auto& st = a->t[t].steps[k]; st.kind = 1 + (rr.next() > 0.5f); st.notes[0] = (uint8_t)(30 + rr.next() * 60); st.setLock(TUNE, rr.next() * 10); }
        for (int i = 0; i < 100; ++i) { auto& st = a->sub[(int)(rr.next() * 8)][(int)(rr.next() * 8)][(int)(rr.next() * 256)]; st.kind = 1; st.micro = 3; }
        a->t[3].length = 37; a->t[5].speed = 6; a->hdr.change = 48; a->hdr.mute = 5; a->slices[2].n = 3; a->slices[2].st[1] = 0.5f; a->swing = 61;
        PatSlot ps; packPattern(*a, ps); unpackPattern(ps, *b, *e.blank);
        CHECK(std::memcmp((const void*)a.get(), (const void*)b.get(), sizeof(Pattern)) == 0, "pattern slot pack/unpack round-trips every step and setting");
        CHECK(ps.steps.size() < 420, "a pattern slot keeps only the steps that hold something"); }
    // Switching: SEQUENTIAL waits for the end of the pattern (16 steps), DIRECT START restarts on the next step, the kit comes with the pattern
    auto slotWith = [&](int every, float tune) { auto pp = std::make_unique<Pattern>(); for (int s = 0; s < 16; s += every) pp->t[0].steps[s].kind = 1;
        auto sp = std::make_shared<PatSlot>(); for (int t = 0; t < NUM_TRACKS; ++t) for (int p = 0; p < NUM_P; ++p) sp->kit.base[t][p] = e.base[t][p].load();
        for (int t = 0; t < 8; ++t) for (int sb = 0; sb < NUM_SUB; ++sb) for (int p = 0; p < NUM_P; ++p) sp->kit.sub[t][sb][p] = e.subBase[t][sb][p].load();
        sp->kit.base[0][TUNE] = tune; packPattern(*pp, *sp); return std::shared_ptr<const PatSlot>(sp); };
    {   e.setSlot(0, slotWith(4, 0)); e.setSlot(1, slotWith(1, 7)); e.switchTo(0); e.seqMode.store(0);
        Run5 r(e, sr, 256);
        CHECK(r.until(2.0) == 1, "pattern A01 plays its own trigs");
        e.cue.store(1); e.transMode.store(TR_SEQ);
        r.until(15.99); const bool stillA = e.curSlot == 0;
        // 16 steps at 120 BPM = 2 s = 96000 samples = exactly block 375 with 256-sample blocks
        const uint32_t a0 = e.ageCounter; r.block(true); const bool nowB = e.curSlot == 1 && e.base[0][TUNE].load() > 6.9f;
        CHECK(stillA && nowB, "SEQUENTIAL: the cued pattern takes over exactly at the end of the playing one, with its own kit");
        r.until(24.0); const int nB = (int)(e.ageCounter - a0); std::printf("  pattern B trigs in 8 steps: %d\n", nB); CHECK(nB == 8, "the new pattern plays its own sequence from its first step");
        r.until(29.3); e.transMode.store(TR_START); e.cue.store(0);   // m = 29.3 -> switch at step 30
        r.until(30.01); std::printf("  after START: slot %d base %.3f cue %d m %.3f\n", e.curSlot, e.seqBase, e.cue.load(), r.ppq * 4); CHECK(e.curSlot == 0 && std::fabs(e.seqBase - 30.0) < 1e-6, "DIRECT START switches on the next step and starts from step 1");
        e.transMode.store(TR_JUMP); e.cue.store(1); r.until(31.01); CHECK(e.curSlot == 1 && std::fabs(e.seqBase - 30.0) < 1e-6, "DIRECT JUMP keeps the position");
        e.transMode.store(TR_TEMP); e.cue.store(0); r.until(32.01); const bool tj = e.curSlot == 0; r.until(46.5); const bool back = e.curSlot == 1;
        CHECK(tj && back, "TEMP JUMP plays the other pattern to its end, then goes back"); e.transMode.store(TR_SEQ); }
    // Stopped: a cue switches straight away
    {   Run5 r(e, sr, 256); e.cue.store(0); r.block(false); CHECK(e.curSlot == 0 && e.cue.load() < 0, "with the transport stopped a picked pattern switches at once"); }
    // Song: rows follow FL's timeline (deterministic), repeats, loop/stop, row mutes
    {   PlayList& pl = e.playList; pl.n = 2; pl.loop = true;
        pl.rows[0] = SongRow(); pl.rows[0].pat = 0; pl.rows[0].len = 16; pl.rows[1] = SongRow(); pl.rows[1].pat = 1; pl.rows[1].len = 8; pl.rows[1].reps = 2;
        e.seqMode.store(1);
        Run5 r(e, sr, 256); r.ppq = 0;
        r.until(1); const bool a = e.curSlot == 0 && e.songRow.load() == 0;
        r.until(17); const bool b = e.curSlot == 1 && e.songRow.load() == 1 && std::fabs(e.seqBase - 16) < 1e-6;
        r.until(25); const bool c = e.songRep.load() == 1 && std::fabs(e.seqBase - 24) < 1e-6;
        r.until(33); const bool d = e.curSlot == 0 && e.songRow.load() == 0;
        CHECK(a && b && c && d, "song rows play in order, repeat, and loop");
        // jump: FL's playhead moved to step 20 -> row 2
        r.ppq = 20.0 / 4.0; r.block(true); CHECK(e.songRow.load() == 1 && e.curSlot == 1, "moving FL's playhead lands on the matching song row");
        pl.rows[1].muteSet = 1; pl.rows[1].mute = 1; r.ppq = 16.0 / 4.0; const int muted = r.until(24.0); CHECK(muted == 0, "row mutes silence the track on that row");
        pl.rows[1].muteSet = 0; pl.loop = false; r.ppq = 40.0 / 4.0; const int after = r.until(48.0); CHECK(after == 0 && e.songEnded.load(), "END: STOP goes quiet after the last row");
        e.seqMode.store(0); pl.n = 0; }
    // Global mute and reset
    {   e.switchTo(1); Run5 r(e, sr, 256); e.globalMute.store(1); CHECK(r.until(16.0) == 0, "a globally muted track doesn't trig"); e.globalMute.store(0);
        e.pat.hdr.reset = 12; e.pat.t[0].length = 16; r.ppq = 0; r.until(12.5); CHECK(std::fabs(e.seqBase - 12) < 1e-6, "RESET restarts the tracks after 12 steps"); e.pat.hdr.reset = 0; }
    // AUTO change = longest track in 1X steps
    {   auto pp = std::make_unique<Pattern>(); pp->t[2].length = 32; pp->t[5].length = 16; pp->t[5].speed = 2; CHECK(patternChangeSteps(*pp) == 32, "AUTO change = longest track (1/2X speed counts double)"); }
}

int main() {
    const float sr = 48000; const int B = 256;
    stage5(sr);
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
    // ---------------- stage 4: Digitakt send chain + master overdrive ----------------
    {
        auto& E = *eng; for (int t = 0; t < NUM_TRACKS; ++t) freshTrack(E, t); E.setTrackSample(0, makeKitSample(5, sr));
        E.base[0][ROUT].store(6); E.base[0][SND1].store(127);                       // track 1 -> OUT 3 directly, and to send A
        for (int t = 12; t < 15; ++t) E.base[t][FX1T].store(FX_BYPASS);
        E.base[12][ROUT].store(5); E.base[12][SND3].store(127);                      // send A -> OUT 2 directly, and into send C
        E.base[13][ROUT].store(5);
        E.noteOn(0, 60, 1, -1, false); auto c = renderSolo(E, sr, 0.5); float pk = 0; for (float x : c.L) pk = std::max(pk, std::fabs(x));
        std::printf("  send A > send C on the mix: %.3f\n", pk); CHECK(pk > 0.01f, "send A feeds send C (Digitakt chorus > reverb chain)");
        E.allOff(); renderSolo(E, sr, 0.2); E.base[12][SND3].store(0); E.base[14][SND1].store(127); E.base[14][ROUT].store(0);
        E.noteOn(0, 60, 1, -1, false); c = renderSolo(E, sr, 0.5); pk = 0; bool fin = true; for (float x : c.L) { pk = std::max(pk, std::fabs(x)); if (!(std::fabs(x) < 8)) fin = false; }
        CHECK(fin && pk < 1e-4f, "a send can't feed an earlier send (no loops)");
        // master overdrive: changes the sound, stays finite and near the clean level
        for (int t = 0; t < NUM_TRACKS; ++t) freshTrack(E, t); E.setTrackSample(0, makeKitSample(5, sr));
        E.noteOn(0, 60, 1, -1, false); auto cl = renderSolo(E, sr, 0.5); E.allOff(); renderSolo(E, sr, 0.3);
        E.base[15][MOVD].store(127); E.noteOn(0, 60, 1, -1, false); auto dr = renderSolo(E, sr, 0.5);
        double a = 0, b2 = 0, d = 0; fin = true; for (size_t k = 0; k < std::min(cl.L.size(), dr.L.size()); ++k) { a += cl.L[k] * cl.L[k]; b2 += dr.L[k] * dr.L[k]; d += (cl.L[k] - dr.L[k]) * (cl.L[k] - dr.L[k]); if (!(std::fabs(dr.L[k]) < 4)) fin = false; }
        std::printf("  master overdrive: level %.2f dB, difference %.1f dB\n", 10 * std::log10(b2 / a), 10 * std::log10(d / a));
        CHECK(fin && std::fabs(10 * std::log10(b2 / a)) < 9 && 10 * std::log10(d / a) > -20, "master overdrive changes the sound and stays in a sensible level range");
        // compressor sidechain: a bus compressor keyed from track 2 ducks track 1's sound on bus 1
        for (int t = 0; t < NUM_TRACKS; ++t) freshTrack(E, t);
        E.setTrackSample(0, sineSample(sr, 3.0, {220})); E.setTrackSample(1, makeKitSample(0, sr));
        E.base[0][ROUT].store(1); E.base[1][ROUT].store(6);           // track 1 -> bus 1, track 2 -> OUT 3 (heard only as the key)
        E.base[8][FX1T].store(FX_COMP); { const float kd[8] = {20, 5, 60, 0, 127, 0, 64, 127}; for (int k = 0; k < 8; ++k) E.base[8][F1A + k].store(kd[k]); }
        E.noteOn(0, 57, 1, -1, false); auto self = renderSolo(E, sr, 0.6);
        E.allOff(); renderSolo(E, sr, 0.3); E.base[8][F1F].store(127.0f / 12.0f * 2.0f);   // SCS = TRK2
        E.noteOn(0, 57, 1, -1, false); E.noteOn(1, 60, 1, -1, false); auto keyed = renderSolo(E, sr, 0.6);
        auto rmsW = [&](const Cap& cc, double a2, double b3) { double e2 = 0; size_t i0 = (size_t)(a2 * sr), i1 = (size_t)(b3 * sr); for (size_t k = i0; k < i1; ++k) e2 += cc.L[k] * cc.L[k]; return std::sqrt(e2 / (double)(i1 - i0)); };
        std::printf("  bus comp keyed by TRK2: %.3f (own input %.3f)\n", rmsW(keyed, 0.02, 0.12), rmsW(self, 0.02, 0.12));
        CHECK(rmsW(keyed, 0.02, 0.12) < rmsW(self, 0.02, 0.12) * 0.7, "compressor sidechain (SCS) ducks a bus from another track");
        // FX LFO: square LFO on SEND 1 level makes the send come and go
        for (int t = 0; t < NUM_TRACKS; ++t) freshTrack(E, t); E.setTrackSample(0, sineSample(sr, 3.0, {220}));
        E.base[0][ROUT].store(6); E.base[0][SND1].store(64); E.base[12][FX1T].store(FX_BYPASS);
        E.base[0][XL1DST].store(17); E.base[0][XL1WAV].store(2); E.base[0][XL1DEP].store(63); E.base[0][XL1MOD].store(0); E.base[0][XL1SPD].store(32); E.base[0][XL1MUL].store(3);
        E.noteOn(0, 57, 1, -1, false); { auto cc = renderSolo(E, sr, 1.0, 128); double mn = 9, mx = 0; for (int w = 0; w < 20; ++w) { double e2 = 0; for (int k = 0; k < 2400; ++k) e2 += cc.L[(size_t)(w * 2400 + k)] * cc.L[(size_t)(w * 2400 + k)]; e2 = std::sqrt(e2 / 2400); mn = std::min(mn, e2); mx = std::max(mx, e2); }
          std::printf("  FX LFO on SEND 1: level %.3f .. %.3f\n", mn, mx); CHECK(mx > 0.05 && mn < mx * 0.2, "FX LFO moves a send level (square wave turns the send on and off)"); }
        // a note played live (FL piano roll, not the sequencer) restarts the Pulse Gate in NOTE mode
        for (int t = 0; t < NUM_TRACKS; ++t) freshTrack(E, t); E.setTrackSample(0, sineSample(sr, 3.0, {220}));
        for (int k = 0; k < 16; ++k) E.pat.t[0].pulse[0][k] = k == 0 ? 127 : 0;
        E.base[0][FX1T].store(FX_PULSE); { const float kd[8] = {0, 127, 0, 127, 0, 0, 16, 60}; for (int k = 0; k < 8; ++k) E.base[0][F1A + k].store(kd[k]); }
        E.noteOn(0, 57, 1, -1, false); renderSolo(E, sr, 0.3);
        E.noteOn(0, 57, 1, -1, false); { auto cc = renderSolo(E, sr, 0.06); double e2 = 0; for (size_t k = 480; k < 2400; ++k) e2 += cc.L[k] * cc.L[k];
          std::printf("  pulse gate right after a live note: %.3f\n", std::sqrt(e2 / 1920)); CHECK(std::sqrt(e2 / 1920) > 0.05, "a live (piano roll) note restarts the Pulse Gate"); }
        for (int t = 0; t < NUM_TRACKS; ++t) freshTrack(E, t); for (int t = 0; t < 8; ++t) E.setTrackSample(t, makeKitSample(t, sr));
    }
    // ---------------- stage 4: FX library ----------------
    {
        const float fsr = 48000; const int B = 256;
        auto runFx = [&](int type, const float* kn, std::vector<float>& L, std::vector<float>& R, bool send, FxCtx c, int trigEvery = 0) {
            auto slot = std::make_unique<FxSlot>(); slot->prepare(fsr, 2.0f);
            for (size_t o = 0; o < L.size(); o += B) { const int m = (int)std::min<size_t>(B, L.size() - o);
                c.noteTrig = trigEvery > 0 && (o / B) % (size_t)trigEvery == 0; c.gate = true;
                slot->process(type, kn, L.data() + o, R.data() + o, m, c, send); }
        };
        auto tone = [&](double hz, double secs, double amp) { std::vector<float> v((size_t)(secs * fsr)); for (size_t i = 0; i < v.size(); ++i) v[i] = (float)(amp * std::sin(2 * M_PI * hz * (double)i / fsr)); return v; };
        auto peakHz = [&](const std::vector<float>& v, size_t a, size_t b2, double lo, double hi) { double best = 0, bh = lo; for (double h = lo; h <= hi; h += 1.0) { double re = 0, im = 0;
            for (size_t i = a; i < b2; ++i) { re += v[i] * std::cos(2 * M_PI * h * (double)i / fsr); im += v[i] * std::sin(2 * M_PI * h * (double)i / fsr); } const double mg = re * re + im * im; if (mg > best) { best = mg; bh = h; } } return bh; };
        auto rms = [&](const std::vector<float>& v, size_t a, size_t b2) { double e2 = 0; for (size_t i = a; i < b2; ++i) e2 += (double)v[i] * v[i]; return std::sqrt(e2 / (double)std::max<size_t>(1, b2 - a)); };
        FxCtx c; c.sr = fsr; c.bpm = 120; c.stepsPerSec = 8;
        // every effect, at its defaults and with all knobs at 0 / 127 / random, on loud noise then silence: finite, bounded
        Rng rr; bool allFin = true; float worst = 0; int worstType = 0;
        for (int type = 1; type < FX_COUNT; ++type) for (int mode = 0; mode < 4; ++mode) {
            float kn[8]; for (int k = 0; k < 8; ++k) kn[k] = mode == 0 ? kFx[type].def[k] : mode == 1 ? 0.0f : mode == 2 ? 127.0f : std::floor(rr.next() * 128.0f);
            if (type == FX_PULSE && mode != 0) kn[6] = std::max(1.0f, kn[6]);
            std::vector<float> L((size_t)(3 * fsr)), R(L.size());
            for (size_t i = 0; i < (size_t)fsr; ++i) { L[i] = rr.bi() * 0.9f; R[i] = rr.bi() * 0.9f; }
            runFx(type, kn, L, R, false, c, 40);
            for (size_t i = 0; i < L.size(); ++i) { if (!(std::fabs(L[i]) < 50 && std::fabs(R[i]) < 50)) allFin = false; const float a = std::max(std::fabs(L[i]), std::fabs(R[i])); if (a > worst) { worst = a; worstType = type; } }
        }
        std::printf("  FX library loudest peak %.2f (%s)\n", worst, kFx[worstType].name);
        CHECK(allFin && worst < 40.0f, "every FX stays finite and bounded at defaults and extreme settings (EQs at +18 dB on every band are the loudest)");
        // neutral EQs pass the signal unchanged in level
        { float kn[8]; for (int k = 0; k < 8; ++k) kn[k] = kFx[FX_CHEQ].def[k]; auto L = tone(1000, 1, 0.5), R = L; runFx(FX_CHEQ, kn, L, R, false, c);
          const double r0 = rms(L, 24000, 48000); std::printf("  channel EQ flat: %.3f\n", r0 / (0.5 / std::sqrt(2.0))); CHECK(std::fabs(r0 / (0.5 / std::sqrt(2.0)) - 1) < 0.05, "channel EQ at defaults is flat"); }
        { float kn[8]; for (int k = 0; k < 8; ++k) kn[k] = kFx[FX_PEQ].def[k]; auto L = tone(1000, 1, 0.5), R = L; runFx(FX_PEQ, kn, L, R, false, c);
          CHECK(std::fabs(rms(L, 24000, 48000) / (0.5 / std::sqrt(2.0)) - 1) < 0.05, "parametric EQ at defaults is flat"); }
        { float kn[8]; for (int k = 0; k < 8; ++k) kn[k] = kFx[FX_FBANK].def[k]; double lo = 9, hi = 0;
          for (double hz : {100.0, 400.0, 1500.0, 6000.0}) { auto L = tone(hz, 1, 0.5), R = L; runFx(FX_FBANK, kn, L, R, false, c); const double g = rms(L, 24000, 48000) / (0.5 / std::sqrt(2.0)); lo = std::min(lo, g); hi = std::max(hi, g); }
          std::printf("  filterbank at 64: gain %.2f .. %.2f\n", lo, hi); CHECK(lo > 0.4 && hi < 2.0, "filterbank at 64 is roughly flat (within about 6 dB)"); }
        // frequency warper shifts a 1 kHz tone up by SHFT
        { float kn[8] = {0, 0, 0, 0, 96, 64, 0, 127}; auto L = tone(1000, 1, 0.5), R = L; runFx(FX_WARPER, kn, L, R, false, c);
          const double expect = 1000 + 2000.0 * (32.0 / 64) * (32.0 / 64); const double f = peakHz(L, 12000, 36000, 1100, 1900);
          std::printf("  warper 1 kHz -> %.0f Hz (expect %.0f)\n", f, expect); CHECK(std::fabs(f - expect) < 6, "frequency warper shifts by the set amount"); }
        // chrono pitch +12 doubles the pitch
        { float kn[8] = {76, 64, 0, 0, 0, 127, 32, 127}; auto L = tone(300, 1.5, 0.5), R = L; runFx(FX_CHRONO, kn, L, R, false, c);
          const double f = peakHz(L, 24000, 60000, 400, 800); std::printf("  chrono pitch +12 on 300 Hz: %.0f Hz\n", f); CHECK(std::fabs(f - 600) < 4, "chrono pitch +12 semitones doubles the pitch"); }
        // pulse gate 1/8 pattern opens and closes 4 times per beat at 120 BPM (8 steps/s, every other step)
        { float kn[8] = {0, 40, 0, 127, 0, 1, 16, 52}; for (int k = 0; k < 8; ++k) { (void)k; } kn[5] = 127.0f / 12.0f * 2.0f;   // preset 1/8
          auto L = tone(200, 2, 0.5), R = L; runFx(FX_PULSE, kn, L, R, false, c, 1000000);
          int opens = 0; bool on = false; for (size_t i = 0; i < L.size(); i += 96) { double e2 = 0; for (size_t k = 0; k < 96 && i + k < L.size(); ++k) e2 += std::fabs(L[i + k]); const bool now = e2 / 96 > 0.1; if (now && !on) ++opens; on = now; }
          std::printf("  pulse gate opens in 2 s: %d\n", opens); CHECK(opens >= 7 && opens <= 9, "pulse gate 1/8 pattern gates 4 times per second at 120 BPM"); }
        { uint8_t pg[16] = {127,0,0,0, 64,0,0,0, 127,0,0,0, 64,0,0,0}; FxCtx c3 = c; c3.pulse = pg; float kn[8] = {0, 40, 0, 127, 0, 0, 16, 60};
          auto L = tone(200, 2, 0.5), R = L; auto slot = std::make_unique<FxSlot>(); slot->prepare(fsr, 2.0f); for (size_t o = 0; o < L.size(); o += B) slot->process(FX_PULSE, kn, L.data() + o, R.data() + o, (int)std::min<size_t>(B, L.size() - o), c3, false);
          const double a1 = rms(L, 300, 1800), a2 = rms(L, 24300, 25800), gap = rms(L, 6600, 8400);   // 8 steps/s = 6000 samples per step; GATE 40 = open about 1/3 of a step
          std::printf("  pulse gate EDIT: full %.3f, half %.3f, closed %.3f\n", a1, a2, gap); CHECK(a1 > 0.25 && std::fabs(a2 / a1 - 0.5) < 0.1 && gap < 0.02, "pulse gate EDIT pattern uses each step's strength"); }
        // transient ctrl at centre leaves the level alone; ATK up makes a drum hit's start louder
        { float kn[8]; for (int k = 0; k < 8; ++k) kn[k] = kFx[FX_TRANS].def[k]; auto L = tone(150, 1, 0.5), R = L; runFx(FX_TRANS, kn, L, R, false, c);
          CHECK(std::fabs(rms(L, 24000, 48000) / (0.5 / std::sqrt(2.0)) - 1) < 0.05, "transient ctrl at centre leaves the level alone");
          std::vector<float> H((size_t)fsr); for (size_t i = 0; i < H.size(); ++i) H[i] = (float)(0.5 * std::sin(2 * M_PI * 100 * (double)i / fsr) * std::exp(-(double)i / (0.15 * fsr)));
          auto H0 = H, Hr = H, H2 = H, Hr2 = H; float k2[8]; for (int k = 0; k < 8; ++k) k2[k] = kn[k]; k2[0] = 127; runFx(FX_TRANS, k2, H2, Hr2, false, c);
          std::printf("  transient ATK+: first 5 ms %.3f -> %.3f\n", rms(H0, 0, 240), rms(H2, 0, 240)); CHECK(rms(H2, 0, 240) > rms(H0, 0, 240) * 1.3, "transient ctrl ATK boosts the attack"); }
        // transient ctrl gate, PRE: MIX blends the gated sound with the untouched input (Elektron video); POST: gates everything
        { std::vector<float> Q((size_t)fsr); for (size_t i = 0; i < Q.size(); ++i) Q[i] = (float)(0.02 * std::sin(2 * M_PI * 300 * (double)i / fsr));   // quiet (-34 dBFS) bed
          float kp[8]; for (int k = 0; k < 8; ++k) kp[k] = kFx[FX_TRANS].def[k]; kp[3] = 100; kp[7] = 64;     // gate threshold well above the bed, 50% mix
          auto a1 = Q, b1 = Q; runFx(FX_TRANS, kp, a1, b1, false, c); float kq[8]; for (int k = 0; k < 8; ++k) kq[k] = kp[k]; kq[2] = 127; auto a2 = Q, b2 = Q; runFx(FX_TRANS, kq, a2, b2, false, c);
          const double in = rms(Q, 24000, 48000), pre = rms(a1, 24000, 48000), pst = rms(a2, 24000, 48000);
          std::printf("  transient gate on a quiet bed: PRE %.3f of input, POST %.3f\n", pre / in, pst / in);
          CHECK(std::fabs(pre / in - 0.5) < 0.08 && pst / in < 0.02, "transient ctrl gate: PRE keeps the dry half, POST gates the whole output"); }
        // reverbs and delays ring out, then decay to silence
        for (int type : {FX_RUMSK, FX_STEEL, FX_DAISY}) { float kn[8]; for (int k = 0; k < 8; ++k) kn[k] = kFx[type].def[k];
            std::vector<float> L((size_t)(12 * fsr)), R(L.size()); for (size_t i = 0; i < 2400; ++i) L[i] = R[i] = rr.bi() * 0.8f;
            runFx(type, kn, L, R, true, c); const double tail = rms(L, (size_t)(0.3 * fsr), (size_t)(0.8 * fsr)), end = rms(L, (size_t)(11 * fsr), (size_t)(12 * fsr));
            std::printf("  %s tail %.4f, after 11 s %.6f\n", kFx[type].name, tail, end); CHECK(tail > 0.001 && end < 1e-4, (std::string(kFx[type].name) + " rings out and then fades to silence").c_str()); }
        // infinite flanger and phaser change the sound but stay near the input level
        for (int type : {FX_FLANGER, FX_PHASE98, FX_WARBLE, FX_DIRT, FX_FOLDER, FX_MMF}) { float kn[8]; for (int k = 0; k < 8; ++k) kn[k] = kFx[type].def[k];
            std::vector<float> L((size_t)(2 * fsr)), R(L.size()); for (size_t i = 0; i < L.size(); ++i) L[i] = R[i] = rr.bi() * 0.3f; auto I = L;
            runFx(type, kn, L, R, false, c, 40); const double g = rms(L, 24000, 96000) / rms(I, 24000, 96000);
            std::printf("  %s level x%.2f\n", kFx[type].name, g); CHECK(g > 0.15 && g < 4.0, (std::string(kFx[type].name) + " at defaults keeps a sensible level").c_str()); }
        // every menu entry is a real FX and appears once; every location has bypass
        { bool seen[FX_COUNT] = {}; bool okm = true; for (int k = 0; k < FX_COUNT; ++k) { if (seen[kFxMenu[k]]) okm = false; seen[kFxMenu[k]] = true; } CHECK(okm && (kFxWhere[FX_BYPASS] == 15), "FX menu lists every effect once"); }
    }
    return fails ? 1 : 0;
}
