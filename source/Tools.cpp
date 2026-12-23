// Digivert after stage 5.1: instrument editor support, auto loop, Recorder, track copy/paste/swap.
// Each part also answers a common complaint from Tonverk / Digitakt II owners (see the comments).
#include "PluginProcessor.h"

using namespace dv;

// ---------------- instrument editing ----------------
// Unlike loading a file, editing may leave a kit with empty subtracks (a fresh kit to fill in).
bool DigivertProcessor::editInstrument(int t, const InstSpec& spec) {
    if (t < 0 || t >= 8) return false;
    buildInstrument(t, spec);
    { const juce::ScopedLock l(stateLock); insts[t] = spec; }
    noteUserActivity();
    return true;
}

// Tonverk users asked for a way to start a blank Subtracks kit instead of loading a factory one first.
void DigivertProcessor::newEmptyKit(int t) {
    if (t < 0 || t >= 8) return;
    InstSpec spec; spec.subtracks = true; spec.name = "New kit";
    for (int s = 0; s < NUM_SUB; ++s) { ZoneSpec z; z.root = kSubNotes[s]; z.layers.push_back(LayerSpec()); spec.zones.push_back(z); }
    engine.base[t][MACH].store((float)M_SUB);
    editInstrument(t, spec);
}

dv::SamplePtr DigivertProcessor::sampleFor(const juce::String& path) {
    { const juce::ScopedLock l(stateLock); auto it = sampleCache.find(path); if (it != sampleCache.end()) if (auto sp = it->second.lock()) return sp; }
    return readSample(path);
}

bool DigivertProcessor::specFromFile(const juce::File& f, InstSpec& out) const {
    out = InstSpec(); juce::String err;
    if (f.hasFileExtension("sfz")) return parseSfz(f, out, err);
    auto add = [&](const juce::File& af) { ZoneSpec z; z.root = 60; LayerSpec L; RegSpec r; r.path = af.getFullPathName(); L.regs.push_back(r); z.layers.push_back(L); out.zones.push_back(z); };
    if (f.isDirectory()) {
        auto fs = f.findChildFiles(juce::File::findFiles, false, "*.wav;*.aif;*.aiff;*.flac");
        std::sort(fs.begin(), fs.end(), [](const juce::File& a, const juce::File& b) { return a.getFileName().compareNatural(b.getFileName()) < 0; });
        for (auto& af : fs) add(af);
        out.name = f.getFileName();
        return !out.zones.empty();
    }
    if (f.existsAsFile()) { add(f); out.name = f.getFileNameWithoutExtension(); return true; }
    return false;
}

// Tonverk can't load a layered / round-robin instrument into one subtrack (a common request). Here:
// one .sfz or folder -> its layers (the zone nearest C4 if it has several keys); several files -> round robin, or velocity layers (asLayers).
bool DigivertProcessor::loadIntoSubtrack(int t, int sub, const juce::Array<juce::File>& files, bool asLayers) {
    if (t < 0 || t >= 8 || sub < 0 || sub >= NUM_SUB || files.isEmpty()) return false;
    InstSpec spec = instSpec(t);
    if (!spec.subtracks || spec.zones.empty()) { newEmptyKit(t); spec = instSpec(t); }
    while ((int)spec.zones.size() < NUM_SUB) { ZoneSpec z; z.root = kSubNotes[spec.zones.size()]; z.layers.push_back(LayerSpec()); spec.zones.push_back(z); }
    ZoneSpec nz; nz.root = kSubNotes[sub];
    if (files.size() == 1 && files[0].hasFileExtension("sfz")) {
        InstSpec src; if (!specFromFile(files[0], src) || src.zones.empty()) return false;
        int best = 0; for (int i = 0; i < (int)src.zones.size(); ++i) if (std::abs(src.zones[(size_t)i].root - 60) < std::abs(src.zones[(size_t)best].root - 60)) best = i;
        nz.layers = src.zones[(size_t)best].layers;
    } else {
        juce::Array<juce::File> list;
        for (auto& f : files) { if (f.isDirectory()) { InstSpec src; if (specFromFile(f, src)) for (auto& z : src.zones) for (auto& L : z.layers) for (auto& r : L.regs) list.add(juce::File(r.path)); } else list.add(f); }
        if (list.isEmpty()) return false;
        if (asLayers) {   // split the velocity range evenly, softest first (files sorted by name)
            const int n = std::min(16, list.size());
            for (int i = 0; i < n; ++i) { LayerSpec L; L.lo = i == 0 ? 0 : (int)std::lround(127.0 * i / n) + 1; L.hi = (int)std::lround(127.0 * (i + 1) / n); RegSpec r; r.path = list[i].getFullPathName(); L.regs.push_back(r); nz.layers.push_back(L); }
        } else { LayerSpec L; for (auto& f : list) { RegSpec r; r.path = f.getFullPathName(); L.regs.push_back(r); } nz.layers.push_back(L); }
    }
    spec.zones[(size_t)sub] = nz;
    return editInstrument(t, spec);
}

