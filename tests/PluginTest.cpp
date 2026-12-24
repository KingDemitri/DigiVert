// Headless test: drives the real processor + editor without a DAW.
#include "../source/PluginProcessor.h"
#include "../source/PluginEditor.h"
#include "../source/ArrangePanel.h"
#include "../source/ToolPanel.h"
#include <cstdio>
#include <thread>
#include <map>
#include <set>
#if JUCE_LINUX
 #include <dlfcn.h>
static void createWindowManagerAtoms() {
    void* x = dlopen("libX11.so.6", RTLD_NOW); if (!x) return;
    using OpenFn = void* (*)(const char*); using InternFn = unsigned long (*)(void*, const char*, int);
    auto open = (OpenFn)dlsym(x, "XOpenDisplay"); auto intern = (InternFn)dlsym(x, "XInternAtom"); if (!open || !intern) return;
    if (void* d = open(nullptr)) for (auto* n : {"WM_PROTOCOLS", "WM_TAKE_FOCUS", "WM_DELETE_WINDOW", "_NET_WM_PING", "WM_CHANGE_STATE", "WM_STATE",
        "_NET_WM_WINDOW_TYPE", "_NET_WM_STATE", "_NET_WM_STATE_HIDDEN", "_NET_WM_STATE_MAXIMIZED_HORZ", "_NET_WM_STATE_MAXIMIZED_VERT",
        "_NET_WM_STATE_FULLSCREEN", "_NET_WM_MOVERESIZE", "_NET_FRAME_EXTENTS", "_NET_WORKAREA", "_MOTIF_WM_HINTS", "_WIN_HINTS"}) intern(d, n, 0);
}
#else
static void createWindowManagerAtoms() {}
#endif

using namespace juce;
static int failures = 0;
#define CHECK(c, msg) do { if (!(c)) { std::printf("FAIL: %s\n", msg); ++failures; } else std::printf("ok: %s\n", msg); } while (0)

struct Head : AudioPlayHead {
    double ppq = 0, bpm = 120; bool playing = true;
    Optional<PositionInfo> getPosition() const override { PositionInfo p; p.setIsPlaying(playing); p.setBpm(bpm); p.setPpqPosition(ppq); return p; }
};

static double render(DigivertProcessor& p, Head& h, double secs, int block, MidiBuffer* first = nullptr, bool* finite = nullptr) {
    const double sr = 48000; AudioBuffer<float> buf(p.getTotalNumOutputChannels(), block); double peak = 0;
    for (int pos = 0; pos < (int)(secs * sr); pos += block) {
        MidiBuffer m; if (first && pos == 0) m = *first;
        buf.clear(); p.processBlock(buf, m); h.ppq += block * h.bpm / 60.0 / sr;
        for (int c = 0; c < buf.getNumChannels(); ++c) for (int i = 0; i < block; ++i) { const float x = buf.getSample(c, i);
            if (!(std::fabs(x) < 100) && finite) *finite = false; peak = std::max(peak, (double)std::fabs(x)); }
    }
    return peak;
}


static File writeSine(const File& dir, const String& name, double freq, double secs = 1.0, double sr = 48000) {
    auto f = dir.getChildFile(name); f.deleteFile();
    AudioBuffer<float> b(1, (int)(sr * secs)); for (int i = 0; i < b.getNumSamples(); ++i) b.setSample(0, i, (float)(0.5 * std::sin(2 * MathConstants<double>::pi * freq * i / sr)));
    std::unique_ptr<OutputStream> os = f.createOutputStream();
    if (auto w = WavAudioFormat().createWriterFor(os, AudioFormatWriterOptions{}.withSampleRate(sr).withNumChannels(1).withBitsPerSample(24))) w->writeFromAudioSampleBuffer(b, 0, b.getNumSamples());
    return f;
}
static double peakFreq(const AudioBuffer<float>& b, double sr, int a, int n) {
    double bestF = 0, bestP = -1;
    for (double f = 60; f < 2000; f += 1) { double re = 0, im = 0; const double w = 2 * MathConstants<double>::pi * f / sr;
        for (int i = a; i < a + n && i < b.getNumSamples(); i += 2) { const double x = b.getSample(0, i); re += x * std::cos(w * i); im += x * std::sin(w * i); }
        if (re * re + im * im > bestP) { bestP = re * re + im * im; bestF = f; } }
    return bestF;
}
static AudioBuffer<float> capture(DigivertProcessor& p, Head& h, double secs, MidiBuffer* first) {
    const int block = 512; AudioBuffer<float> all(1, (int)(secs * 48000)); all.clear(); AudioBuffer<float> buf(p.getTotalNumOutputChannels(), block); int pos = 0;
    while (pos + block <= all.getNumSamples()) { MidiBuffer m; if (first && pos == 0) m = *first; buf.clear(); p.processBlock(buf, m); h.ppq += block * h.bpm / 60.0 / 48000;
        all.copyFrom(0, pos, buf, 0, 0, block); pos += block; }
    return all;
}
// real mouse events through the window's peer, like a user
static void mouse(Component& top, Point<float> pos, ModifierKeys mods) {
    if (auto* peer = top.getPeer()) peer->handleMouseEvent(MouseInputSource::InputSourceType::mouse, pos, mods, MouseInputSource::defaultPressure, 0.0f, Time::getMillisecondCounter());
}
static void click(Component& top, Point<float> pos, bool right = false) {
    mouse(top, pos, {}); mouse(top, pos, right ? ModifierKeys::rightButtonModifier : ModifierKeys::leftButtonModifier); mouse(top, pos, {});
}

// Every knob on every page must be a host parameter that tells the host when it moves (FL Studio's "Last tweaked").
static void testAutomation(Head& head) {
    struct Spy : AudioProcessorListener { std::map<int, int> changed, begun, ended;
        void audioProcessorParameterChanged(AudioProcessor*, int i, float) override { ++changed[i]; }
        void audioProcessorChanged(AudioProcessor*, const ChangeDetails&) override {}
        void audioProcessorParameterChangeGestureBegin(AudioProcessor*, int i) override { ++begun[i]; }
        void audioProcessorParameterChangeGestureEnd(AudioProcessor*, int i) override { ++ended[i]; }
        void clear() { changed.clear(); begun.clear(); ended.clear(); } } spy;
    auto p = std::make_unique<DigivertProcessor>(); p->setPlayHead(&head); p->prepareToPlay(48000, 512);
    std::set<String> names; int dup = 0, bad = 0;
    for (auto* q : p->getParameters()) { if (!names.insert(q->getName(200)).second) { ++dup; std::printf("  same name twice: %s\n", q->getName(200).toRawUTF8()); }
        if (!q->isAutomatable() || q->getText(q->getValue(), 100).isEmpty()) ++bad; }
    std::printf("%d host parameters\n", p->getParameters().size());
    CHECK(dup == 0, "host parameter names are unique"); CHECK(bad == 0, "every host parameter is automatable and has a value text");
    std::unique_ptr<AudioProcessorEditor> edp(p->createEditor()); auto* ed = dynamic_cast<DigivertEditor*>(edp.get()); p->addListener(&spy);
    int visited = 0, missing = 0, silent = 0; std::set<int> subsSeen;
    for (int t = 0; t < dv::NUM_TRACKS; ++t) { ed->selectTrackPublic(t);
        for (int m = 0; m < (t < 8 ? (t == 0 ? (int)dv::M_COUNT : 1) : 1); ++m) { if (t == 0) ed->setMachine(m);
            for (int sel = (ed->subMode() ? -1 : 0); sel <= (ed->subMode() ? 1 : 0); ++sel) { if (ed->subMode()) ed->setSubSel(sel);
                for (int pg = 0; pg < 7; ++pg) for (int sb = 0; sb < 5; ++sb) for (int src = 0; src < 6; ++src) { ed->ctlSrc = src; ed->setPage(pg, sb); if (sb >= ed->numSub() || (src > 0 && !ed->ctlPageVisible())) continue;
                    for (int i = 0; i < 8; ++i) { const int pid = ed->knobParam(i); if (pid < 0) continue; ++visited; const int s = ed->isSubParam(pid) ? ed->subSelected() : -1;
                        if (pid == dv::MACH) continue;
                        if (s >= 0) { if (p->freeAutoSlots() == 0) for (int a = 0; a < DigivertProcessor::NUM_AUTO; ++a) p->releaseAutoSlot(a); }
                        const auto& d = dv::kParams[pid]; const float was = ed->paramValue(pid), to = was > (d.lo + d.hi) / 2 ? d.lo : d.hi; spy.clear(); ed->setParamValue(pid, to);
                        auto* hp = p->hostParam(t, s, pid);
                        if (!hp) { ++missing; if (missing < 12) std::printf("  no host parameter: track %d page %d.%d %s\n", t + 1, pg, sb, d.id); }
                        else if (spy.changed[hp->getParameterIndex()] < 1 || spy.begun[hp->getParameterIndex()] != 1 || spy.ended[hp->getParameterIndex()] != 1) { ++silent; if (silent < 12) std::printf("  host not told: track %d %s\n", t + 1, d.id); }
                        ed->setParamValue(pid, was); } } } } }
    std::printf("visited %d knobs\n", visited); CHECK(visited > 1500 && missing == 0, "every knob on every page has a host parameter"); CHECK(silent == 0, "turning any knob tells the host, as one gesture");
    // a drag is one gesture
    ed->selectTrackPublic(1); ed->setPage(2, 0); int ki = -1; for (int i = 0; i < 8; ++i) if (ed->knobParam(i) == dv::FREQ) ki = i;
    auto* fq = p->hostParam(1, -1, dv::FREQ); const int fi = fq->getParameterIndex(); spy.clear(); auto& kn = ed->knobAt(ki); kn.onGesture(true); kn.set(40); kn.set(50); kn.set(60); kn.onGesture(false);
    CHECK(spy.begun[fi] == 1 && spy.ended[fi] == 1 && spy.changed[fi] == 3, "a knob drag is one automation gesture");
    // host -> engine, exact round trip of the value, and the knob on screen follows
    fq->setValue(0.25f); CHECK(std::fabs(p->getParam(1, dv::FREQ) - 31.75f) < 0.01f && std::fabs(ed->paramValue(dv::FREQ) - 31.75f) < 0.01f, "automation from the host moves the engine and the knob");
    p->setParam(2, dv::PLAY, 2); CHECK(p->hostParam(2, -1, dv::PLAY)->getCurrentValueAsText().containsIgnoreCase("LOOP"), "host shows readable values");
    // LEVEL used to be overwritten by the host's copy on the next audio block
    p->setParam(3, dv::LEVEL, 33); render(*p, head, 0.1, 512); CHECK(std::fabs(p->getParam(3, dv::LEVEL) - 33) < 0.05f, "the LEVEL knob holds its value while audio runs");
    // swing and mutes
    for (auto* q : p->getParameters()) if (q->getName(50) == "SWING") { q->setValueNotifyingHost(0.5f); render(*p, head, 0.05, 512); MessageManager::getInstance()->runDispatchLoopUntil(200); CHECK(std::fabs(p->uiPat.swing - 65) < 0.6f && std::fabs(p->engine.pat.swing - 65) < 0.6f, "swing can be automated"); }
    spy.clear(); const bool wasMuted = p->isMuted(4); p->toggleMute(4); int muteTold = 0; for (auto& c : spy.changed) muteTold += p->getParameters()[c.first]->getName(50) == "T5 MUTE"; CHECK(muteTold == 1 && p->isMuted(4) != wasMuted, "mute buttons tell the host"); p->toggleMute(4);
    // subtrack slots: claimed on first use, kept with the project, free up again
    for (int a = 0; a < DigivertProcessor::NUM_AUTO; ++a) p->releaseAutoSlot(a);
    ed->selectTrackPublic(0); ed->setMachine(dv::M_SUB); p->setSubParam(0, 2, dv::FREQ, 44); p->setSubParam(0, 3, dv::PAN, 10);
    const int s1 = p->autoSlotOf(0, 2, dv::FREQ), s2 = p->autoSlotOf(0, 3, dv::PAN); CHECK(s1 == 0 && s2 == 1, "subtrack knobs take a slot on first use"); CHECK(p->hostParam(0, 2, dv::FREQ)->getName(60) == "T1 SUB 3 FLTR FREQ", "the slot is named after its knob");
    MemoryBlock mb; p->getStateInformation(mb); auto q = std::make_unique<DigivertProcessor>(); q->setStateInformation(mb.getData(), (int)mb.getSize());
    CHECK(q->autoSlotOf(0, 2, dv::FREQ) == s1 && q->autoSlotOf(0, 3, dv::PAN) == s2, "slots are saved with the project");
    q->hostParam(0, 2, dv::FREQ)->setValue(1.0f); CHECK(std::fabs(q->getSubParam(0, 2, dv::FREQ) - 127) < 0.01f, "automation reaches a subtrack after reloading");
    for (int s = 0; s < 8; ++s) for (int k = 0; k < dv::NUM_P; ++k) if (dv::perSub(k)) p->setSubParam(1, s, k, dv::kParams[k].hi > dv::kParams[k].def ? dv::kParams[k].hi : dv::kParams[k].lo);
    CHECK(p->freeAutoSlots() == 0 && p->autoSlotOf(0, 2, dv::FREQ) == s1, "a full slot list never steals a used slot"); p->releaseAutoSlot(s1); CHECK(p->autoSlotOf(0, 2, dv::FREQ) < 0 && p->freeAutoSlots() == 1, "a slot can be freed");
    p->removeListener(&spy); edp.reset();
}

