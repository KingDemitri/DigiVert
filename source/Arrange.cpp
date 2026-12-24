// Digivert stage 5: pattern banks, chains and songs, mutes, track presets, Auto Sampler (processor side, message thread).
#include "PluginProcessor.h"
#include "Kit.h"

using namespace dv;

static int pIndex(const juce::String& id) { for (int p = 0; p < NUM_P; ++p) if (id == kParams[p].id) return p; return -1; }

// ---------------- live kit <-> slots ----------------
void DigivertProcessor::readLiveKit(KitData& k) const {
    for (int t = 0; t < NUM_TRACKS; ++t) for (int p = 0; p < NUM_P; ++p) k.base[t][p] = p == LEVEL ? Engine::defVal(t, p) : engine.base[t][p].load(std::memory_order_relaxed);
    for (int t = 0; t < 8; ++t) for (int s = 0; s < NUM_SUB; ++s) for (int p = 0; p < NUM_P; ++p) k.sub[t][s][p] = engine.subBase[t][s][p].load(std::memory_order_relaxed);
}
void DigivertProcessor::writeLiveKit(const KitData& k) {
    for (int t = 0; t < NUM_TRACKS; ++t) for (int p = 0; p < NUM_P; ++p) if (p != LEVEL) engine.base[t][p].store(k.base[t][p]);
    for (int t = 0; t < 8; ++t) for (int s = 0; s < NUM_SUB; ++s) for (int p = 0; p < NUM_P; ++p) engine.subBase[t][s][p].store(k.sub[t][s][p]);
    std::memcpy(liveKit.get(), &k, sizeof(KitData));
}
std::shared_ptr<const PatSlot> DigivertProcessor::makeSlot(const KitData& k, const Pattern& p) const {
    auto sp = std::make_shared<PatSlot>(); std::memcpy(&sp->kit, &k, sizeof(KitData)); packPattern(p, *sp); return sp;
}
std::shared_ptr<const PatSlot> DigivertProcessor::liveSlot() {
    readLiveKit(*tmpKit);
    const juce::SpinLock::ScopedLockType l(patLock);
    return makeSlot(*tmpKit, uiPat);
}
// put a slot's kit and sequence into the live (active) pattern
void DigivertProcessor::applySlotLive(const PatSlot* ps, bool keepKitIfNull) {
    if (ps) writeLiveKit(ps->kit);
    else if (!keepKitIfNull) { defaultKit(*tmpKit); writeLiveKit(*tmpKit); }
    {   const juce::SpinLock::ScopedLockType l(patLock);
        if (ps) unpackPattern(*ps, uiPat, *engine.blank); else clearSequence(uiPat, *engine.blank);
        patDirty = true; activeDirty = true; }
    readLiveKit(*liveKit);
}

// Called from the timer (and before saving): follow pattern changes the audio thread made, and keep the active slot up to date.
void DigivertProcessor::syncFromAudio() {
    if (engine.forceSlot.load() >= 0) return;
    const uint32_t c1 = engine.switchCount.load(std::memory_order_acquire); if (c1 & 1u) return;
    const int ps = engine.playingSlot.load();
    if (ps != uiSlot && ps >= 0 && ps < NUM_SLOTS) {
        // keep what was edited in the old pattern (its kit as of the last tick), then show the new one
        { const juce::SpinLock::ScopedLockType l(patLock); engine.setSlot(uiSlot, makeSlot(*liveKit, uiPat)); }
        const auto sp = engine.slotOwn[ps];
        {   const juce::SpinLock::ScopedLockType l(patLock);
            if (sp) unpackPattern(*sp, uiPat, *engine.blank); else clearSequence(uiPat, *engine.blank);
            uiSlot = ps; uiSlotA.store(ps); patDirty = false; }
        readLiveKit(*liveKit);
        if (!sp) { const juce::SpinLock::ScopedLockType l(patLock); engine.setSlot(ps, makeSlot(*liveKit, uiPat)); }   // an empty pattern keeps the kit you came from
        activeDirty = false;
        return;
    }
    readLiveKit(*tmpKit);
    if (engine.switchCount.load(std::memory_order_acquire) != c1) return;
    std::swap(liveKit, tmpKit);
    const auto cur = engine.slotOwn[uiSlot];
    if (activeDirty || !cur || std::memcmp(&cur->kit, liveKit.get(), sizeof(KitData)) != 0) {
        const juce::SpinLock::ScopedLockType l(patLock); engine.setSlot(uiSlot, makeSlot(*liveKit, uiPat)); activeDirty = false;
    }
}