double DigivertProcessor::nearestZero(const Sample& s, double pos, int window) {
    const int n = s.len(); if (n < 3) return pos;
    const int p = juce::jlimit(1, n - 2, (int)pos);
    auto mono = [&](int i) { return s.R.empty() ? s.L[(size_t)i] : 0.5f * (s.L[(size_t)i] + s.R[(size_t)i]); };
    for (int d = 0; d <= window; ++d) for (int sg = -1; sg <= 1; sg += 2) {
        const int i = p + sg * d; if (i < 1 || i >= n - 1) continue;
        if (mono(i - 1) <= 0 && mono(i) > 0) return i;   // upward crossing
    }
    return pos;
}

// Users struggle to find clean loop points by hand (and with crossfades). Search: loop ends near the end of the region,
// loop starts across its middle, all at upward zero crossings; score = how alike the audio is just before each point
// (correlation of the two windows) plus how alike the level is. The best pair wins, with a crossfade of up to 100 ms.
bool DigivertProcessor::findLoop(const Sample& s, double st, double en, double& ls, double& le, float& xfSec) {
    const int n = s.len(); if (n < 256) return false;
    const int a = juce::jlimit(0, n - 1, (int)st), b = juce::jlimit(a + 1, n - 1, en > 0 ? (int)en : n - 1);
    const int L = b - a; if (L < (int)(s.sr * 0.05)) return false;
    std::vector<float> m((size_t)n); for (int i = 0; i < n; ++i) m[(size_t)i] = s.R.empty() ? s.L[(size_t)i] : 0.5f * (s.L[(size_t)i] + s.R[(size_t)i]);
    const int W = juce::jlimit(64, 2048, L / 8), stride = std::max(1, W / 256);
    auto zc = [&](int p) { for (int d = 0; d < W; ++d) { const int i = p + d; if (i > a + 1 && i < b - 1 && m[(size_t)i - 1] <= 0 && m[(size_t)i] > 0) return i; } return -1; };
    auto score = [&](int x, int y) {   // compare the W samples before x and before y
        double sxy = 0, sxx = 0, syy = 0;
        for (int k = 1; k <= W; k += stride) { const float u = m[(size_t)(x - k)], v = m[(size_t)(y - k)]; sxy += u * v; sxx += u * u; syy += v * v; }
        if (sxx < 1e-9 || syy < 1e-9) return -2.0;
        const double c = sxy / std::sqrt(sxx * syy), lv = std::min(sxx, syy) / std::max(sxx, syy);
        return c + 0.3 * lv; };
    double best = -1e9; int bs = -1, be = -1;
    for (int ei = 0; ei < 24; ++ei) {
        const int e0 = zc(b - W - (int)((double)ei / 24.0 * 0.3 * L)); if (e0 < 0 || e0 - W <= a) continue;
        for (int si = 0; si < 48; ++si) {
            const int s0 = zc(a + W + (int)((0.1 + 0.6 * si / 48.0) * L)); if (s0 < 0 || s0 >= e0 - (int)(s.sr * 0.02) || s0 - W <= a) continue;
            const double sc = score(s0, e0); if (sc > best) { best = sc; bs = s0; be = e0; }
        }
    }
    if (bs < 0) return false;
    // refine the start among nearby zero crossings
    for (int d = -W; d <= W; d += 2) { const int s1 = bs + d; if (s1 - W <= a || s1 >= be - 64 || !(m[(size_t)s1 - 1] <= 0 && m[(size_t)s1] > 0)) continue; const double sc = score(s1, be); if (sc > best) { best = sc; bs = s1; } }
    ls = bs; le = be; xfSec = (float)std::min(0.1, (be - bs) / 4.0 / s.sr);
    return true;
}