int main(int argc, char** argv) {
    createWindowManagerAtoms();
    ScopedJuceInitialiser_GUI gui;
    const File outDir(argc > 1 ? argv[1] : File::getCurrentWorkingDirectory().getFullPathName());
    Head head;
    testAutomation(head);
    if (SystemStats::getEnvironmentVariable("DV_AUTO", {}).isNotEmpty()) return failures;
    head = Head();
    {
        auto p = std::make_unique<DigivertProcessor>(); p->setPlayHead(&head);
        p->prepareToPlay(48000, 512);
        bool fin = true; const double pk = render(*p, head, 4.0, 512, nullptr, &fin);
        std::printf("starter peak %.3f\n", pk);
        CHECK(fin, "output finite"); CHECK(pk > 0.05 && pk < 2.5, "starter pattern audible, not clipping hard");

        // MIDI on channel 8 plays track 8 (chord sound) with the transport stopped
        head.playing = false; MidiBuffer m; m.addEvent(MidiMessage::noteOn(8, 60, 0.9f), 0);
        const double pk2 = render(*p, head, 0.5, 512, &m); CHECK(pk2 > 0.02, "MIDI channel 8 plays track 8");
        head.playing = true;

        // undo/redo of a knob edit
        p->noteUserActivity(); for (int i = 0; i < 3; ++i) { MessageManager::getInstance()->runDispatchLoopUntil(120); }
        p->setParam(0, dv::TUNE, 7); p->noteUserActivity();
        MessageManager::getInstance()->runDispatchLoopUntil(400);
        p->undo(); CHECK(std::fabs(p->getParam(0, dv::TUNE)) < 0.01f, "undo restores TUNE");
        p->redo(); CHECK(std::fabs(p->getParam(0, dv::TUNE) - 7) < 0.01f, "redo re-applies TUNE");

        // state round trip incl. locks, conditions, retrigs, FX choices
        p->uiPat.t[1].steps[3].kind = 1; p->uiPat.t[1].steps[3].setLock(dv::FREQ, 40); p->uiPat.t[1].steps[3].cond = 12; p->uiPat.t[1].steps[3].rtrg = 1;
        p->uiPat.t[5].length = 37; p->uiPat.t[5].speed = 6; p->setParam(9, dv::FX1T, dv::FX_DEGRADE); p->setParam(2, dv::ROUT, 6); p->patternChanged();
        MemoryBlock mb; p->getStateInformation(mb);
        auto q = std::make_unique<DigivertProcessor>(); q->setStateInformation(mb.getData(), (int)mb.getSize());
        bool same = std::memcmp(&p->uiPat, &q->uiPat, sizeof(dv::Pattern)) == 0;
        for (int t = 0; t < dv::NUM_TRACKS; ++t) for (int k = 0; k < dv::NUM_P; ++k) if (k != dv::LEVEL && std::fabs(p->getParam(t, k) - q->getParam(t, k)) > 1e-4f) same = false;
        CHECK(same, "state round trip (pattern, locks, params)");

        // editor opens at its saved size and survives a resize
        p->uiScale = 0.8f;
        std::unique_ptr<AudioProcessorEditor> ed(p->createEditor());
        ed->addToDesktop(0); ed->setVisible(true);
        MessageManager::getInstance()->runDispatchLoopUntil(200);
        CHECK(std::abs(ed->getWidth() - (int)(DigivertEditor::W * 0.8f)) <= 2, "editor opens at saved scale");
        ed->setSize(DigivertEditor::W, DigivertEditor::H); MessageManager::getInstance()->runDispatchLoopUntil(100);
        auto img = ed->createComponentSnapshot(ed->getLocalBounds());
        if (auto os = outDir.getChildFile("editor.png").createOutputStream()) { os->setPosition(0); os->truncate(); PNGImageFormat().writeImageToStream(img, *os); }
        // render audio while the editor is open
        bool fin2 = true; render(*p, head, 1.0, 256, nullptr, &fin2); CHECK(fin2, "audio with editor open");
        ed.reset();
    }
    // instant destroy: create, load state, destroy before deferred calls run
    {
        auto p = std::make_unique<DigivertProcessor>(); MemoryBlock mb; p->getStateInformation(mb);
        for (int i = 0; i < 20; ++i) { auto x = std::make_unique<DigivertProcessor>(); x->prepareToPlay(i % 2 ? 44100 : 96000, 64 + i * 32); x->setStateInformation(mb.getData(), (int)mb.getSize()); }
        MessageManager::getInstance()->runDispatchLoopUntil(300);
        CHECK(true, "instant-destroy survived");
    }

    // ================= stage 2 =================
    {
        CHECK(DigivertProcessor::noteFromName("Piano_C3") == 48 && DigivertProcessor::noteFromName("Pad A#2") == 46 && DigivertProcessor::noteFromName("Bass_Db1") == 25
              && DigivertProcessor::noteFromName("kick 36") == 36 && DigivertProcessor::noteFromName("snare") == -1 && DigivertProcessor::noteFromName("Str_C-1") == 0, "note names in file names (C4 = 60)");
        const File dir = File::getSpecialLocation(File::tempDirectory).getChildFile("digivert_test"); dir.deleteRecursively(); dir.createDirectory();
        // a folder multisample: C3 and C5, with two C3 files = round robin
        const File multi = dir.getChildFile("multi"); multi.createDirectory();
        writeSine(multi, "Keys_C3.wav", 130.81); writeSine(multi, "Keys_C3 rr2.wav", 130.81); writeSine(multi, "Keys_C5.wav", 523.25);
        // an SFZ with comments, a group, velocity layers, a key name and a file name with a space
        writeSine(dir, "soft tone.wav", 220.0); writeSine(dir, "loud.wav", 440.0); writeSine(dir, "hi.wav", 880.0);
        dir.getChildFile("test.sfz").replaceWithText("// test instrument\n<control> default_path=./\n<group> pitch_keycenter=57 /* A3 */\n"
            "<region> sample=soft tone.wav lovel=0 hivel=63\n<region> sample=loud.wav lovel=64 hivel=127\n<group>\n<region> sample=hi.wav key=a5\n");
        Head h2; auto p = std::make_unique<DigivertProcessor>(); p->setPlayHead(&h2); p->prepareToPlay(48000, 512); h2.playing = false;
        DigivertProcessor::InstSpec spec; String err;
        CHECK(DigivertProcessor::parseSfz(dir.getChildFile("test.sfz"), spec, err) && spec.zones.size() == 2 && spec.zones[0].layers.size() == 2 && spec.zones[1].root == 81, "SFZ subset: groups, velocity layers, key names, spaces in names");
        // Multi Player from the SFZ over MIDI: soft note -> 220 Hz root A3, loud -> 440 Hz sample rooted A4 played at A3 = 220 Hz
        p->setParam(1, dv::MACH, dv::M_MULTI); CHECK(p->loadInstrument(1, dir.getChildFile("test.sfz")), "load SFZ instrument");
        { MidiBuffer m; m.addEvent(MidiMessage::noteOn(2, 57, (uint8)40), 0); auto b = capture(*p, h2, 0.5, &m); const double f = peakFreq(b, 48000, 2000, 12000);
          std::printf("  sfz soft A3: %.0f Hz\n", f); CHECK(std::fabs(f - 220) < 4, "multi player: soft velocity layer at the root"); }
        { MidiBuffer m; m.addEvent(MidiMessage::allNotesOff(2), 0); m.addEvent(MidiMessage::noteOn(2, 57, (uint8)120), 1); auto b = capture(*p, h2, 0.5, &m); const double f = peakFreq(b, 48000, 2000, 12000);
          std::printf("  sfz loud A3: %.0f Hz\n", f); CHECK(std::fabs(f - 440) < 6, "multi player: loud velocity layer plays its own sample"); }
        // the folder instrument
        p->setParam(2, dv::MACH, dv::M_MULTI); CHECK(p->loadInstrument(2, multi), "load a note-named folder as an instrument");
        CHECK(p->instSpec(2).zones.size() == 2 && p->instSpec(2).zones[0].layers[0].regs.size() == 2, "same note twice becomes round robin");
        // Subtracks from a folder of 8, MIDI note D4 (62) on channel 4 plays subtrack 2
        const File subs = dir.getChildFile("subs"); subs.createDirectory();
        for (int i = 0; i < 9; ++i) writeSine(subs, String(i + 1).paddedLeft('0', 2) + ".wav", 200.0 + 100 * i, 0.5);
        p->setParam(3, dv::MACH, dv::M_SUB); CHECK(p->loadInstrument(3, subs) && p->instSpec(3).zones.size() == 8, "a folder fills subtracks 1-8");
        { MidiBuffer m; m.addEvent(MidiMessage::allNotesOff(1), 0); m.addEvent(MidiMessage::noteOn(4, 62, (uint8)110), 1); auto b = capture(*p, h2, 0.4, &m); const double f = peakFreq(b, 48000, 2000, 10000);
          std::printf("  subtrack 2: %.0f Hz\n", f); CHECK(std::fabs(f - 300) < 5, "MIDI note D4 plays subtrack 2"); }
        CHECK(p->setSubtrackSample(3, 7, subs.getChildFile("09.wav")) && p->instSpec(3).zones[7].layers[0].regs[0].path.endsWith("09.wav"), "replace one subtrack's sample");
        // sample pool: load a file onto track 5 and lock another on a step
        const int slot = p->loadSample(4, multi.getChildFile("Keys_C5.wav")); CHECK(slot >= 9 && (int)p->getParam(4, dv::SLOT) == slot, "a loaded sample goes into a free pool slot");
        const int slot2 = p->loadSample(4, dir.getChildFile("hi.wav"), 6); CHECK(slot2 > slot && p->uiPat.t[4].steps[6].findLock(dv::SLOT) != nullptr && (int)p->getParam(4, dv::SLOT) == slot, "loading with a step selected makes a sample lock");
        CHECK(p->loadSample(5, multi.getChildFile("Keys_C5.wav")) == slot, "the same file reuses its pool slot");
        // everything round-trips: machines, sub params, lanes, slices, pool, instruments
        p->setSubParam(3, 2, dv::TUNE, 5); p->setSubParam(3, 2, dv::CHOKE, 2); p->setSubParam(3, 4, dv::SROUT, 3);
        p->uiPat.sub[3][1][4].kind = 1; p->uiPat.sub[3][1][4].setLock(dv::FREQ, 33); p->uiPat.slices[0].n = 2; p->uiPat.slices[0].st[1] = 0.5f; p->uiPat.slices[0].en[0] = 0.5f; p->uiPat.slices[0].en[1] = 1.0f; p->uiPat.slices[0].lp[1] = 0.6f;
        p->setParam(0, dv::MACH, dv::M_SLICE); p->setParam(6, dv::MACH, dv::M_STRETCHER); p->setParam(6, dv::ALGO, 2); p->setRoundRobin(2, 4); p->patternChanged();
        MemoryBlock mb; p->getStateInformation(mb);
        auto q = std::make_unique<DigivertProcessor>(); q->prepareToPlay(48000, 512); q->setStateInformation(mb.getData(), (int)mb.getSize());
        bool same = std::memcmp(&p->uiPat, &q->uiPat, sizeof(dv::Pattern)) == 0; CHECK(same, "pattern with subtrack lanes and slices round-trips");
        bool sp = true; for (int s2 = 0; s2 < 8; ++s2) for (int k = 0; k < dv::NUM_P; ++k) if (std::fabs(p->getSubParam(3, s2, k) - q->getSubParam(3, s2, k)) > 1e-4f) sp = false;
        CHECK(sp, "subtrack settings round-trip");
        CHECK(q->slotName(slot) == "Keys_C5" && q->slotName(slot2) == "hi" && q->slotSample(slot) != nullptr, "sample pool round-trips");
        CHECK(DigivertProcessor::specString(q->instSpec(3)) == DigivertProcessor::specString(p->instSpec(3)) && q->instrument(3) != nullptr && q->instSpec(2).zones[0].layers[0].rr == 4, "instruments round-trip");
        CHECK((int)q->getParam(6, dv::MACH) == dv::M_STRETCHER && (int)q->getParam(6, dv::ALGO) == 2, "machine choices round-trip");
        // a stage 1 project (one sample per track, no pool) still loads: its sample lands in slot track+1
        {   const String path = multi.getChildFile("Keys_C3.wav").getFullPathName();
            juce::ValueTree root("DIGIVERT_STATE"); root.setProperty("engine", "<DIGIVERT version=\"1\"><PARAMS t0=\"tune=3;\"/><SAMPLES s0=\"" + path + "\" s1=\"kit:1\"/></DIGIVERT>", nullptr);
            MemoryBlock old; MemoryOutputStream mo(old, false); root.writeToStream(mo); mo.flush();
            auto r = std::make_unique<DigivertProcessor>(); r->prepareToPlay(48000, 512); r->setStateInformation(old.getData(), (int)old.getSize());
            CHECK(r->slotName(1) == "Keys_C3" && (int)r->getParam(0, dv::SLOT) == 1 && std::fabs(r->getParam(0, dv::TUNE) - 3) < 1e-4f && r->slotName(2) == "Snare", "stage 1 projects load into the pool"); }
        // undo a machine change and an instrument load
        for (int i = 0; i < 4; ++i) MessageManager::getInstance()->runDispatchLoopUntil(120);
        p->setParam(7, dv::MACH, dv::M_GRID); p->noteUserActivity(); MessageManager::getInstance()->runDispatchLoopUntil(400);
        p->undo(); CHECK((int)p->getParam(7, dv::MACH) == dv::M_SINGLE, "undo a machine change");
        p->redo(); CHECK((int)p->getParam(7, dv::MACH) == dv::M_GRID, "redo a machine change");

        // ---- stage 3: wavetables
        CHECK(p->wtName(1) == "Basic Shapes" && p->wtTable(8) != nullptr && p->wtTable(9) == nullptr, "built-in wavetables fill slots 1-8");
        {   // a 4-wave table file, 256 samples per wave, named the Tonverk way
            const File wf = dir.getChildFile("four_wt256.wav"); wf.deleteFile(); AudioBuffer<float> b(1, 1024);
            for (int k = 0; k < 4; ++k) for (int i = 0; i < 256; ++i) b.setSample(0, k * 256 + i, (float)std::sin(2 * MathConstants<double>::pi * (k + 1) * i / 256.0) * 0.7f);
            { std::unique_ptr<OutputStream> os = wf.createOutputStream(); if (auto w = WavAudioFormat().createWriterFor(os, AudioFormatWriterOptions{}.withSampleRate(48000).withNumChannels(1).withBitsPerSample(24))) w->writeFromAudioSampleBuffer(b, 0, 1024); }
            p->setParam(2, dv::MACH, dv::M_WAVEFINDER);
            const int ws = p->loadWavetable(2, wf, 0); auto tb = p->wtTable(ws);
            CHECK(ws == 9 && tb && tb->frames == 4 && (int)p->getParam(2, dv::WT1) == ws, "a _wt256 file loads as a 4-wave table into a free slot");
            // wave 3 of that table is the 3rd harmonic: count zero crossings of the stored wave
            int zc = 0; for (int i = 0; i < 512; ++i) { const float a = tb->read(0, 2.0f, i / 512.0f), c2 = tb->read(0, 2.0f, (i + 1) / 512.0f); if ((a < 0) != (c2 < 0)) ++zc; }
            CHECK(zc >= 5 && zc <= 7, "wave 3 of the file is read as its own cycle");
            const int ws2 = p->loadWavetable(2, wf, 1, 5); CHECK(ws2 == ws && p->uiPat.t[2].steps[5].findLock(dv::WT2) != nullptr, "loading onto osc 2 with a step selected makes a table lock (same slot reused)");
            // generator: a 220 Hz sine recording becomes a sine-like table
            const File sf = writeSine(dir, "tone.wav", 220.0, 1.0);
            const int gs = p->loadWavetable(2, sf, 0, -1, true); auto gt = p->wtTable(gs);
            double h1 = 0, rest = 0; if (gt) { std::vector<std::complex<double>> sp(2048); for (int i = 0; i < 2048; ++i) sp[(size_t)i] = gt->read(0, 30.0f, i / 2048.0f);
                dv::fft(sp, false); h1 = std::norm(sp[1]); for (int k = 2; k < 1024; ++k) rest += std::norm(sp[(size_t)k]); }
            std::printf("  generated table: %d waves, harmonic 1 share %.3f\n", gt ? gt->frames : 0, h1 / (h1 + rest + 1e-12));
            CHECK(gt && gt->frames == 64 && h1 / (h1 + rest + 1e-12) > 0.98 && p->wtName(gs).startsWith("~"), "MAKE FROM SAMPLE turns a sine recording into a clean 64-wave table");
            // it plays: note A4 on the generated table
            { MidiBuffer m; m.addEvent(MidiMessage::allNotesOff(3), 0); m.addEvent(MidiMessage::noteOn(3, 69, (uint8)110), 1); Head h4; h4.playing = false; p->setPlayHead(&h4);
              auto bb = capture(*p, h4, 0.4, &m); const double f = peakFreq(bb, 48000, 4000, 12000); std::printf("  wavefinder on generated table: %.0f Hz\n", f);
              CHECK(std::fabs(f - 440) < 4, "a track plays the generated table at the note's pitch"); p->setPlayHead(&h2); }
            // project round trip with wavetables (and a generated one is rebuilt from its recording)
            MemoryBlock mw; p->getStateInformation(mw);
            auto q2 = std::make_unique<DigivertProcessor>(); q2->prepareToPlay(48000, 512); q2->setStateInformation(mw.getData(), (int)mw.getSize());
            CHECK(q2->wtName(ws) == "four_wt256" && q2->wtTable(ws) && q2->wtTable(ws)->frames == 4 && q2->wtName(gs) == p->wtName(gs) && q2->wtTable(gs) && (int)q2->getParam(2, dv::WT1) == gs, "wavetable pool round-trips");
            // a stage 2 project (no wavetable pool) gets the built-in tables
            juce::ValueTree root("DIGIVERT_STATE"); root.setProperty("engine", "<DIGIVERT version=\"2\"><PARAMS/></DIGIVERT>", nullptr);
            MemoryBlock old2; { MemoryOutputStream mo(old2, false); root.writeToStream(mo); }
            q2->setStateInformation(old2.getData(), (int)old2.getSize()); CHECK(q2->wtName(3) == "Vowels" && q2->wtTable(9) == nullptr, "stage 2 projects load with the built-in tables");
            // undo a table load
            for (int i = 0; i < 4; ++i) MessageManager::getInstance()->runDispatchLoopUntil(120);
            const int beforeWt = (int)p->getParam(2, dv::WT1); p->setParam(2, dv::WT1, 4); p->noteUserActivity(); MessageManager::getInstance()->runDispatchLoopUntil(400);
            p->undo(); CHECK((int)p->getParam(2, dv::WT1) == beforeWt, "undo a table change");
            // the Grainer and Waveswarmer play through the plugin
            p->setParam(2, dv::MACH, dv::M_WAVESWARMER); p->setParam(4, dv::MACH, dv::M_GRAINER);
            { MidiBuffer m; m.addEvent(MidiMessage::noteOn(3, 60, (uint8)110), 1); m.addEvent(MidiMessage::noteOn(5, 60, (uint8)110), 1); Head h5; h5.playing = false; p->setPlayHead(&h5);
              bool fin = true; const double pk = render(*p, h5, 1.0, 512, &m, &fin); std::printf("  swarm + grainer peak %.3f\n", pk);
              CHECK(fin && pk > 0.02 && pk < 4, "waveswarmer and grainer play through the plugin"); p->setPlayHead(&h2); }
        }

        // ---- editor: WAVE page, slices, subtracks; screenshots; real clicks land
        p->uiScale = 1.0f; std::unique_ptr<AudioProcessorEditor> edp(p->createEditor()); auto* ed = dynamic_cast<DigivertEditor*>(edp.get());
        edp->addToDesktop(0); edp->setVisible(true); MessageManager::getInstance()->runDispatchLoopUntil(200);
        auto shot = [&](const char* name) { MessageManager::getInstance()->runDispatchLoopUntil(80); auto img = edp->createComponentSnapshot(edp->getLocalBounds());
            if (auto os = outDir.getChildFile(name).createOutputStream()) { os->setPosition(0); os->truncate(); PNGImageFormat().writeImageToStream(img, *os); } };
        p->loadSample(0, dir.getChildFile("loud.wav"));
        ed->selectTrackPublic(0); ed->setPage(1, 1); shot("wave_slice.png");
        ed->selectTrackPublic(0); ed->setPage(1, 0); shot("src_slice.png");
        ed->selectTrackPublic(3); ed->setPage(2, 0); ed->setSubSel(2); shot("subtracks_filter.png");
        ed->setPage(4, 2); shot("subtracks_routing.png");
        ed->selectTrackPublic(1); ed->setPage(1, 1); shot("wave_multi.png");
        // stage 3 pages
        p->setParam(2, dv::MACH, dv::M_WAVEFINDER); p->setParam(2, dv::O1PS, 70); p->setParam(2, dv::WT2, 5);
        ed->selectTrackPublic(2); ed->setPage(1, 0); shot("wavefinder_osc1.png"); ed->setPage(1, 1); shot("wavefinder_osc2.png"); ed->setPage(1, 2); shot("wavefinder_wave.png");
        CHECK(String(ed->subTitle(0)) == "OSC 1" && ed->waveSub() == 2, "wavefinder has OSC 1, OSC 2 and WAVE pages");
        p->setParam(2, dv::MACH, dv::M_WAVESWARMER); ed->setPage(1, 0); shot("waveswarmer_src1.png"); ed->setPage(1, 1); shot("waveswarmer_src2.png"); ed->setPage(1, 2); shot("waveswarmer_wave.png");
        p->setParam(2, dv::MACH, dv::M_GRAINER); p->loadSample(2, dir.getChildFile("loud.wav")); ed->setPage(1, 0); shot("grainer_src1.png"); ed->setPage(1, 1); shot("grainer_src2.png");
        ed->setPage(1, 2); shot("grainer_wave.png"); ed->setPage(2, 0); shot("grainer_filter.png");
        CHECK(ed->numSub() == 1, "grainer has a single FLTR page (its own filter)");
        ed->setPage(6, 1); shot("setup2.png");
        // stage 4 pages: FX LFOs (5 MOD tabs on audio tracks), FX picker loads defaults, send chain, master overdrive
        ed->selectTrackPublic(0); ed->setPage(5, 3); shot("fx_lfo1.png");
        CHECK(ed->numSub() == 5 && String(ed->subTitle(3)) == "FX LFO 1" && ed->knobParam(3) == dv::XL1DST, "audio MOD page has FX LFO 1 and 2");
        ed->selectTrackPublic(8); ed->setPage(5, 1); CHECK(ed->numSub() == 2 && ed->knobParam(0) == dv::XL2SPD, "bus MOD page has LFO 1 and 2 (they move the FX)");
        ed->setPage(4, 2); ed->pickFx(dv::FX1T, dv::FX_STEEL); ed->setPage(4, 0); shot("bus_steelbox.png");
        CHECK((int)p->getParam(8, dv::FX1T) == dv::FX_STEEL && p->getParam(8, dv::F1B) == dv::kFx[dv::FX_STEEL].def[1], "picking an FX loads its starting settings");
        ed->selectTrackPublic(12); ed->setPage(4, 2); shot("send_routing.png");
        CHECK(ed->knobParam(1) == dv::SND2 && ed->knobParam(2) == dv::SND3, "send A can feed sends B and C");
        ed->selectTrackPublic(14); ed->setPage(4, 2); CHECK(ed->knobParam(1) == -1 && ed->knobParam(2) == -1, "send C feeds no other send");
        ed->selectTrackPublic(15); ed->setPage(4, 2); CHECK(ed->knobParam(0) == dv::MOVD, "mix track has master overdrive");
        // Pulse Gate pattern editor: shows with the effect, edits survive a save/reload
        ed->selectTrackPublic(0); ed->setPage(4, 2); ed->pickFx(dv::FX1T, dv::FX_PULSE); ed->setPage(4, 0);
        CHECK(ed->pulseSlot() == 0 && ed->pgBtn[0].isVisible(), "pulse gate pattern editor shows on its FX page");
        ed->pulseOp(1); ed->pulseOp(5); p->uiPat.t[0].pulse[0][3] = 0; p->patternChanged(); shot("pulse_gate.png");
        { MemoryBlock pm; p->getStateInformation(pm); auto q3 = std::make_unique<DigivertProcessor>(); q3->prepareToPlay(48000, 512); q3->setStateInformation(pm.getData(), (int)pm.getSize());
          bool same = true; for (int i = 0; i < 16; ++i) if (q3->uiPat.t[0].pulse[0][i] != p->uiPat.t[0].pulse[0][i]) same = false;
          CHECK(same && p->uiPat.t[0].pulse[0][0] == 127 && p->uiPat.t[0].pulse[0][15] < 40 && p->uiPat.t[0].pulse[0][3] == 0, "pulse gate pattern edits (FILL, RAMP DOWN, a closed step) save and reload"); }
        ed->setPage(4, 2); ed->pickFx(dv::FX1T, dv::FX_BYPASS); ed->setPage(4, 0); CHECK(ed->pulseSlot() < 0 && !ed->pgBtn[0].isVisible(), "pulse editor hides for other effects");
        ed->selectTrackPublic(0);
        p->setParam(2, dv::MACH, dv::M_SINGLE);
        // clicks: page tab, machine menu, subtrack buttons, slice grid button, double-click split
        auto toEd = [&](Point<int> c) { return edp->getLocalPoint(nullptr, edp->localPointToGlobal(c.toFloat())); };
        (void)toEd;
        ed->selectTrackPublic(3); ed->setPage(1, 0);
        const int before = ed->laneSteps() == p->uiPat.sub[3][0] ? 0 : -1;
        click(*edp, ed->subBtnRect(5).getCentre().toFloat()); MessageManager::getInstance()->runDispatchLoopUntil(50);
        CHECK(before == 0 && ed->laneSteps() == p->uiPat.sub[3][4], "a click on subtrack button 5 switches the lane");
        click(*edp, ed->subBtnRect(0).getCentre().toFloat()); MessageManager::getInstance()->runDispatchLoopUntil(50);
        CHECK(ed->laneSteps() == p->uiPat.t[3].steps, "a click on SUPER shows the supertrack lane");
        // step click in a subtrack lane adds a trig there, not on the main lane
        click(*edp, ed->subBtnRect(2).getCentre().toFloat()); click(*edp, Point<float>(230 + 3 * 60 + 28, 640 + 32)); MessageManager::getInstance()->runDispatchLoopUntil(50);
        CHECK(p->uiPat.sub[3][1][3].kind == 1 && p->uiPat.t[3].steps[3].kind == 0, "a step click writes into the selected subtrack's lane");
        // machine menu opens on click
        const int before2 = Desktop::getInstance().getNumComponents();
        click(*edp, Point<float>(860 + 165, 108 + 15)); MessageManager::getInstance()->runDispatchLoopUntil(200);
        CHECK(Desktop::getInstance().getNumComponents() > before2, "clicking MACHINE opens the machine menu");
        PopupMenu::dismissAllActiveMenus(); MessageManager::getInstance()->runDispatchLoopUntil(100);
        // slice grid and a double-click split on the WAVE page
        ed->selectTrackPublic(0); ed->setPage(1, 1); p->uiPat.slices[0].n = 0;
        click(*edp, Point<float>(538 + 85, 352 + 18)); MessageManager::getInstance()->runDispatchLoopUntil(50);
        CHECK(p->uiPat.slices[0].n == 16, "MAKE SLICE GRID makes 16 slices");
        { const Point<float> pt(230 + 8 + 944 * 0.53f, 200); mouse(*edp, pt, {}); mouse(*edp, pt, ModifierKeys::leftButtonModifier); mouse(*edp, pt, {}); mouse(*edp, pt, ModifierKeys::leftButtonModifier); mouse(*edp, pt, {}); }
        MessageManager::getInstance()->runDispatchLoopUntil(50);
        CHECK(p->uiPat.slices[0].n == 17, "double-click splits a slice");
        { const float x0 = 230 + 8 + 944 * p->uiPat.slices[0].st[4]; const float old = p->uiPat.slices[0].st[4];
          mouse(*edp, {x0, 200}, {}); mouse(*edp, {x0, 200}, ModifierKeys::leftButtonModifier); mouse(*edp, {x0 + 20, 200}, ModifierKeys::leftButtonModifier); mouse(*edp, {x0 + 20, 200}, {});
          CHECK(p->uiPat.slices[0].st[4] > old + 0.01f && std::fabs(p->uiPat.slices[0].en[3] - p->uiPat.slices[0].st[4]) < 1e-6f, "dragging a slice marker moves it and the previous slice's end"); }
        shot("wave_slice_edit.png");
        // stage 5 views
        ed->showPanel(0); shot("panel_pattern.png"); ed->showPanel(1); shot("panel_song.png"); ed->showPanel(2); shot("panel_sampler.png"); ed->showPanel(-1);
        ed->selectTrackPublic(0); ed->setPage(0, 1); p->setParam(0, dv::AO3, 7); p->setParam(0, dv::AMSK, 32); shot("trig_arp.png");
        CHECK(ed->arpEditorVisible() && String(ed->subTitle(1)) == "ARP" && ed->knobParam(0) == dv::ARPM, "TRIG > ARP page with the arp step editor");
        ed->setPage(0, 2); p->setParam(0, dv::EUC, 1); p->setParam(0, dv::PL1, 5); shot("trig_euclid.png");
        CHECK(ed->eucPageVisible() && ed->knobParam(0) == dv::EUC, "TRIG > EUCLID page");
        ed->bakeEuclid(); CHECK((int)p->getParam(0, dv::EUC) == 0 && p->uiPat.t[0].steps[0].kind == 1, "MAKE TRIGS turns the euclidean pattern into normal trigs");
        ed->selectTrackPublic(9); ed->setPage(0, 1); CHECK(ed->numSub() == 2 && ed->knobParam(1) == dv::PL1, "bus tracks get the EUCLID page too");
        ed->selectTrackPublic(0); ed->setPage(6, 2); p->setParam(0, dv::MW1D, (float)(dv::FREQ + 1)); p->setParam(0, dv::MW1A, 40); ed->ctlSrc = 4; ed->setPage(6, 2); shot("setup_controls.png");
        CHECK(ed->ctlPageVisible() && ed->knobParam(0) == dv::MW1D, "SETUP > CONTROLS shows the chosen source's destinations");
        ed->ctlSrc = 0; p->setParam(0, dv::FMACH, 4); ed->setPage(2, 0); shot("fltr_comb.png"); p->setParam(0, dv::FMACH, 0); ed->setPage(0, 0);
        { ed->showPanel(0); auto* ap = ed->panel(); const auto pr = ap->padRect(4).toFloat();
          click(*edp, {230.0f + pr.getCentreX(), 62.0f + pr.getCentreY()}); MessageManager::getInstance()->runDispatchLoopUntil(50);
          CHECK(p->cuedSlot() == 4 || p->activeSlot() == 4, "a real click on pattern pad A05 picks it");
          const auto mr = ed->muteRect(2).toFloat(); ed->showPanel(-1); const bool before = p->isMuted(2); click(*edp, mr.getCentre()); CHECK(p->isMuted(2) != before, "a click on M mutes the track"); click(*edp, mr.getCentre()); }
        // click storm with the audio thread running: every page, every machine, random clicks, drags and right-clicks
        {   std::atomic<bool> run{true}; Head h3; h3.playing = true;
            std::thread audio([&] { AudioBuffer<float> b(p->getTotalNumOutputChannels(), 256); while (run) { MidiBuffer m; p->processBlock(b, m); h3.ppq += 0.01; std::this_thread::sleep_for(std::chrono::milliseconds(1)); } });
            p->setPlayHead(&h3); Random r(42); int clicks = 0;
            const int machs[8] = {dv::M_MULTI, dv::M_SUB, dv::M_GRAINER, dv::M_WAVEFINDER, dv::M_WAVESWARMER, dv::M_SLICE, dv::M_STRETCHER, dv::M_GRID};
            for (int t = 0; t < 8; ++t) p->setParam(t, dv::MACH, (float)machs[t]);
            for (int t = 0; t < 16; ++t) for (int pg = 0; pg < 7; ++pg) for (int sb = 0; sb < 3; ++sb) {
                ed->selectTrackPublic(t); ed->setPage(pg, sb);
                for (int k = 0; k < 6; ++k) { const Point<float> pt((float)r.nextInt(DigivertEditor::W), (float)r.nextInt(DigivertEditor::H));
                    if (pt.y < 60 && pt.x > 1000) continue;                // skip undo/redo/help (tested elsewhere)
                    if (Rectangle<float>(12, 690, 200, 34).contains(pt)) continue;   // LOAD (opens an OS file dialog)
                    if (Rectangle<float>(114, 728, 98, 28).contains(pt)) continue;   // SAVE preset (OS file dialog)
                    if (Rectangle<float>(230, 352, 200, 36).contains(pt) && pg == 1 && sb == 1) continue; // LOAD INSTRUMENT
                    if (Rectangle<float>(230, 352, 960, 36).contains(pt) && pg == 1 && sb == 2) continue; // LOAD TABLE / MAKE FROM SAMPLE
                    const int kind = r.nextInt(3);
                    if (kind == 0) click(*edp, pt); else if (kind == 1) click(*edp, pt, true);
                    else { mouse(*edp, pt, {}); mouse(*edp, pt, ModifierKeys::leftButtonModifier); mouse(*edp, pt.translated(0, -30), ModifierKeys::leftButtonModifier); mouse(*edp, pt.translated(0, -30), {}); }
                    ++clicks; PopupMenu::dismissAllActiveMenus(); }
                MessageManager::getInstance()->runDispatchLoopUntil(2);
                ed->showPanel(-1);
            }
            // the stage 5 panels: random clicks on each view while audio runs
            for (int v = 0; v < 3; ++v) { ed->showPanel(v);
                for (int k = 0; k < 150; ++k) { const Point<float> pt(230.0f + (float)r.nextInt(960), 62.0f + (float)r.nextInt(696));
                    if (v == 2 && pt.y > 62 + 130 && pt.y < 62 + 180) continue;   // START / TEST NOTE (fine, but slow to run out)
                    if (r.nextBool()) click(*edp, pt); else click(*edp, pt, true);
                    ++clicks; PopupMenu::dismissAllActiveMenus(); MessageManager::getInstance()->runDispatchLoopUntil(1); } }
            ed->showPanel(-1);
            run = false; audio.join(); p->setPlayHead(&h2);
            std::printf("  click storm: %d clicks\n", clicks); CHECK(clicks > 1000, "click storm across every page with audio running survived"); }
        edp.reset();
        dir.deleteRecursively();
    }

    // ---- stage 5: patterns with their own kits, chains, songs, mutes, presets, Auto Sampler
    {
        Head hs; hs.playing = false;
        auto pumpP = [&](DigivertProcessor& pp, int blocks = 4) { AudioBuffer<float> b(std::max(2, std::max(pp.getTotalNumInputChannels(), pp.getTotalNumOutputChannels())), 512);
            for (int i = 0; i < blocks; ++i) { MidiBuffer m; b.clear(); pp.processBlock(b, m); } MessageManager::getInstance()->runDispatchLoopUntil(130); };
        auto p = std::make_unique<DigivertProcessor>(); p->setPlayHead(&hs); p->prepareToPlay(48000, 512); pumpP(*p);
        p->setParam(0, dv::TUNE, 5); p->uiPat.t[0].steps[1].kind = 1; p->patternChanged(); pumpP(*p);
        p->selectPattern(1); pumpP(*p);
        CHECK(p->activeSlot() == 1, "picking A02 while stopped switches to it");
        CHECK(std::fabs(p->getParam(0, dv::TUNE) - 5) < 1e-4f && p->uiPat.t[0].steps[1].empty(), "an empty pattern starts with the sounds you came from and no trigs");
        p->setParam(0, dv::TUNE, -3); p->uiPat.t[2].steps[5].kind = 1; p->patternChanged(); pumpP(*p);
        p->selectPattern(0); pumpP(*p);
        CHECK(p->activeSlot() == 0 && std::fabs(p->getParam(0, dv::TUNE) - 5) < 1e-4f && p->uiPat.t[0].steps[1].kind == 1 && p->uiPat.t[2].steps[5].empty(), "going back to A01 brings back its own sound and trigs");
        p->selectPattern(1); pumpP(*p);
        CHECK(std::fabs(p->getParam(0, dv::TUNE) + 3) < 1e-4f && p->uiPat.t[2].steps[5].kind == 1, "A02 kept its own sound and trigs");
        p->copyPattern(1); p->pastePattern(20); CHECK(p->slotUsed(20), "paste fills another pattern");
        p->clearPattern(20, true); CHECK(!p->slotUsed(20), "clear whole pattern empties it");
        p->memorizePattern(); p->setParam(0, dv::TUNE, 9); p->recallPattern(); CHECK(std::fabs(p->getParam(0, dv::TUNE) + 3) < 1e-4f, "RECALL brings back the memorized pattern");
        // program change from FL picks a pattern
        { MidiBuffer m; m.addEvent(MidiMessage::programChange(1, 0), 0); AudioBuffer<float> b(2, 512); p->processBlock(b, m); pumpP(*p); CHECK(p->activeSlot() == 0, "MIDI program change 0 picks A01"); }
        p->selectPattern(1); pumpP(*p);
        // chain, song, mutes, arp/euclid/chord settings: save and reopen
        p->setChain({0, 1, 1}); p->songFromChain(); p->songs[0].rows[1].reps = 3; p->songs[0].loop = false; p->songChanged();
        p->engine.globalMute.store(5); p->muteMode = 1; p->toggleMute(3);
        p->setParam(4, dv::ARPM, 2); p->setParam(5, dv::EUC, 1); p->uiPat.hdr.chordOn = 1; p->uiPat.hdr.scale = 6; p->patternChanged(); pumpP(*p);
        MemoryBlock mb; p->getStateInformation(mb);
        auto q = std::make_unique<DigivertProcessor>(); q->setPlayHead(&hs); q->prepareToPlay(48000, 512); q->setStateInformation(mb.getData(), (int)mb.getSize()); pumpP(*q);
        CHECK(q->activeSlot() == 1 && std::fabs(q->getParam(0, dv::TUNE) + 3) < 1e-4f, "the project reopens on the pattern it was on");
        CHECK(q->slotUsed(0) && q->chain.size() == 3 && q->songs[0].rows.size() == 3 && q->songs[0].rows[1].reps == 3 && !q->songs[0].loop, "patterns, chain and songs round-trip");
        CHECK(q->engine.globalMute.load() == 5 && (q->uiPat.hdr.mute & 8) && q->uiPat.hdr.chordOn == 1 && q->uiPat.hdr.scale == 6, "mutes and the chord/scale setup round-trip");
        CHECK((int)q->getParam(4, dv::ARPM) == 2 && (int)q->getParam(5, dv::EUC) == 1, "arp and euclidean settings round-trip with the pattern");
        q->selectPattern(0); pumpP(*q);
        CHECK(std::fabs(q->getParam(0, dv::TUNE) - 5) < 1e-4f && q->uiPat.t[0].steps[1].kind == 1 && (int)q->getParam(4, dv::ARPM) == 0, "the other pattern reopens with its own sound and trigs");
        // song mode plays through the plugin, following the host position
        q->setMode(DigivertProcessor::MODE_SONG); Head hp; hp.playing = true; q->setPlayHead(&hp);
        { bool fin = true; render(*q, hp, 2.5, 512, nullptr, &fin); MessageManager::getInstance()->runDispatchLoopUntil(150); CHECK(fin, "song mode plays finite audio");
          CHECK(q->songRow() == 1 && q->activeSlot() == 1, "at 2.5 s (step 20) the song is on row 2 (A02)"); }
        q->setPlayHead(&hs); q->setMode(DigivertProcessor::MODE_PATTERN); pumpP(*q);
        // undo across a pattern change
        q->noteUserActivity(); MessageManager::getInstance()->runDispatchLoopUntil(300);
        q->setParam(1, dv::TUNE, 11); q->noteUserActivity(); MessageManager::getInstance()->runDispatchLoopUntil(400);
        q->undo(); CHECK(std::fabs(q->getParam(1, dv::TUNE)) < 1e-4f, "undo works with several patterns");

        // ---- presets: every factory sound loads and is in a sensible level range; save/load round trip
        const auto& fp = DigivertProcessor::factoryPresets(); std::vector<double> lv;
        for (int i = 0; i < (int)fp.size(); ++i) {
            auto r = std::make_unique<DigivertProcessor>(); r->setPlayHead(&hs); r->prepareToPlay(48000, 512);
            for (int t = 0; t < 16; ++t) if (auto* lp = r->apvts.getParameter("lev" + String(t + 1))) lp->setValueNotifyingHost(t == 6 || t >= 8 ? lp->getDefaultValue() : 0.0f);
            r->loadFactoryPreset(6, i);
            const int note = (int)r->getParam(6, dv::NOTE);
            MidiBuffer m; m.addEvent(MidiMessage::noteOn(7, note, 0.8f), 0); if (r->getParam(6, dv::ARPM) > 0) { m.addEvent(MidiMessage::noteOn(7, note + 7, 0.8f), 0); m.addEvent(MidiMessage::noteOn(7, note + 12, 0.8f), 0); }
            auto cap = capture(*r, hs, 1.2, &m);
            // loudness = the loudest 50 ms (fair to drums, plucks and pads alike)
            double best = 0; const int w = 2400; for (int k = 0; k + w <= cap.getNumSamples(); k += 600) { double ss = 0; for (int j = 0; j < w; ++j) ss += (double)cap.getSample(0, k + j) * cap.getSample(0, k + j); best = std::max(best, ss / w); }
            const double db = 10 * std::log10(best + 1e-12); lv.push_back(db);
            std::printf("  preset %-6s %-16s %6.1f dB (loudest 50 ms)  vol %.0f slev %.0f\n", fp[(size_t)i].cat, fp[(size_t)i].name, db, r->getParam(6, dv::VOL), r->getParam(6, dv::SLEV));
        }
        { double mn = 1e9, mx = -1e9, hats = 0; for (size_t i = 0; i < lv.size(); ++i) { if (String(fp[i].name).startsWith("Hat")) { hats = std::min(hats, lv[i]); continue; } mn = std::min(mn, lv[i]); mx = std::max(mx, lv[i]); }
          std::printf("  preset level spread %.1f dB (hats down to %.1f)\n", mx - mn, hats);
          CHECK(mn > -30 && mx < -3 && mx - mn < 4.5 && hats > -26, "every factory sound plays, within 4.5 dB of the others (hats a little lower)"); }
        {   auto r = std::make_unique<DigivertProcessor>(); r->prepareToPlay(48000, 512);
            r->loadFactoryPreset(3, 18);   // Trance Arp
            r->setParam(3, dv::FREQ, 33); r->setParam(3, dv::AO5, -7);
            const File pf = File::getSpecialLocation(File::tempDirectory).getChildFile("dv_preset_test").getChildFile("Leads").getChildFile("My Arp.dvpreset");
            CHECK(r->savePreset(3, pf) && pf.existsAsFile(), "save preset writes a file");
            auto r2 = std::make_unique<DigivertProcessor>(); r2->prepareToPlay(48000, 512);
            CHECK(r2->loadPreset(5, pf), "load preset");
            bool same = true; for (int k = 0; k < dv::NUM_P; ++k) if (k != dv::LEVEL && k != dv::SLOT && k != dv::WT1 && k != dv::WT2 && std::fabs(r->getParam(3, k) - r2->getParam(5, k)) > 1e-4f) same = false;
            CHECK(same && r2->wtName((int)r2->getParam(5, dv::WT1)) == "Basic Shapes" && r2->trackPresetName[5] == "Leads / My Arp", "a preset restores the sound, its wavetable and its name on another track");
            pf.getParentDirectory().getParentDirectory().deleteRecursively(); }

        // ---- Auto Sampler: loop Digivert's MIDI out through a test synth back into its input
        {   auto s = std::make_unique<DigivertProcessor>();
            auto L = s->getBusesLayout(); L.inputBuses.getReference(0) = AudioChannelSet::stereo(); CHECK(s->setBusesLayout(L), "the Auto Sampler input can be turned on");
            s->setPlayHead(&hs); s->prepareToPlay(48000, 512);
            CHECK(s->hasSamplerInput(), "input bus enabled");
            int held = -1; double ph = 0; float env = 0; std::vector<std::pair<int, int>> pending;   // the synth hears notes one block late (= 512 samples latency)
            auto runAs = [&](int maxBlocks) {
                AudioBuffer<float> b(std::max(s->getTotalNumInputChannels(), s->getTotalNumOutputChannels()), 512);
                for (int blk = 0; blk < maxBlocks; ++blk) {
                    b.clear();
                    for (auto& ev : pending) held = ev.first ? ev.second : (held == ev.second ? -1 : held); pending.clear();
                    for (int i = 0; i < 512; ++i) { const float target = held >= 0 ? 0.4f : 0.0f; env += (target - env) * (held >= 0 ? 0.05f : 0.002f);
                        ph += 440.0 * std::pow(2.0, ((held >= 0 ? held : 69) - 69) / 12.0) / 48000.0; const float x = (float)std::sin(2 * MathConstants<double>::pi * ph) * env; b.setSample(0, i, x); b.setSample(1, i, x); }
                    MidiBuffer m; s->processBlock(b, m);
                    for (const auto meta : m) { const auto msg = meta.getMessage(); if (msg.isNoteOn()) pending.push_back({1, msg.getNoteNumber()}); else if (msg.isNoteOff()) pending.push_back({0, msg.getNoteNumber()}); }
                    if (blk % 20 == 0) MessageManager::getInstance()->runDispatchLoopUntil(5);
                    if (s->asState.load() == DigivertProcessor::AS_IDLE && blk > 2) return true;
                }
                return false; };
            s->as.lenSec = 0.3f; s->as.lo = 48; s->as.hi = 60; s->as.every = 6; s->as.vels = 2; s->as.name = "DV Test Sampler";
            CHECK(s->asStart(true, 2), "TEST NOTE starts");
            for (int k = 0; k < 40 && s->asState.load() != DigivertProcessor::AS_IDLE; ++k) { runAs(20); MessageManager::getInstance()->runDispatchLoopUntil(60); }
            std::printf("  auto sampler test: %s\n", s->asStatus.toRawUTF8());
            CHECK(std::fabs(s->as.latMs - 320.0f / 48.0f) < 0.1f && s->as.relSec > 0.05f && s->as.relSec < 1.5f, "TEST NOTE measures the latency and the release");
            CHECK(s->asStart(false, 2), "START begins sampling");
            for (int k = 0; k < 200 && s->asState.load() != DigivertProcessor::AS_IDLE; ++k) { runAs(20); MessageManager::getInstance()->runDispatchLoopUntil(60); }
            std::printf("  auto sampler: %s\n", s->asStatus.toRawUTF8());
            const auto spec = s->instSpec(2);
            CHECK((int)s->getParam(2, dv::MACH) == dv::M_MULTI && spec.zones.size() == 3 && spec.zones[0].layers.size() == 2, "the sampled notes become a Multi Player instrument (3 notes x 2 velocity layers)");
            { head.playing = false; MidiBuffer m; m.addEvent(MidiMessage::noteOn(3, 54, 0.9f), 0); s->setPlayHead(&hs);
              auto c = capture(*s, hs, 0.4, &m); const double f = peakFreq(c, 48000, 4800, 9600); std::printf("  sampled F#3 plays at %.0f Hz\n", f);
              CHECK(std::fabs(f - 185.0) < 5, "the sampled instrument plays back at the right pitch"); }
            auto dirAs = File::getSpecialLocation(File::userDocumentsDirectory).getChildFile("Digivert").getChildFile("Auto Sampler").getChildFile("DV Test Sampler");
            CHECK(dirAs.getChildFile("DV Test Sampler.sfz").existsAsFile() && dirAs.findChildFiles(File::findFiles, false, "*.wav").size() == 6, "WAVs and an SFZ are saved");
            dirAs.deleteRecursively(); }
    }

    // ---- track setup modulation (key tracking, velocity, pitch bend, aftertouch, mod wheel, breath) and Digitakt II filter machines
    {
        Head hs; hs.playing = false;
        auto mk = [&] { auto r = std::make_unique<DigivertProcessor>(); r->setPlayHead(&hs); r->prepareToPlay(48000, 512);
            for (int t = 1; t < 16; ++t) if (t < 8) r->setParam(t, dv::LEVEL, 0);
            r->setParam(0, dv::MACH, dv::M_WAVEFINDER); r->setParam(0, dv::WT1, 1); r->setParam(0, dv::O1PS, 0); r->setParam(0, dv::O2LV, 0); r->setParam(0, dv::POLY, 1);
            r->setParam(0, dv::ASUS, 127); return r; };
        auto rmsOf = [](const AudioBuffer<float>& b, int a, int n) { double ss = 0; for (int i = a; i < a + n; ++i) ss += (double)b.getSample(0, i) * b.getSample(0, i); return std::sqrt(ss / n); };
        {   auto r = mk(); MidiBuffer m; m.addEvent(MidiMessage::noteOn(1, 69, 0.8f), 0); auto c0 = capture(*r, hs, 0.5, &m); const double f0 = peakFreq(c0, 48000, 12000, 12000);
            auto r2 = mk(); MidiBuffer m2; m2.addEvent(MidiMessage::pitchWheel(1, 16383), 0); m2.addEvent(MidiMessage::noteOn(1, 69, 0.8f), 1); auto c1 = capture(*r2, hs, 0.5, &m2); const double f1 = peakFreq(c1, 48000, 12000, 12000);
            std::printf("  pitch bend: %.1f Hz -> %.1f Hz\n", f0, f1);
            CHECK(std::fabs(f0 - 440) < 4 && std::fabs(f1 - 493.9) < 5, "FL's pitch bend bends the note 2 semitones (PB.DEP)"); }
        {   auto r = mk(); r->setParam(0, dv::O1PS, 64); r->setParam(0, dv::FREQ, 30); r->setParam(0, dv::MW1D, (float)(dv::FREQ + 1)); r->setParam(0, dv::MW1A, 63);
            MidiBuffer m; m.addEvent(MidiMessage::noteOn(1, 48, 0.8f), 0); auto c0 = capture(*r, hs, 0.4, &m);
            auto r2 = mk(); r2->setParam(0, dv::O1PS, 64); r2->setParam(0, dv::FREQ, 30); r2->setParam(0, dv::MW1D, (float)(dv::FREQ + 1)); r2->setParam(0, dv::MW1A, 63);
            MidiBuffer m2; m2.addEvent(MidiMessage::controllerEvent(1, 1, 127), 0); m2.addEvent(MidiMessage::noteOn(1, 48, 0.8f), 1); auto c1 = capture(*r2, hs, 0.4, &m2);
            const double a = rmsOf(c0, 9600, 9600), b = rmsOf(c1, 9600, 9600); std::printf("  mod wheel on cutoff: %.4f -> %.4f\n", a, b);
            CHECK(b > a * 2, "the mod wheel opens the filter when it's assigned to FREQ"); }
        {   auto r = mk(); r->setParam(0, dv::KT1D, (float)(dv::VOL + 1)); r->setParam(0, dv::KT1A, -63);   // higher notes quieter
            MidiBuffer m; m.addEvent(MidiMessage::noteOn(1, 36, 0.8f), 0); auto lo = capture(*r, hs, 0.3, &m);
            auto r2 = mk(); r2->setParam(0, dv::KT1D, (float)(dv::VOL + 1)); r2->setParam(0, dv::KT1A, -63);
            MidiBuffer m2; m2.addEvent(MidiMessage::noteOn(1, 84, 0.8f), 0); auto hi = capture(*r2, hs, 0.3, &m2);
            const double a = rmsOf(lo, 4800, 4800), b = rmsOf(hi, 4800, 4800); std::printf("  key tracking on VOL (negative): C2 %.4f, C6 %.4f\n", a, b);
            CHECK(a > b * 1.5, "key tracking moves a parameter with the note"); }
        {   auto r = mk(); r->setParam(0, dv::VM1D, (float)(dv::FREQ + 1)); r->setParam(0, dv::VM1A, 63); r->setParam(0, dv::O1PS, 64); r->setParam(0, dv::FREQ, 20);
            MidiBuffer m; m.addEvent(MidiMessage::noteOn(1, 48, 0.1f), 0); auto soft = capture(*r, hs, 0.3, &m);
            MidiBuffer m2; m2.addEvent(MidiMessage::noteOff(1, 48), 0); capture(*r, hs, 0.5, &m2);
            MidiBuffer m3; m3.addEvent(MidiMessage::noteOn(1, 48, 1.0f), 0); auto hard = capture(*r, hs, 0.3, &m3);
            const double a = rmsOf(soft, 4800, 4800) / 0.1, b = rmsOf(hard, 4800, 4800);   // (velocity also sets the level: compare per unit)
            std::printf("  velocity mod on cutoff: soft %.4f/vel, hard %.4f/vel\n", a, b);
            CHECK(b > a * 1.5, "velocity modulation opens the filter on harder notes");
            CHECK(dv::perSub(dv::VM1D) && !dv::perSub(dv::KT1D), "velocity mod is set per subtrack, key tracking per track"); }
        // filter machines: each one plays, none runs away even at full resonance / feedback on noise-like material
        double lv[6] = {}; bool ok = true;
        for (int fm = 0; fm < 6; ++fm) for (int hot = 0; hot < 2; ++hot) {
            auto r = std::make_unique<DigivertProcessor>(); r->setPlayHead(&hs); r->prepareToPlay(48000, 512);
            r->setParam(1, dv::FMACH, (float)fm); r->setParam(1, dv::FREQ, 70); r->setParam(1, dv::RESO, hot ? 127.0f : 64.0f); r->setParam(1, dv::FTYP, 90); r->setParam(1, dv::ASUS, 127);
            MidiBuffer m; m.addEvent(MidiMessage::noteOn(2, 60, 1.0f), 0); auto c = capture(*r, hs, 1.0, &m);
            float pk = 0; bool fin = true; for (int i = 0; i < c.getNumSamples(); ++i) { const float x = c.getSample(0, i); if (!std::isfinite(x)) fin = false; pk = std::max(pk, std::fabs(x)); }
            if (!fin || pk > 4.0f || pk < 1e-4f) ok = false;
            if (!hot) lv[fm] = rmsOf(c, 0, 24000);
            std::printf("  filter machine %d %s: peak %.3f\n", fm, hot ? "full reso" : "half reso", pk);
        }
        CHECK(ok, "all six filter machines play, stay finite and stay under +12 dBFS at full resonance/feedback");
        CHECK(std::fabs(lv[2] - lv[0]) > 1e-4 && std::fabs(lv[3] - lv[4]) > 1e-4, "the filter machines sound different from each other");
        // MEMORIZE snapshots are saved with the project
        {   auto r = std::make_unique<DigivertProcessor>(); r->setPlayHead(&hs); r->prepareToPlay(48000, 512);
            r->setParam(0, dv::TUNE, 4); r->memorizePattern(); r->setParam(0, dv::TUNE, -9); r->setParam(0, dv::FREQ, 11);
            MemoryBlock mb; r->getStateInformation(mb);
            auto q = std::make_unique<DigivertProcessor>(); q->setPlayHead(&hs); q->prepareToPlay(48000, 512); q->setStateInformation(mb.getData(), (int)mb.getSize());
            CHECK(q->hasMemo(), "the MEMORIZE snapshot reopens with the project");
            q->recallPage(0, dv::PG_SRC); CHECK(std::fabs(q->getParam(0, dv::TUNE) - 4) < 1e-4f && std::fabs(q->getParam(0, dv::FREQ) - 11) < 1e-4f, "recalling one page only restores that page");
            q->recallPattern(); CHECK(std::fabs(q->getParam(0, dv::FREQ) - 127) < 1e-4f, "RECALL restores the whole pattern"); }
    }
    // ---- stage 5.2: instrument editor, Recorder, track tools, transforms (each answers a common owner complaint)
    {
        Head hs; hs.playing = false;
        auto tmp = File::getSpecialLocation(File::tempDirectory).getChildFile("dv52"); tmp.deleteRecursively(); tmp.createDirectory();
        auto mk = [&] { auto r = std::make_unique<DigivertProcessor>(); r->setPlayHead(&hs); r->prepareToPlay(48000, 512); return r; };
        auto rmsOf = [](const AudioBuffer<float>& b, int a, int n) { double ss = 0; for (int i = a; i < a + n; ++i) ss += (double)b.getSample(0, i) * b.getSample(0, i); return std::sqrt(ss / n); };
        auto f1 = writeSine(tmp, "rr1.wav", 440), f2 = writeSine(tmp, "rr2.wav", 440), f3 = writeSine(tmp, "soft.wav", 330), f4 = writeSine(tmp, "hard.wav", 660);
        {   auto r = mk();
            r->newEmptyKit(0);
            CHECK(r->engine.machineOf(0) == dv::M_SUB && r->instSpec(0).zones.size() == dv::NUM_SUB, "NEW EMPTY KIT makes a Subtracks kit with 8 empty subtracks");
            CHECK(r->loadIntoSubtrack(0, 1, Array<File>{f1, f2}, false), "two files load into one subtrack");
            CHECK(r->instSpec(0).zones[1].layers.size() == 1 && r->instSpec(0).zones[1].layers[0].regs.size() == 2, "...as a round-robin pair in one layer");
            CHECK(r->loadIntoSubtrack(0, 2, Array<File>{f3, f4}, true) && r->instSpec(0).zones[2].layers.size() == 2
                  && r->instSpec(0).zones[2].layers[0].hi < r->instSpec(0).zones[2].layers[1].lo, "files as velocity layers split the range");
            MidiBuffer m; m.addEvent(MidiMessage::noteOn(1, dv::kSubNotes[1], 0.9f), 0); auto a = capture(*r, hs, 0.3, &m);
            MidiBuffer mo; mo.addEvent(MidiMessage::noteOff(1, dv::kSubNotes[1]), 0); capture(*r, hs, 1.5, &mo);
            auto spec = r->instSpec(0); for (auto& rg : spec.zones[1].layers[0].regs) rg.gainDb = -12.0f; spec.zones[1].layers[0].regs[0].tune = 0.5f; spec.loopRel = true;
            r->editInstrument(0, spec);
            MidiBuffer m2; m2.addEvent(MidiMessage::noteOn(1, dv::kSubNotes[1], 0.9f), 0); auto b = capture(*r, hs, 0.3, &m2);
            const double la = rmsOf(a, 2400, 4800), lb = rmsOf(b, 2400, 4800);
            std::printf("  per-sample level: 0 dB %.4f, -12 dB %.4f (%.1f dB)\n", la, lb, 20 * std::log10(lb / std::max(1e-9, la)));
            CHECK(la > 1e-3 && std::fabs(20 * std::log10(lb / la) + 12) < 1.5, "per-sample LEVEL in a round-robin set changes the level");
            MemoryBlock mb; r->getStateInformation(mb); auto q = mk(); q->setStateInformation(mb.getData(), (int)mb.getSize());
            auto qs = q->instSpec(0);
            CHECK(qs.loopRel && qs.zones.size() == dv::NUM_SUB && std::fabs(qs.zones[1].layers[0].regs[0].gainDb + 12) < 0.01f && std::fabs(qs.zones[1].layers[0].regs[0].tune - 0.5f) < 0.01f
                  && qs.zones[2].layers.size() == 2, "the edited kit (levels, tune, loop on release, empty subtracks) reopens with the project");
            auto sfz = tmp.getChildFile("kit.sfz"); CHECK(r->exportSfz(0, sfz) && sfz.loadFileAsString().contains("volume=-12"), "EXPORT SFZ writes the levels");
            // FX 1 only routing on a subtrack plays
            r->setSubParam(0, 1, dv::SROUT, 4); bool fin = true;
            MidiBuffer m3; m3.addEvent(MidiMessage::noteOn(1, dv::kSubNotes[1], 0.9f), 0); auto c = capture(*r, hs, 0.3, &m3);
            for (int i = 0; i < c.getNumSamples(); ++i) if (!std::isfinite(c.getSample(0, i))) fin = false;
            CHECK(fin && rmsOf(c, 2400, 4800) > 1e-3, "subtrack routed to FX 1 only is heard"); }
        // auto loop finds a clean loop in a steady tone (period 100 samples at 480 Hz)
        {   auto r = mk(); auto f = writeSine(tmp, "tone.wav", 480, 2.0); auto sp = r->sampleFor(f.getFullPathName());
            double ls = 0, le = 0; float xf = 0; const bool ok = sp && DigivertProcessor::findLoop(*sp, 0, sp->len(), ls, le, xf);
            const double per = 100.0, k = (le - ls) / per;
            std::printf("  auto loop: %.0f-%.0f (%.2f periods), xfade %.1f ms\n", ls, le, k, xf * 1000);
            CHECK(ok && std::fabs(k - std::round(k)) < 0.05 && le - ls > 1000, "AUTO LOOP lands on whole periods of a steady tone"); }
        // Recorder: internal tap (track 1 after its effects), and a threshold start that waits for sound
        {   auto r = mk(); r->rec.src = 5; r->rec.lenSteps = 4; r->rec.start = 0;
            CHECK(r->recArm(), "Recorder arms on a track source without any audio input");
            MidiBuffer m; m.addEvent(MidiMessage::noteOn(1, 60, 0.9f), 0); capture(*r, hs, 1.0, &m);
            float pk = 0; for (int i = 0; i < r->recLength(); ++i) pk = std::max(pk, std::fabs(r->recData(0)[(size_t)i]));
            std::printf("  recorder: %d samples, peak %.3f\n", r->recLength(), pk);
            CHECK(r->recState.load() == DigivertProcessor::RS_DONE && r->recLength() == 24001 && pk > 0.01f, "Recorder records track 1 for 4 steps at 120 BPM");
            r->rec.name = "dvtest"; CHECK(r->recSave(1, DigivertProcessor::RD_TRACK, 0, 100, 20000), "a trimmed recording lands on a track");
            CHECK(r->recState.load() == DigivertProcessor::RS_IDLE && r->engine.machineOf(1) == dv::M_SINGLE, "...as a Single Player sample");
            auto r2 = mk(); r2->rec.src = 4; r2->rec.start = 1; r2->rec.thrDb = -30; r2->rec.lenSteps = 2; r2->recArm();
            capture(*r2, hs, 0.3, nullptr); CHECK(r2->recState.load() == DigivertProcessor::RS_ARMED, "threshold start waits through silence");
            MidiBuffer m2; m2.addEvent(MidiMessage::noteOn(1, 60, 0.9f), 0); capture(*r2, hs, 0.5, &m2);
            float first = 0; for (int i = 0; i < 64; ++i) first = std::max(first, std::fabs(r2->recData(0)[(size_t)i]));
            CHECK(r2->recState.load() == DigivertProcessor::RS_DONE && first >= 0.0316f * 0.99f, "...and starts on the first sample over the threshold (the meter's line)");
            for (auto& f : File::getSpecialLocation(File::userDocumentsDirectory).getChildFile("Digivert/Recordings").findChildFiles(File::findFiles, false, "dvtest*")) f.deleteFile(); }
        // track swap / copy / paste
        {   auto r = mk(); r->setParam(0, dv::TUNE, 5); r->setParam(1, dv::TUNE, -3); r->uiPat.t[0].steps[2].kind = 1; r->uiPat.t[1].steps[2] = dv::Step(); r->patternChanged();
            CHECK(r->swapTracks(0, 1), "track swap runs");
            CHECK(std::fabs(r->getParam(1, dv::TUNE) - 5) < 1e-4f && std::fabs(r->getParam(0, dv::TUNE) + 3) < 1e-4f && r->uiPat.t[1].steps[2].kind == 1 && r->uiPat.t[0].steps[2].kind == 0, "swap moves sound and sequence");
            CHECK(!r->swapTracks(0, 9), "audio tracks don't swap with buses");
            r->setParam(2, dv::FREQ, 33); r->copyTrack(2); CHECK(r->pasteTrack(3) && std::fabs(r->getParam(3, dv::FREQ) - 33) < 1e-4f, "copy / paste track"); }
        // transforms and lock-on-all-trigs through the editor
        {   auto r = mk(); for (int s = 0; s < 16; s += 2) { r->uiPat.t[0].steps[s] = dv::Step(); r->uiPat.t[0].steps[s].kind = 1; } r->uiPat.t[0].length = 16; r->patternChanged();
            std::unique_ptr<AudioProcessorEditor> e(r->createEditor()); auto* de = dynamic_cast<DigivertEditor*>(e.get());
            de->selectTrackPublic(0); de->transform(0, true);
            bool inRange = true; for (int s = 0; s < 16; s += 2) { const int v = r->uiPat.t[0].steps[s].vel; if (v < 30 || v > 80) inRange = false; }
            CHECK(inRange, "random velocity stays inside its range");
            de->transform(5, true); CHECK(r->uiPat.t[0].steps[0].vel < r->uiPat.t[0].steps[14].vel, "velocity ramp up");
            de->lockAll(dv::FREQ, 33, true); int n = 0; for (int s = 0; s < 16; ++s) if (auto* lv = r->uiPat.t[0].steps[s].findLock(dv::FREQ)) if (std::fabs(*lv - 33) < 1e-4f) ++n;
            CHECK(n == 8, "lock a value on every trig of the track");
            de->clearParamLocks(dv::FREQ); n = 0; for (int s = 0; s < 16; ++s) if (r->uiPat.t[0].steps[s].findLock(dv::FREQ)) ++n;
            CHECK(n == 0, "clear one knob's locks on the track");
            de->transform(12, true); CHECK(r->uiPat.t[0].steps[1].kind == 1 && r->uiPat.t[0].steps[0].kind == 0, "shift trigs right");
            // the editor views render
            e->setSize(DigivertEditor::W, DigivertEditor::H);
            r->newEmptyKit(0); r->loadIntoSubtrack(0, 0, Array<File>{f3, f4}, true);
            de->showPanel(3); CHECK(de->panelView() == 3 && de->tools()->spec.subtracks, "instrument editor opens on the kit");
            de->tools()->zone = 0; de->tools()->layer = 1; de->tools()->reg = 0;
            auto img = e->createComponentSnapshot(e->getLocalBounds()); PNGImageFormat png; { auto f = outDir.getChildFile("ui_instrument.png"); f.deleteFile(); FileOutputStream os(f); png.writeImageToStream(img, os); }
            de->tools()->addLayer(); CHECK(r->instSpec(0).zones[0].layers.size() == 3, "+ LAYER adds a velocity layer");
            de->showPanel(4); CHECK(de->panelView() == 4, "the Recorder opens");
            img = e->createComponentSnapshot(e->getLocalBounds()); { auto f = outDir.getChildFile("ui_recorder.png"); f.deleteFile(); FileOutputStream os(f); png.writeImageToStream(img, os); }
            de->showPanel(-1); }
        tmp.deleteRecursively();
    }
    // every parameter has help text
    int missing = 0; for (int k = 0; k < dv::NUM_P; ++k) if ((k < dv::F1A || k > dv::F2H) && String(dv::kParams[k].help).isEmpty()) { std::printf("  no help: %s\n", dv::kParams[k].id); ++missing; }
    CHECK(missing == 0, "help text for every parameter");
    std::printf(failures ? "\n%d FAILURES\n" : "\nALL PASSED\n", failures);
    return failures ? 1 : 0;
}