// ---------------- pattern operations ----------------
void DigivertProcessor::selectPattern(int s) {
    if (s < 0 || s >= NUM_SLOTS) return;
    const juce::ScopedLock l(stateLock);
    if (uiMode != MODE_PATTERN) setMode(MODE_PATTERN);
    if (s == uiSlot && engine.cue.load() < 0) return;
    engine.cue.store(s);
    noteUserActivity();
}
void DigivertProcessor::copyPattern(int s) {
    const juce::ScopedLock l(stateLock);
    clipboard = s == uiSlot ? liveSlot() : engine.slotOwn[s];
}
void DigivertProcessor::pastePattern(int d) {
    const juce::ScopedLock l(stateLock);
    if (!clipboard || d < 0 || d >= NUM_SLOTS) return;
    if (d == uiSlot) applySlotLive(clipboard.get(), false);
    engine.setSlot(d, clipboard);
    noteUserActivity();
}
void DigivertProcessor::clearPattern(int d, bool wholeKit) {
    const juce::ScopedLock l(stateLock);
    if (d < 0 || d >= NUM_SLOTS) return;
    if (d == uiSlot) { applySlotLive(nullptr, !wholeKit); engine.setSlot(d, liveSlot()); }
    else if (wholeKit) engine.setSlot(d, nullptr);
    else if (auto sp = engine.slotOwn[d]) { auto c = std::make_shared<PatSlot>(*sp); c->keys.clear(); c->steps.clear(); engine.setSlot(d, c); }
    noteUserActivity();
}
void DigivertProcessor::memorizePattern() { const juce::ScopedLock l(stateLock); memo[uiSlot] = liveSlot(); }
void DigivertProcessor::recallPattern() {
    const juce::ScopedLock l(stateLock);
    if (auto m = memo[uiSlot]) { applySlotLive(m.get(), true); engine.setSlot(uiSlot, m); noteUserActivity(); }
}

// Tonverk: hold a page key + NO recalls that page's settings from the snapshot
void DigivertProcessor::recallPage(int t, int page) {
    const juce::ScopedLock l(stateLock);
    const auto m = memo[uiSlot]; if (!m || t < 0 || t >= NUM_TRACKS) return;
    for (int p = 0; p < NUM_P; ++p) {
        if (kParams[p].page != page || p == LEVEL) continue;
        engine.base[t][p].store(m->kit.base[t][p]);
        if (t < 8) for (int sb = 0; sb < NUM_SUB; ++sb) engine.subBase[t][sb][p].store(m->kit.sub[t][sb][p]);
    }
    noteUserActivity();
}

juce::String DigivertProcessor::asEstimate() const {
    int n = 0; for (int k = juce::jlimit(0, 127, as.lo); k <= juce::jlimit(0, 127, as.hi); k += juce::jlimit(1, 24, as.every)) ++n;
    n *= juce::jlimit(1, 8, as.vels);
    const double per = as.lenSec + as.relSec + as.latMs / 1000.0 + 0.1, secs = n * per;
    const double mb = n * (as.lenSec + as.relSec) * (getSampleRate() > 0 ? getSampleRate() : 48000.0) * 2 * 3 / 1048576.0;
    const int si = (int)std::ceil(secs);
    return juce::String(n) + " notes, about " + (si >= 60 ? juce::String(si / 60) + " min " : juce::String()) + juce::String(si % 60) + " s, " + juce::String(mb, mb < 10 ? 1 : 0) + " MB";
}