bool DigivertProcessor::exportSfz(int t, const juce::File& f) {
    const InstSpec spec = instSpec(t); if (spec.empty()) return false;
    juce::String o; o << "// Digivert instrument: " << spec.name << "\n";
    if (spec.loopRel) o << "<control>\n// loop_continuous: loops keep going after release\n";
    for (size_t zi = 0; zi < spec.zones.size(); ++zi) {
        const auto& z = spec.zones[zi];
        const int lokey = spec.subtracks ? z.root : (zi == 0 ? 0 : (spec.zones[zi - 1].root + z.root) / 2 + 1);
        const int hikey = spec.subtracks ? z.root : (zi + 1 < spec.zones.size() ? (z.root + spec.zones[zi + 1].root) / 2 : 127);
        for (const auto& Lr : z.layers) {
            const int n = (int)Lr.regs.size();
            for (int ri = 0; ri < n; ++ri) {
                const auto& r = Lr.regs[(size_t)ri];
                const juce::File sf(r.path);
                o << "<region> sample=" << sf.getRelativePathFrom(f.getParentDirectory()).replace("\\", "/") << " lokey=" << lokey << " hikey=" << hikey << " pitch_keycenter=" << r.root
                  << " lovel=" << std::max(1, Lr.lo) << " hivel=" << Lr.hi;
                if (n > 1) o << (Lr.rr == 3 || Lr.rr == 4 ? " lorand=" + juce::String((double)ri / n, 4) + " hirand=" + juce::String((double)(ri + 1) / n, 4) : " seq_length=" + juce::String(n) + " seq_position=" + juce::String(ri + 1));
                if (r.st > 0) o << " offset=" << (juce::int64)r.st; if (r.en > 0) o << " end=" << (juce::int64)r.en;
                if (r.loop) o << " loop_mode=" << (spec.loopRel ? "loop_continuous" : "loop_sustain") << " loop_start=" << (juce::int64)r.ls << " loop_end=" << (juce::int64)r.le << " loop_crossfade=" << r.xf;
                if (std::fabs(r.gainDb) > 1e-3f) o << " volume=" << r.gainDb;
                if (std::fabs(r.tune) > 1e-3f) { const int tr = (int)std::trunc(r.tune); o << " transpose=" << tr << " tune=" << (int)std::lround((r.tune - tr) * 100); }
                o << "\n";
            }
        }
    }
    return f.replaceWithText(o);
}

// ---------------- Recorder ----------------
// Complaints this answers: the threshold line not matching what triggers recording (here the meter and the trigger read
// the same samples), auto-normalize you can't switch off (NORMALIZE is a choice, off by default), no zoom after recording
// (the trim view zooms any time), and the recording not landing on a track (it goes straight to the selected track).
juce::String DigivertProcessor::recSourceName(int src) {
    static const char* n[5] = {"IN L+R (stereo)", "IN L (mono)", "IN R (mono)", "IN L+R (mono sum)", "MAIN (the mix)"};
    if (src >= 0 && src < 5) return n[src];
    if (src >= 5 && src < 13) return "TRACK " + juce::String(src - 4);
    if (src >= 13 && src < 17) return "BUS " + juce::String(src - 12);
    return "?";
}
bool DigivertProcessor::recArm() {
    const int st = recState.load(); if (st == RS_ARMED || st == RS_REC) return false;
    if (rec.src <= 3 && !hasSamplerInput()) { asStatus = "No input: turn on Digivert's audio input first (see the Auto Sampler steps)."; return false; }
    const double sr = recSampleRate();
    double bpm = 120; if (auto* ph = getPlayHead()) if (auto pos = ph->getPosition()) if (auto b = pos->getBpm()) bpm = *b;
    const double secs = rec.lenSteps > 0 ? rec.lenSteps * 60.0 / bpm / 4.0 : 366.0;   // MAX = 6 min 6 s, like the Tonverk recorder
    recCapS = (juce::int64)(secs * sr) + 1;
    recL.assign((size_t)recCapS, 0.0f); recR.assign((size_t)recCapS, 0.0f); recLen = 0; recProgress.store(0);
    recState.store(rec.start == 0 ? RS_REC : RS_ARMED);
    return true;
}
void DigivertProcessor::recStop() { const int st = recState.load(); if (st == RS_REC) recState.store(RS_DONE); else if (st == RS_ARMED) recState.store(RS_IDLE); }
void DigivertProcessor::recDiscard() { recState.store(RS_IDLE); recL.clear(); recR.clear(); recLen = 0; }

