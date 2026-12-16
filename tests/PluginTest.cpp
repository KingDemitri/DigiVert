// Headless test: drives the real processor + editor without a DAW.
#include "../source/PluginProcessor.h"
#include "../source/PluginEditor.h"
#include <cstdio>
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

int main(int argc, char** argv) {
    createWindowManagerAtoms();
    ScopedJuceInitialiser_GUI gui;
    const File outDir(argc > 1 ? argv[1] : File::getCurrentWorkingDirectory().getFullPathName());
    Head head;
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
    // every parameter has help text
    int missing = 0; for (int k = 0; k < dv::NUM_P; ++k) if ((k < dv::F1A || k > dv::F2H) && String(dv::kParams[k].help).isEmpty()) { std::printf("  no help: %s\n", dv::kParams[k].id); ++missing; }
    CHECK(missing == 0, "help text for every parameter");
    std::printf(failures ? "\n%d FAILURES\n" : "\nALL PASSED\n", failures);
    return failures ? 1 : 0;
}