// ---------------- chain / song ----------------
void DigivertProcessor::setMode(int m) {
    uiMode = juce::jlimit(0, 2, m);
    if (uiMode != MODE_PATTERN) engine.cue.store(-1);
    pushPlaylist();
    engine.seqMode.store(uiMode == MODE_PATTERN ? 0 : 1);
}
void DigivertProcessor::pushPlaylist() {
    PlayList& pl = uiPlay;
    pl.n = 0; pl.loop = true;
    if (uiMode == MODE_CHAIN) { for (int v : chain) if (pl.n < MAX_ROWS) { SongRow r; r.pat = (uint8_t)v; pl.rows[pl.n++] = r; } }
    else if (uiMode == MODE_SONG) { const auto& sg = songs[curSong]; pl.loop = sg.loop; for (const auto& r : sg.rows) if (pl.n < MAX_ROWS) pl.rows[pl.n++] = r; }
    const juce::SpinLock::ScopedLockType l(patLock); playDirty = true;
}
void DigivertProcessor::songFromChain() {
    const juce::ScopedLock l(stateLock);
    auto& sg = songs[curSong]; sg.rows.clear();
    for (int v : chain) { SongRow r; r.pat = (uint8_t)v; sg.rows.push_back(r); }
    songChanged();
}
int DigivertProcessor::rowSteps(const SongRow& r) const {
    if (r.len) return r.len;
    if (r.pat == uiSlot) return patternChangeSteps(uiPat);
    const juce::ScopedLock l(stateLock);
    return engine.slotOwn[r.pat] ? engine.slotOwn[r.pat]->changeSteps : 16;
}

// ---------------- mutes ----------------
void DigivertProcessor::toggleMute(int t) {
    if (t < 0 || t >= NUM_TRACKS) return;
    if (muteMode == 0) { engine.globalMute.fetch_xor(1 << t); tellHost(muteParam[t]); }
    else { uiPat.hdr.mute = (uint16_t)(uiPat.hdr.mute ^ (1 << t)); patternChanged(); }
    noteUserActivity();
}
bool DigivertProcessor::isMuted(int t) const {
    int m = engine.globalMute.load() | uiPat.hdr.mute;
    if (uiMode == MODE_SONG) { const int r = engine.songRow.load(); const auto& sg = songs[curSong];
        if (r >= 0 && r < (int)sg.rows.size() && sg.rows[(size_t)r].muteSet) m = engine.globalMute.load() | sg.rows[(size_t)r].mute; }
    return (m >> t) & 1;
}

// ---------------- track presets ----------------
juce::File DigivertProcessor::presetRoot() { return juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile("Digivert").getChildFile("Presets"); }