bool DigivertProcessor::recSave(int t, int dest, int sub, int a, int b) {
    if (recState.load() != RS_DONE || recLen < 16) return false;
    a = juce::jlimit(0, (int)recLen - 2, a); b = juce::jlimit(a + 1, (int)recLen, b <= 0 ? (int)recLen : b);
    const int n = b - a; const bool mono = recIsMono();
    juce::AudioBuffer<float> buf(mono ? 1 : 2, n);
    for (int i = 0; i < n; ++i) { buf.setSample(0, i, recL[(size_t)(a + i)]); if (!mono) buf.setSample(1, i, recR[(size_t)(a + i)]); }
    if (rec.normalize) { const float pk = buf.getMagnitude(0, n); if (pk > 1e-5f) buf.applyGain(0.891f / pk); }   // to -1 dBFS
    const int fade = std::min(n / 8, (int)(0.002 * recSampleRate())); for (int i = 0; i < fade; ++i) { const float g = (float)i / (float)fade; for (int c = 0; c < buf.getNumChannels(); ++c) { buf.setSample(c, i, buf.getSample(c, i) * g); buf.setSample(c, n - 1 - i, buf.getSample(c, n - 1 - i) * g); } }
    auto dir = juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile("Digivert").getChildFile("Recordings"); dir.createDirectory();
    juce::String base = juce::File::createLegalFileName(rec.name.trim().isEmpty() ? juce::String("Rec") : rec.name.trim()).replaceCharacters("&#'", "___");
    auto f = dir.getChildFile(base + ".wav"); int k = 2; while (f.exists()) f = dir.getChildFile(base + " " + juce::String(k++) + ".wav");
    {   std::unique_ptr<juce::OutputStream> os = std::make_unique<juce::FileOutputStream>(f); juce::WavAudioFormat wav;
        auto w = wav.createWriterFor(os, juce::AudioFormatWriterOptions{}.withSampleRate(recSampleRate()).withNumChannels(buf.getNumChannels()).withBitsPerSample(24));
        if (!w || !w->writeFromAudioSampleBuffer(buf, 0, n)) return false; }
    bool ok = false;
    if (dest == RD_SUBTRACK && t >= 0 && t < 8) { if (engine.machineOf(t) != M_SUB) newEmptyKit(t); ok = setSubtrackSample(t, sub, f); }
    else if (dest == RD_WAVETABLE && t >= 0 && t < 8) {
        const juce::String key = "gen:" + f.getFullPathName(); auto w = readWavetable(key); int slot = 0;
        if (w) { const juce::ScopedLock l(stateLock); for (int s = NUM_FACTORY_WT + 1; s < WTPOOL; ++s) if (wtPaths[s].isEmpty()) { slot = s; break; } if (slot) setWt(slot, key, w, f.getFileNameWithoutExtension()); }
        if (slot) { engine.base[t][WT1].store((float)slot); const int m = engine.machineOf(t); if (m != M_WAVEFINDER && m != M_WAVESWARMER) engine.base[t][MACH].store((float)M_WAVEFINDER); ok = true; }
    }
    else if (dest == RD_POOL) { auto sp = readSample(f.getFullPathName()); const juce::ScopedLock l(stateLock); const int slot = freeSlot(); if (sp && slot) { setPool(slot, f.getFullPathName(), sp, f.getFileNameWithoutExtension()); ok = true; } }
    else if (t >= 0 && t < 8) { const int m = engine.machineOf(t); if (m == M_MULTI || m == M_SUB || isWtMachine(m)) engine.base[t][MACH].store((float)M_SINGLE); ok = loadSample(t, f) > 0; }
    if (ok) { asStatus = "Saved " + f.getFileName() + " (Documents/Digivert/Recordings)."; recDiscard(); noteUserActivity(); }
    return ok;
}