// Factory sounds built from the built-in kit and wavetables. Values are in the knobs' own units.
struct FactoryDef { const char* cat; const char* name; const char* params; const char* sample; };
static const FactoryDef kFactory[] = {
    {"DRUMS", "Kick Deep",      "tune=-2;adec=78;emode=0;ahld=0;over=12;poly=1;vol=75", "kit:0"},
    {"DRUMS", "Kick Punch",     "tune=1;adec=68;emode=0;ahld=0;over=55;base=8;poly=1;vol=112", "kit:0"},
    {"DRUMS", "Snare Crack",    "tune=2;adec=68;emode=0;ahld=0;over=20;base=20;snd3=18;vol=105", "kit:1"},
    {"DRUMS", "Clap Room",      "adec=74;emode=0;ahld=0;snd3=40;pan=0;vol=127;slev=127", "kit:4"},
    {"DRUMS", "Hat Tight",      "adec=52;emode=0;ahld=0;tune=3;vol=127;slev=127", "kit:2"},
    {"DRUMS", "Hat Open",       "adec=86;emode=0;ahld=0;vol=124", "kit:3"},
    {"DRUMS", "Perc Rim",       "adec=62;emode=0;ahld=0;tune=-5;snd2=22;vol=116", "kit:6"},
    {"DRUMS", "Tom Low",        "tune=-5;adec=80;emode=0;ahld=0;snd3=16;vol=72", "kit:5"},
    {"BASS",  "Sub Sine",       "mach=10;wt1=1;o1ps=0;o2lv=0;poly=1;pmode=2;aatk=0;adec=80;asus=110;arel=22;note=36;over=10;vol=77", ""},
    {"BASS",  "Supersaw Sub",   "mach=11;wt1=1;o1ps=64;wmix=70;wdtn=50;moct=-1;poly=1;pmode=3;port=1;ptim=20;freq=70;reso=18;fenv=20;fdec=50;fsus=60;asus=127;arel=20;note=36;vol=80", ""},
    {"BASS",  "Reese",          "mach=10;wt1=1;o1ps=64;wt2=1;o2ps=64;o2lv=100;o2dt=0;udtn=30;uni=2;poly=1;pmode=3;freq=62;reso=20;over=30;asus=127;arel=24;note=36;l1dst=19;l1dep=10;l1spd=8;l1mul=3;vol=75", ""},
    {"BASS",  "Grit Growl",     "mach=10;wt1=8;o1ps=40;o1an=6;o1ap=30;o1sp=40;poly=1;pmode=2;freq=80;reso=30;over=40;asus=127;arel=18;note=36;vol=82", ""},
    {"LEAD",  "Trance Lead",    "mach=11;wt1=1;o1ps=64;wmix=100;wdtn=70;poly=4;freq=100;reso=10;fenv=16;fdec=56;fsus=90;asus=127;arel=40;snd2=30;snd3=34;note=72;vol=75", ""},
    {"LEAD",  "Square Pluck",   "mach=10;wt1=1;o1ps=95;o2lv=0;poly=6;freq=72;reso=24;fenv=40;fdec=70;fsus=0;adec=80;asus=0;arel=40;snd2=26;note=72;vol=111", ""},
    {"KEYS",  "Organ",          "mach=10;wt1=7;o1ps=60;o2lv=0;poly=8;aatk=2;asus=127;arel=30;snd1=30;snd3=20;note=60;vol=127;slev=104", ""},
    {"KEYS",  "Vowel Keys",     "mach=10;wt1=3;o1ps=30;o1an=6;o1ap=24;o1sp=50;poly=8;freq=96;aatk=2;adec=70;asus=60;arel=50;snd3=36;note=60;vol=127;slev=118", ""},
    {"PAD",   "Wide Pad",       "mach=11;wt1=1;o1ps=64;wmix=110;wdtn=60;phas=60;poly=8;uni=2;uspr=120;freq=76;reso=6;aatk=70;adec=90;asus=110;arel=80;snd1=30;snd3=60;note=60;vol=78", ""},
    {"PAD",   "Harmonic Drift", "mach=10;wt1=2;o1ps=40;o1an=6;o1ap=40;o1sp=24;wt2=6;o2lv=70;o2dt=12;poly=8;aatk=60;asus=120;arel=90;snd3=56;note=60;vol=100", ""},
    {"ARP",   "Trance Arp",     "mach=11;wt1=1;o1ps=64;wmix=80;wdtn=50;poly=6;freq=84;reso=20;fenv=30;fdec=66;fsus=10;adec=72;asus=0;arel=40;snd2=34;snd3=24;note=60;arpm=2;aspd=3;arng=2;anln=6;vol=87", ""},
    {"ARP",   "Acid Cycle",     "mach=10;wt1=1;o1ps=64;o2lv=0;poly=1;pmode=2;freq=54;reso=96;fenv=40;fdec=60;fsus=0;over=40;asus=127;arel=16;note=48;arpm=4;aspd=3;arng=2;anln=5;ao4=12;ao8=7;amsk=34;vol=67", ""},
    {"ARP",   "Glass Random",   "mach=10;wt1=4;o1ps=40;o2lv=0;poly=6;fenv=20;fdec=62;adec=68;asus=0;arel=50;snd2=40;snd3=40;note=72;arpm=5;aspd=1;arng=3;anln=4;vol=127;slev=127;o1lv=127", ""},
};
const std::vector<DigivertProcessor::FactoryPreset>& DigivertProcessor::factoryPresets() {
    static const std::vector<FactoryPreset> v = [] { std::vector<FactoryPreset> r; for (const auto& f : kFactory) r.push_back({f.cat, f.name}); return r; }();
    return v;
}
juce::String DigivertProcessor::presetXml(int t) {
    juce::XmlElement x("DVPRESET"); x.setAttribute("version", 1); x.setAttribute("name", trackPresetName[t]);
    juce::String s;
    for (int p = 0; p < NUM_P; ++p) { if (p == LEVEL || p == SLOT || p == WT1 || p == WT2) continue; const float v = engine.base[t][p].load(); if (std::fabs(v - kParams[p].def) > 1e-6f) s << kParams[p].id << '=' << v << ';'; }
    x.setAttribute("params", s);
    if (engine.machineOf(t) == M_SUB) for (int sb = 0; sb < NUM_SUB; ++sb) { juce::String ss;
        for (int p = 0; p < NUM_P; ++p) { if (!perSub(p)) continue; const float v = engine.subBase[t][sb][p].load(); if (std::fabs(v - kParams[p].def) > 1e-6f) ss << kParams[p].id << '=' << v << ';'; }
        if (ss.isNotEmpty()) x.setAttribute("s" + juce::String(sb), ss); }
    const juce::ScopedLock l(stateLock);
    const int slot = juce::jlimit(0, POOL - 1, (int)std::lround(engine.base[t][SLOT].load()));
    if (slot > 0) x.setAttribute("sample", poolPaths[slot]);
    for (int o = 0; o < 2; ++o) { const int w = juce::jlimit(0, WTPOOL - 1, (int)std::lround(engine.base[t][o ? WT2 : WT1].load())); x.setAttribute(o ? "wt2" : "wt1", w > 0 ? wtPaths[w] : juce::String()); }
    if (!insts[t].empty()) writeInstXml(x, t, insts[t]);
    return x.toString();
}

bool DigivertProcessor::applyPresetXml(int t, const juce::XmlElement& x) {
    if (t < 0 || t >= 8 || !x.hasTagName("DVPRESET")) return false;
    for (int p = 0; p < NUM_P; ++p) if (p != LEVEL && p != SLOT && p != WT1 && p != WT2) engine.base[t][p].store(kParams[p].def);
    for (auto& kv : juce::StringArray::fromTokens(x.getStringAttribute("params"), ";", "")) {
        const int p = pIndex(kv.upToFirstOccurrenceOf("=", false, false)); if (p >= 0 && p != LEVEL) engine.base[t][p].store(juce::jlimit(kParams[p].lo, kParams[p].hi, kv.fromFirstOccurrenceOf("=", false, false).getFloatValue())); }
    for (int sb = 0; sb < NUM_SUB; ++sb) {
        for (int p = 0; p < NUM_P; ++p) engine.subBase[t][sb][p].store(kParams[p].def);
        for (auto& kv : juce::StringArray::fromTokens(x.getStringAttribute("s" + juce::String(sb)), ";", "")) {
            const int p = pIndex(kv.upToFirstOccurrenceOf("=", false, false)); if (p >= 0) engine.subBase[t][sb][p].store(juce::jlimit(kParams[p].lo, kParams[p].hi, kv.fromFirstOccurrenceOf("=", false, false).getFloatValue())); }
    }
    // sample
    const auto path = x.getStringAttribute("sample");
    if (path.startsWith("kit:")) {
        const int k = juce::jlimit(0, 7, path.substring(4).getIntValue()); int slot = 0;
        { const juce::ScopedLock l(stateLock); for (int s = 1; s < POOL; ++s) if (poolPaths[s] == path) { slot = s; break; }
          if (!slot) { slot = freeSlot(); if (slot) setPool(slot, path, makeKitSample(k, engine.sr), kKitNames[k]); } }
        if (slot) engine.base[t][SLOT].store((float)slot);
    } else if (path.isNotEmpty()) loadSample(t, juce::File(path));
    // wavetables
    for (int o = 0; o < 2; ++o) {
        const auto key = x.getStringAttribute(o ? "wt2" : "wt1"); if (key.isEmpty()) continue;
        int slot = 0;
        { const juce::ScopedLock l(stateLock); for (int s = 1; s < WTPOOL; ++s) if (wtPaths[s] == key) { slot = s; break; } }
        if (!slot) { auto w = readWavetable(key); if (w) { const juce::ScopedLock l(stateLock); for (int s = NUM_FACTORY_WT + 1; s < WTPOOL; ++s) if (wtPaths[s].isEmpty()) { slot = s; break; }
                     if (slot) setWt(slot, key, w, juce::File(key.startsWith("gen:") ? key.substring(4) : key).getFileNameWithoutExtension()); } }
        if (slot) engine.base[t][o ? WT2 : WT1].store((float)slot);
    }
    if (auto* ie = x.getChildByName("INST")) { auto spec = readInstXml(*ie); if (buildInstrument(t, spec)) { const juce::ScopedLock l(stateLock); insts[t] = spec; } }
    trackPresetName[t] = x.getStringAttribute("name");
    noteUserActivity();
    return true;
}