// ---------------- tracks: copy / paste / swap ----------------
void DigivertProcessor::copyTrack(int t) {
    if (t < 0 || t >= NUM_TRACKS) return;
    auto c = std::make_unique<TrackClip>(); c->kind = kindOf(t);
    for (int p = 0; p < NUM_P; ++p) c->base[p] = engine.base[t][p].load();
    {   const juce::SpinLock::ScopedLockType l(patLock); c->seq = uiPat.t[t];
        if (t < 8) { for (int s = 0; s < NUM_SUB; ++s) { for (int p = 0; p < NUM_P; ++p) c->sub[s][p] = engine.subBase[t][s][p].load(); std::memcpy(c->subs[s], uiPat.sub[t][s], sizeof(c->subs[s])); } c->slices = uiPat.slices[t]; } }
    if (t < 8) { const juce::ScopedLock l(stateLock); c->inst = insts[t]; c->hasInst = true; c->preset = trackPresetName[t]; }
    trackClip = std::move(c);
}
bool DigivertProcessor::pasteTrack(int t) {
    if (!trackClip || t < 0 || t >= NUM_TRACKS || trackClip->kind != kindOf(t)) return false;
    const auto& c = *trackClip;
    for (int p = 0; p < NUM_P; ++p) if (p != LEVEL) engine.base[t][p].store(c.base[p]);
    {   const juce::SpinLock::ScopedLockType l(patLock); uiPat.t[t] = c.seq;
        if (t < 8) { for (int s = 0; s < NUM_SUB; ++s) { for (int p = 0; p < NUM_P; ++p) engine.subBase[t][s][p].store(c.sub[s][p]); std::memcpy(uiPat.sub[t][s], c.subs[s], sizeof(c.subs[s])); } uiPat.slices[t] = c.slices; }
        patDirty = true; activeDirty = true; }
    if (t < 8 && c.hasInst) { if (c.inst.empty()) { const juce::ScopedLock l(stateLock); engine.setInstrument(t, nullptr); insts[t] = InstSpec(); } else editInstrument(t, c.inst); trackPresetName[t] = c.preset; }
    noteUserActivity();
    return true;
}
// Swaps two tracks of the same kind everywhere: every pattern's sound and sequence, mutes, levels and the instrument
// (instruments belong to the track, not the pattern, so swapping in one pattern only would mix them up).
bool DigivertProcessor::swapTracks(int a, int b) {
    if (a == b || a < 0 || b < 0 || a >= NUM_TRACKS || b >= NUM_TRACKS || kindOf(a) != kindOf(b)) return false;
    const juce::ScopedLock l(stateLock);
    syncFromAudio();
    auto swapPat = [&](Pattern& p) {
        std::swap(p.t[a], p.t[b]);
        if (a < 8) { for (int s = 0; s < NUM_SUB; ++s) for (int k = 0; k < MAX_STEPS; ++k) std::swap(p.sub[a][s][k], p.sub[b][s][k]); std::swap(p.slices[a], p.slices[b]); }
        auto bit = [](uint16_t m, int x) { return (m >> x) & 1; };
        const uint16_t m = p.hdr.mute; const int ba = bit(m, a), bb = bit(m, b);
        p.hdr.mute = (uint16_t)((m & ~((1u << a) | (1u << b))) | (ba << b) | (bb << a)); };
    auto swapKit = [&](KitData& k) { for (int p = 0; p < NUM_P; ++p) std::swap(k.base[a][p], k.base[b][p]); if (a < 8) for (int s = 0; s < NUM_SUB; ++s) for (int p = 0; p < NUM_P; ++p) std::swap(k.sub[a][s][p], k.sub[b][s][p]); };
    for (int sl = 0; sl < NUM_SLOTS; ++sl) {
        if (sl == uiSlot || !engine.slotOwn[sl]) continue;
        auto cp = std::make_shared<PatSlot>(*engine.slotOwn[sl]);
        unpackPattern(*cp, *tmpPat, *engine.blank); swapPat(*tmpPat); swapKit(cp->kit); packPattern(*tmpPat, *cp);
        engine.setSlot(sl, cp);
    }
    readLiveKit(*tmpKit); swapKit(*tmpKit); writeLiveKit(*tmpKit);
    {   const juce::SpinLock::ScopedLockType pl(patLock); swapPat(uiPat); patDirty = true; activeDirty = true; }
    {   const int g = engine.globalMute.load(); const int ba = (g >> a) & 1, bb = (g >> b) & 1; engine.globalMute.store((g & ~((1 << a) | (1 << b))) | (ba << b) | (bb << a)); }
    if (auto* la = apvts.getParameter("lev" + juce::String(a + 1))) if (auto* lb = apvts.getParameter("lev" + juce::String(b + 1))) { const float va = la->getValue(); la->setValueNotifyingHost(lb->getValue()); lb->setValueNotifyingHost(va); }
    if (a < 8) { std::swap(insts[a], insts[b]); std::swap(trackPresetName[a], trackPresetName[b]);
        auto ia = engine.instOwn[a], ib = engine.instOwn[b]; engine.setInstrument(a, ib); engine.setInstrument(b, ia); }
    engine.setSlot(uiSlot, liveSlot());
    noteUserActivity();
    return true;
}