void DigivertProcessor::loadFactoryPreset(int t, int idx) {
    if (idx < 0 || idx >= (int)std::size(kFactory) || t < 0 || t >= 8) return;
    const auto& f = kFactory[idx];
    juce::XmlElement x("DVPRESET"); x.setAttribute("name", juce::String(f.cat) + " / " + f.name); x.setAttribute("params", f.params);
    x.setAttribute("sample", f.sample);
    juce::String pv = f.params;
    if (pv.contains("mach=10") || pv.contains("mach=11")) {   // wavetable machines: name the built-in tables by key
        for (int o = 0; o < 2; ++o) { const juce::String id = o ? "wt2=" : "wt1="; const int at = pv.indexOf(id);
            const int k = at >= 0 ? pv.substring(at + 4).getIntValue() : (o ? 2 : 1);
            x.setAttribute(o ? "wt2" : "wt1", "fac:" + juce::String(juce::jlimit(1, NUM_FACTORY_WT, k) - 1)); }
    }
    applyPresetXml(t, x);
}
bool DigivertProcessor::savePreset(int t, const juce::File& f) {
    if (t < 0 || t >= 8) return false;
    trackPresetName[t] = f.getParentDirectory().getFileName() + " / " + f.getFileNameWithoutExtension();
    f.getParentDirectory().createDirectory();
    return f.replaceWithText(presetXml(t));
}
bool DigivertProcessor::loadPreset(int t, const juce::File& f) {
    auto x = juce::parseXML(f); if (!x) return false;
    x->setAttribute("name", f.getParentDirectory().getFileName() + " / " + f.getFileNameWithoutExtension());
    return applyPresetXml(t, *x);
}

// ---------------- Auto Sampler ----------------
bool DigivertProcessor::hasSamplerInput() const { return getBusCount(true) > 0 && getBus(true, 0) != nullptr && getBus(true, 0)->isEnabled(); }

bool DigivertProcessor::asStart(bool test, int track) {
    const int st = asState.load(); if (st == AS_TEST || st == AS_RUN) return false;
    if (!hasSamplerInput()) { asStatus = "No input: route the instrument's audio into Digivert first (see ? on START)."; return false; }
    const double sr = getSampleRate() > 0 ? getSampleRate() : 48000.0;
    asTakes.clear();
    juce::int64 pos = (juce::int64)(0.1 * sr);
    const juce::int64 on = (juce::int64)(juce::jlimit(0.05f, 20.0f, as.lenSec) * sr);
    if (test) { asTakes.push_back({60, 100, pos, on, on + (juce::int64)(5.0 * sr)}); pos += asTakes.back().total; }
    else {
        const juce::int64 tail = (juce::int64)((juce::jlimit(0.0f, 20.0f, as.relSec) + as.latMs / 1000.0f + 0.1f) * sr);
        for (int n = juce::jlimit(0, 127, as.lo); n <= juce::jlimit(0, 127, as.hi); n += juce::jlimit(1, 24, as.every))
            for (int v = 0; v < juce::jlimit(1, 8, as.vels); ++v) {
                const int vel = juce::jlimit(1, 127, (int)std::lround(127.0 * (v + 1) / juce::jlimit(1, 8, as.vels)));
                asTakes.push_back({n, vel, pos, on, on + tail}); pos += on + tail; }
    }
    if (asTakes.empty()) { asStatus = "Nothing to sample: check START, END and EVERY."; return false; }
    if (pos > (juce::int64)(sr * 600.0)) { asStatus = "Too long (over 10 minutes): sample fewer notes or velocity layers, or shorten LENGTH."; return false; }
    asRecL.assign((size_t)pos, 0.0f); asRecR.assign((size_t)pos, 0.0f);
    asLen = pos; asPos = 0; asNextOn = asNextOff = 0; asTrack = juce::jlimit(0, 7, track); asTest = test;
    asStatus = test ? "Playing a test note (C4)..." : "Sampling " + juce::String((int)asTakes.size()) + " notes...";
    asProgress.store(0); asState.store(test ? AS_TEST : AS_RUN);
    return true;
}
void DigivertProcessor::asCancel() { if (asState.load() == AS_TEST || asState.load() == AS_RUN) { asState.store(AS_IDLE); asStatus = "Cancelled."; } }

void DigivertProcessor::asFinish() {
    const double sr = getSampleRate() > 0 ? getSampleRate() : 48000.0;
    const int n = (int)asRecL.size();
    auto amp = [&](juce::int64 i) { return std::max(std::fabs(asRecL[(size_t)i]), std::fabs(asRecR[(size_t)i])); };
    if (asTest) {
        const auto& tk = asTakes[0];
        juce::int64 first = -1; for (juce::int64 i = tk.start; i < n; ++i) if (amp(i) > 0.00316f) { first = i; break; }   // -50 dBFS
        if (first < 0) { asStatus = "Heard nothing back. Check that the instrument gets Digivert's MIDI and that its audio comes into Digivert."; asState.store(AS_IDLE); return; }
        const juce::int64 lat = first - tk.start, off = tk.start + tk.on + lat;
        juce::int64 last = off; for (juce::int64 i = off; i < n; ++i) if (amp(i) > 0.001f) last = i;                          // -60 dBFS
        as.latMs = (float)(lat * 1000.0 / sr); as.relSec = (float)juce::jlimit(0.0, 10.0, (double)(last - off) / sr + 0.05);
        asStatus = "Test done: latency " + juce::String(as.latMs, 1) + " ms, release " + juce::String(as.relSec, 2) + " s. Now press START.";
        asState.store(AS_IDLE); return;
    }
    // cut each take, write WAVs and an SFZ, and load it on the track as a Multi Player instrument
    auto root = juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile("Digivert").getChildFile("Auto Sampler");
    juce::String base = juce::File::createLegalFileName(as.name.trim().isEmpty() ? juce::String("Sampled") : as.name.trim()).replaceCharacters("&#'", "___");
    auto dir = root.getChildFile(base); int k = 2; while (dir.exists()) dir = root.getChildFile(base + " " + juce::String(k++));
    dir.createDirectory();
    const juce::int64 lat = (juce::int64)(as.latMs / 1000.0 * sr), rel = (juce::int64)(as.relSec * sr);
    juce::String sfz; sfz << "// Digivert Auto Sampler\n";
    std::vector<int> notes; for (const auto& tk : asTakes) if (notes.empty() || notes.back() != tk.note) notes.push_back(tk.note);
    const int vels = juce::jlimit(1, 8, as.vels);
    // Each note is lined up on its own onset (users saw some auto-sampled notes start late or early with one fixed latency),
    // silent notes are reported instead of saved, and NORMALIZE scales every take by the same gain so layers keep their dynamics.
    struct Cut { size_t take; juce::int64 a, len; float peak; };
    std::vector<Cut> cuts; juce::StringArray silent; float maxPk = 0;
    for (size_t ti = 0; ti < asTakes.size(); ++ti) {
        const auto& tk = asTakes[ti];
        const juce::int64 w0 = juce::jlimit<juce::int64>(0, n, tk.start), w1 = juce::jlimit<juce::int64>(0, n, tk.start + tk.on + rel + lat);
        float pk = 0; for (juce::int64 i = w0; i < w1; ++i) pk = std::max(pk, amp(i));
        if (pk < 0.001f) { silent.add(juce::MidiMessage::getMidiNoteName(tk.note, true, true, 4) + " v" + juce::String(tk.vel)); continue; }
        juce::int64 on = -1; const float thr = std::max(0.0005f, pk * 0.0316f);   // -30 dB under the take's peak
        for (juce::int64 i = w0; i < w1; ++i) if (amp(i) >= thr) { on = i; break; }
        juce::int64 a = on >= 0 ? on - (juce::int64)(0.001 * sr) : tk.start + lat;                        // 1 ms before the onset
        if (std::llabs(a - (tk.start + lat)) > (juce::int64)(0.05 * sr)) a = tk.start + lat;          // way off: trust the measured latency
        a = juce::jlimit<juce::int64>(0, n, a);
        cuts.push_back({ti, a, juce::jlimit<juce::int64>(0, n - a, tk.on + rel), pk}); maxPk = std::max(maxPk, pk);
    }
    const float normGain = (as.normalize && maxPk > 1e-4f) ? 0.891f / maxPk : 1.0f;
    int written = 0, looped = 0;
    juce::WavAudioFormat wav;
    for (const auto& c : cuts) {
        const auto& tk = asTakes[c.take]; const juce::int64 a = c.a, len = c.len;
        if (len < 64) continue;
        juce::AudioBuffer<float> b(2, (int)len);
        for (int i = 0; i < (int)len; ++i) { b.setSample(0, i, asRecL[(size_t)(a + i)] * normGain); b.setSample(1, i, asRecR[(size_t)(a + i)] * normGain); }
        const int fade = std::min((int)len / 4, (int)(0.005 * sr)); for (int i = 0; i < fade; ++i) { const float g = (float)i / (float)fade; b.applyGain((int)len - 1 - i, 1, g); }
        const juce::String nm = base + "_" + juce::MidiMessage::getMidiNoteName(tk.note, true, true, 4).replace("#", "s") + "_v" + juce::String(tk.vel) + ".wav";
        auto f = dir.getChildFile(nm);
        {   std::unique_ptr<juce::OutputStream> os = std::make_unique<juce::FileOutputStream>(f);
            if (auto w = wav.createWriterFor(os, juce::AudioFormatWriterOptions{}.withSampleRate(sr).withNumChannels(2).withBitsPerSample(24))) { w->writeFromAudioSampleBuffer(b, 0, (int)len); ++written; } }
        const size_t ni = (size_t)(std::find(notes.begin(), notes.end(), tk.note) - notes.begin());
        const int lokey = ni == 0 ? 0 : tk.note, hikey = ni + 1 < notes.size() ? notes[ni + 1] - 1 : 127;
        const int vi = (int)std::lround((double)tk.vel * vels / 127.0) - 1;
        const int lovel = vi <= 0 ? 1 : (int)std::lround(127.0 * vi / vels) + 1, hivel = (int)std::lround(127.0 * (vi + 1) / vels);
        sfz << "<region> sample=" << nm << " lokey=" << lokey << " hikey=" << hikey << " pitch_keycenter=" << tk.note << " lovel=" << lovel << " hivel=" << hivel;
        if (as.autoLoop) {   // loop inside the held part, so notes can be held longer than they were sampled
            Sample smp; smp.sr = sr; smp.L.assign(b.getReadPointer(0), b.getReadPointer(0) + len); smp.R.assign(b.getReadPointer(1), b.getReadPointer(1) + len);
            double ls = 0, le = 0; float xf = 0;
            if (findLoop(smp, 0.0, (double)std::min<juce::int64>(len - 1, tk.on), ls, le, xf)) { sfz << " loop_mode=loop_sustain loop_start=" << (juce::int64)ls << " loop_end=" << (juce::int64)le << " loop_crossfade=" << juce::String(xf, 4); ++looped; }
        }
        sfz << "\n";
    }
    auto sf = dir.getChildFile(base + ".sfz"); sf.replaceWithText(sfz);
    asRecL.clear(); asRecL.shrink_to_fit(); asRecR.clear(); asRecR.shrink_to_fit();
    engine.base[asTrack][MACH].store((float)M_MULTI);
    const bool ok = written > 0 && loadInstrument(asTrack, sf);
    asStatus = ok ? "Done: " + juce::String(written) + " samples on track " + juce::String(asTrack + 1) + " (Multi Player)" + (as.autoLoop ? ", " + juce::String(looped) + " looped" : juce::String()) + ". Saved in Documents/Digivert/Auto Sampler/" + dir.getFileName()
                  : "Recorded, but could not load the instrument (" + juce::String(written) + " files in " + dir.getFullPathName() + ").";
    lastAutoSamplerWarning = silent.isEmpty() ? juce::String() : "No sound came back for: " + silent.joinIntoString(", ") + ". Check the instrument's range, or raise its level.";
    if (silent.size()) asStatus += "  " + lastAutoSamplerWarning;
    asState.store(AS_IDLE);
    noteUserActivity();
}
