#include "ToolPanel.h"
using namespace dv;
using IS = DigivertProcessor;

static const char* kRRNames[5] = {"FORWARD", "PING-PONG", "REVERSE", "RANDOM", "RANDOM NO REPEAT"};

ToolPanel::ToolPanel(DigivertEditor& e, DigivertProcessor& p) : ed(e), proc(p) {
    setOpaque(true);
    auto btn = [this](juce::TextButton& b, const char* tip, std::function<void()> f) { b.onClick = std::move(f); b.setTooltip(tip); addChildComponent(b); };
    btn(bBack, "Back to the track pages.", [this] { ed.showPanel(-1); });
    btn(bNewKit, "Start a blank Subtracks kit on this track: 8 empty subtracks to fill by dropping samples, SFZ files or folders on them.", [this] { proc.newEmptyKit(ed.selectedTrack()); reloadSpec(); ed.repaintAll(); });
    btn(bLoad, "Load an SFZ file or a folder of samples. On a Subtracks kit it goes into the selected subtrack only (its velocity layers and round robins come along); on a Multi Player it replaces the instrument.", [this] { chooseFiles(0); });
    btn(bExport, "Save this instrument as an SFZ file (with every layer, round robin, level, tune and loop), to use elsewhere or load again.", [this] { exportDialog(); });
    btn(bLoopRel, "LOOP ON RELEASE: looped samples keep looping while the release fades out, instead of playing on to the end after the key is let go.", [this] { spec.loopRel = !spec.loopRel; commit(); });
    btn(bFollow, "FOLLOW KEY: the editor jumps to the subtrack or zone of each note you play, so you can play and edit without hunting for it.", [this] { followKey = !followKey; refresh(); });
    btn(bAddLayer, "Add a velocity layer (up to 16). The velocity range is split again so every layer gets an equal share.", [this] { addLayer(); });
    btn(bDelLayer, "Remove the selected velocity layer.", [this] { removeLayer(); });
    btn(bSplit, "Share the velocity range out equally between the layers (softest layer first).", [this] { splitEvenly(); });
    btn(bAddRR, "Add samples to the selected layer. Several samples in one layer take turns (round robin) in the order set by RR MODE.", [this] { chooseFiles(1); });
    btn(bAddLayers, "Add each chosen file as its own velocity layer, softest first (sorted by name), and split the velocity range evenly.", [this] { chooseFiles(2); });
    btn(bDelReg, "Remove the selected sample from the layer.", [this] { removeSample(); });
    btn(bLoop, "Loop the selected sample between the two loop markers while the note is held.", [this] {
        if (auto* r = curReg()) { r->loop = !r->loop; if (r->loop && r->ls < 0 && wsmp) { const double en = r->en > 0 ? r->en : wsmp->len(); r->ls = r->st + (en - r->st) * 0.5; r->le = en; } commit(); } });
    btn(bAutoLoop, "Find a smooth loop near the end of the sample: the loop length that matches best, starting and ending on zero crossings, with a short crossfade.", [this] { autoLoop(); });
    btn(bSnap, "Markers snap to the nearest zero crossing while you drag them, so starts and loops don't click.", [this] { snapZero = !snapZero; refresh(); });
    btn(bFit, "Show the whole sample. Zoom with the mouse wheel over the waveform; drag the empty part to move along it.", [this] { viewA = 0; viewB = 1; repaint(); });
    // recorder
    btn(bToSampler, "Back to the Auto Sampler (sampling another instrument note by note).", [this] { ed.showPanel(2); });
    btn(bArm, "Arm the Recorder. It starts at once, when the level crosses THRESHOLD, or when FL starts playing (START).", [this] { if (!proc.recArm()) repaint(); });
    btn(bStop, "Stop recording (keeps what was recorded) or cancel an armed recording.", [this] { proc.recStop(); });
    btn(bDiscard, "Throw the recording away.", [this] { proc.recDiscard(); recTrim[0] = recTrim[1] = 0; });
    btn(bNorm, "NORMALIZE: raise the saved recording so its peak is at -1 dBFS. Off by default, so recordings keep their level.", [this] { proc.rec.normalize = !proc.rec.normalize; refresh(); });
    btn(bSaveTrack, "Save the trimmed recording and play it on the selected track (Single Player).", [this] { saveRec(IS::RD_TRACK); });
    btn(bSaveSub, "Save the trimmed recording into a subtrack of the selected track (SUBTRACK picks which; the track becomes a Subtracks kit if it isn't one).", [this] { saveRec(IS::RD_SUBTRACK); });
    btn(bSaveWt, "Turn the recording into a wavetable (the wavetable generator) and play it on the selected track with Wavefinder.", [this] { saveRec(IS::RD_WAVETABLE); });
    btn(bSavePool, "Save the recording into a free slot of the sample pool, for sample locks.", [this] { saveRec(IS::RD_POOL); });

    auto hk = [this](Knob& k, const char* name, float lo, float hi, float def, bool disc, std::function<float()> g, std::function<void(float)> s, std::function<juce::String(float)> f, const char* tip) {
        k.name = name; k.lo = lo; k.hi = hi; k.def = def; k.discrete = disc; k.get = std::move(g); k.set = std::move(s); k.fmt = std::move(f); k.setTooltip(tip); addChildComponent(k); };
    auto num = [](float v) { return juce::String((int)std::lround(v)); };
    hk(kLo, "VEL LO", 0, 127, 0, true, [this] { auto* L = curLayer(); return L ? (float)L->lo : 0.0f; }, [this](float v) { if (auto* L = curLayer()) { L->lo = (int)v; L->hi = std::max(L->hi, L->lo); commit(); } }, num,
       "The softest velocity this layer plays (type exact numbers by dragging slowly, Shift = fine).");
    hk(kHi, "VEL HI", 0, 127, 127, true, [this] { auto* L = curLayer(); return L ? (float)L->hi : 127.0f; }, [this](float v) { if (auto* L = curLayer()) { L->hi = (int)v; L->lo = std::min(L->lo, L->hi); commit(); } }, num,
       "The hardest velocity this layer plays.");
    hk(kRR, "RR MODE", 0, 4, 0, true, [this] { auto* L = curLayer(); return L ? (float)L->rr : 0.0f; }, [this](float v) { if (auto* L = curLayer()) { L->rr = (int)v; commit(); } },
       [](float v) { return juce::String(kRRNames[juce::jlimit(0, 4, (int)v)]); }, "Round robin: which sample of this layer plays next.");
    hk(kGain, "LEVEL", -24, 12, 0, false, [this] { auto* r = curReg(); return r ? r->gainDb : 0.0f; }, [this](float v) { if (auto* r = curReg()) { r->gainDb = v; commit(); } },
       [](float v) { return juce::String(v, 1) + " dB"; }, "Level of the selected sample, so round robins and layers can be evened out (a common Tonverk request).");
    hk(kTune, "TUNE", -24, 24, 0, false, [this] { auto* r = curReg(); return r ? r->tune : 0.0f; }, [this](float v) { if (auto* r = curReg()) { r->tune = v; commit(); } },
       [](float v) { return (v >= 0 ? "+" : "") + juce::String(v, 2) + " st"; }, "Tune of the selected sample in semitones (decimals are cents). Ctrl-drag snaps to whole semitones.");
    kTune.snap = 1;
    hk(kRoot, "ROOT KEY", 0, 127, 60, true, [this] { auto* r = curReg(); return r ? (float)r->root : 60.0f; }, [this](float v) { if (auto* r = curReg()) { r->root = (int)v; commit(); } },
       [](float v) { return juce::MidiMessage::getMidiNoteName((int)v, true, true, 4); }, "The note this sample was recorded at (Multi Player). C4 = middle C, which FL calls C5.");
    hk(kXf, "XFADE", 0, 100, 0, false, [this] { auto* r = curReg(); return r ? r->xf * 1000.0f : 0.0f; }, [this](float v) { if (auto* r = curReg()) { r->xf = v / 1000.0f; commit(); } },
       [](float v) { return juce::String((int)std::lround(v)) + " ms"; }, "Loop crossfade: blends the end of the loop into its start, so loops that don't match perfectly stop clicking.");
    // recorder knobs
    hk(kSrc, "SOURCE", 0, 16, 0, true, [this] { return (float)proc.rec.src; }, [this](float v) { proc.rec.src = (int)v; }, [](float v) { return DigivertProcessor::recSourceName((int)v); },
       "What to record: Digivert's audio input (stereo, left, right or a mono sum), the main mix, one track or one bus (after its effects).");
    hk(kLen, "LENGTH", 0, 128, 16, true, [this] { return (float)proc.rec.lenSteps; }, [this](float v) { proc.rec.lenSteps = (int)v; },
       [](float v) { return v < 1 ? juce::String("MAX") : juce::String((int)v) + " STEPS"; }, "How long to record, in 16th-note steps at FL's tempo. MAX = up to 6 minutes; press STOP to end earlier.");
    hk(kStart, "START", 0, 2, 1, true, [this] { return (float)proc.rec.start; }, [this](float v) { proc.rec.start = (int)v; },
       [](float v) { static const char* n[3] = {"AT ONCE", "THRESHOLD", "ON PLAY"}; return juce::String(n[juce::jlimit(0, 2, (int)v)]); },
       "When recording starts after ARM: at once, when the level first crosses THRESHOLD (the line on the meter), or when FL starts playing.");
    hk(kThr, "THRESHOLD", -60, 0, -40, false, [this] { return proc.rec.thrDb; }, [this](float v) { proc.rec.thrDb = v; }, [](float v) { return juce::String(v, 1) + " dB"; },
       "The level that starts the recording. The meter shows the same signal on the same scale, so it starts exactly when the bar reaches the line.");
    hk(kSub, "SUBTRACK", 0, 7, 0, true, [this] { return (float)recSub; }, [this](float v) { recSub = (int)v; }, [](float v) { return juce::String((int)v + 1); },
       "Which subtrack SAVE TO SUBTRACK fills.");
    recName.setText(proc.rec.name, false); recName.onTextChange = [this] { proc.rec.name = recName.getText(); };
    recName.setTooltip("The file name for the recording (Documents/Digivert/Recordings).");
    addChildComponent(recName);
    for (auto* b : {&bLoopRel, &bFollow, &bLoop, &bSnap, &bNorm}) b->setClickingTogglesState(false);
    startTimerHz(15);
}

void ToolPanel::setView(int v) {
    cur = v;
    if (v == V_INST) reloadSpec();
    refresh(); repaint();
}

void ToolPanel::reloadSpec() {
    specTrack = ed.selectedTrack();
    spec = specTrack >= 0 && specTrack < 8 ? proc.instSpec(specTrack) : DigivertProcessor::InstSpec();
    if (specTrack >= 0 && specTrack < 8 && proc.engine.machineOf(specTrack) == M_SUB) spec.subtracks = true;
    if (spec.subtracks) while ((int)spec.zones.size() < NUM_SUB) { DigivertProcessor::ZoneSpec z; z.root = kSubNotes[spec.zones.size()]; z.layers.push_back({}); spec.zones.push_back(z); }
    for (auto& z : spec.zones) std::stable_sort(z.layers.begin(), z.layers.end(), [](const auto& a, const auto& b) { return a.lo < b.lo; });
    zone = juce::jlimit(0, std::max(0, (int)spec.zones.size() - 1), zone);
    if (auto* z = curZone()) layer = juce::jlimit(0, std::max(0, (int)z->layers.size() - 1), layer); else layer = 0;
    if (auto* L = curLayer()) reg = juce::jlimit(0, std::max(0, (int)L->regs.size() - 1), reg); else reg = 0;
    refresh();
}

void ToolPanel::commit() {
    if (specTrack < 0 || specTrack >= 8) return;
    if (spec.zones.empty()) { DigivertProcessor::ZoneSpec z; z.root = 60; z.layers.push_back({}); spec.zones.push_back(z); }
    proc.editInstrument(specTrack, spec);
    refresh(); repaint();
}

void ToolPanel::addLayer() {
    if (spec.zones.empty()) { DigivertProcessor::ZoneSpec z; z.root = spec.subtracks ? kSubNotes[0] : 60; spec.zones.push_back(z); zone = 0; }
    auto* z = curZone(); if (!z || z->layers.size() >= 16) return;
    z->layers.push_back({}); layer = (int)z->layers.size() - 1; reg = 0;
    splitEvenly();
}
void ToolPanel::removeLayer() {
    auto* z = curZone(); if (!z || z->layers.empty()) return;
    z->layers.erase(z->layers.begin() + layer);
    if (z->layers.empty()) z->layers.push_back({});
    layer = juce::jlimit(0, (int)z->layers.size() - 1, layer); reg = 0;
    splitEvenly();
}
void ToolPanel::splitEvenly() {
    auto* z = curZone(); if (!z) return;
    const int n = (int)z->layers.size();
    for (int i = 0; i < n; ++i) { auto& L = z->layers[(size_t)i]; L.lo = i == 0 ? 0 : (int)std::lround(127.0 * i / n) + 1; L.hi = (int)std::lround(127.0 * (i + 1) / n); }
    commit();
}
void ToolPanel::removeSample() {
    auto* L = curLayer(); if (!L || L->regs.empty()) return;
    L->regs.erase(L->regs.begin() + reg); reg = juce::jlimit(0, std::max(0, (int)L->regs.size() - 1), reg);
    commit();
}
void ToolPanel::addFiles(const juce::Array<juce::File>& files, bool asLayers) {
    juce::Array<juce::File> list;
    for (auto& f : files) {
        if (f.isDirectory()) { DigivertProcessor::InstSpec s; if (proc.specFromFile(f, s)) for (auto& z : s.zones) for (auto& L : z.layers) for (auto& r : L.regs) list.add(juce::File(r.path)); }
        else if (f.hasFileExtension(".wav;.aif;.aiff;.flac")) list.add(f);
    }
    if (list.isEmpty()) return;
    if (spec.zones.empty()) { DigivertProcessor::ZoneSpec z; z.root = spec.subtracks ? kSubNotes[0] : 60; z.layers.push_back({}); spec.zones.push_back(z); zone = 0; layer = 0; }
    auto* z = curZone(); if (!z) return;
    if (z->layers.empty()) z->layers.push_back({});
    const int root = spec.subtracks ? 60 : z->root;   // subtracks play samples at their own pitch (NOTE transposes)
    auto mk = [root](const juce::File& f) { DigivertProcessor::RegSpec r; r.path = f.getFullPathName(); r.root = root; return r; };
    if (asLayers) {
        // an empty single layer is replaced rather than kept as a silent layer
        if (z->layers.size() == 1 && z->layers[0].regs.empty()) z->layers.clear();
        for (auto& f : list) { if (z->layers.size() >= 16) break; DigivertProcessor::LayerSpec L; L.regs.push_back(mk(f)); z->layers.push_back(L); }
        layer = (int)z->layers.size() - 1; reg = 0;
        splitEvenly();
        return;
    }
    auto* L = curLayer(); if (!L) return;
    for (auto& f : list) L->regs.push_back(mk(f));
    reg = (int)L->regs.size() - 1;
    commit();
}

bool ToolPanel::autoLoop() {
    auto* r = curReg(); if (!r || !wsmp) return false;
    double ls = 0, le = 0; float xf = 0;
    if (!DigivertProcessor::findLoop(*wsmp, r->st, r->en > 0 ? r->en : wsmp->len(), ls, le, xf)) { proc.asStatus = "No smooth loop found in this sample: set the loop markers by hand."; repaint(); return false; }
    r->ls = ls; r->le = le; r->xf = xf; r->loop = true; commit();
    return true;
}

void ToolPanel::chooseFiles(int mode) {
    const bool dirs = mode == 0;
    chooser = std::make_unique<juce::FileChooser>(mode == 0 ? "Load an SFZ file or a folder of samples" : "Add samples", juce::File(), dirs ? "*.sfz;*.wav;*.aif;*.aiff;*.flac" : "*.wav;*.aif;*.aiff;*.flac");
    const int fl = juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles | (dirs ? juce::FileBrowserComponent::canSelectDirectories : 0) | (dirs ? 0 : juce::FileBrowserComponent::canSelectMultipleItems);
    juce::Component::SafePointer<ToolPanel> sp(this);
    chooser->launchAsync(fl, [sp, mode](const juce::FileChooser& fc) { if (sp) sp->chooserDone(mode, fc.getResults()); });
}
void ToolPanel::chooserDone(int mode, const juce::Array<juce::File>& res) {
    if (res.isEmpty()) return;
    const int t = ed.selectedTrack(); if (t < 0 || t >= 8) return;
    if (mode == 0) {
        if (spec.subtracks) proc.loadIntoSubtrack(t, zone, res, false);
        else proc.loadInstrument(t, res[0]);
        reloadSpec(); ed.repaintAll(); repaint(); return;
    }
    if (mode == 3) { proc.exportSfz(t, res[0].withFileExtension("sfz")); return; }
    addFiles(res, mode == 2);
}
void ToolPanel::exportDialog() {
    chooser = std::make_unique<juce::FileChooser>("Export SFZ", juce::File::getSpecialLocation(juce::File::userDocumentsDirectory).getChildFile(spec.name.isEmpty() ? juce::String("Instrument") : spec.name).withFileExtension("sfz"), "*.sfz");
    juce::Component::SafePointer<ToolPanel> sp(this);
    chooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::warnAboutOverwriting, [sp](const juce::FileChooser& fc) { if (sp) sp->chooserDone(3, fc.getResults()); });
}
void ToolPanel::saveRec(int dest) {
    const int len = proc.recLength();
    const int a = juce::jlimit(0, std::max(0, len - 2), recTrim[0]), b = recTrim[1] > a ? recTrim[1] : len;
    if (proc.recSave(ed.selectedTrack(), dest, recSub, a, b)) { recTrim[0] = recTrim[1] = 0; ed.repaintAll(); }
    repaint();
}

void ToolPanel::filesDropped(const juce::StringArray& names, int x, int y) {
    dropHi = false; repaint();
    juce::Array<juce::File> fs; for (auto& n : names) fs.add(juce::File(n));
    if (cur != V_INST || fs.isEmpty()) return;
    const int t = ed.selectedTrack(); if (t < 0 || t >= 8) return;
    bool onBox = false;
    if (spec.subtracks) for (int i = 0; i < NUM_SUB; ++i) if (zoneRect(i).contains(x, y)) { zone = i; layer = 0; reg = 0; onBox = true; break; }
    const bool instrument = fs.size() == 1 && (fs[0].isDirectory() || fs[0].hasFileExtension("sfz"));
    if (instrument) { chooserDone(0, fs); return; }
    // on a subtrack box: the files become that subtrack (round robin); anywhere else: added to the selected layer
    if (onBox) { proc.loadIntoSubtrack(t, zone, fs, false); reloadSpec(); ed.repaintAll(); return; }
    addFiles(fs, false);
}

// ---------------- geometry / helpers ----------------
juce::Rectangle<int> ToolPanel::zoneRect(int i) const {
    if (spec.subtracks) return {10 + i * 118, 52, 112, 40};
    const float w = 940.0f / 128.0f; return {10 + (int)std::floor(i * w), 52, std::max(1, (int)std::floor((i + 1) * w) - (int)std::floor(i * w)), 40};
}
double ToolPanel::xToPos(int x, juce::Rectangle<int> r, int len) const {
    const double f = juce::jlimit(0.0, 1.0, (double)(x - r.getX()) / std::max(1, r.getWidth()));
    return (viewA + f * (viewB - viewA)) * len;
}
int ToolPanel::posToX(double pos, juce::Rectangle<int> r, int len) const {
    if (len <= 0) return r.getX();
    return r.getX() + (int)std::lround((pos / len - viewA) / std::max(1e-9, viewB - viewA) * r.getWidth());
}
int ToolPanel::markerAt(int x) const {
    const auto r = cur == V_INST ? waveArea() : recWave();
    if (cur == V_REC) { const int len = proc.recLength(); if (len <= 0) return -1;
        const int xa = posToX(recTrim[0], r, len), xb = posToX(recTrim[1] > 0 ? recTrim[1] : len, r, len);
        if (std::abs(x - xa) < 7) return 0; if (std::abs(x - xb) < 7) return 1; return -1; }
    auto* self = const_cast<ToolPanel*>(this); auto* rg = self->curReg(); if (!rg || !wsmp) return -1;
    const int len = wsmp->len(); const double en = rg->en > 0 ? rg->en : len;
    const double m[4] = {rg->st, en, rg->ls, rg->le};
    int best = -1, bd = 8;
    for (int i = 0; i < 4; ++i) { if (i >= 2 && (!rg->loop || m[i] < 0)) continue; const int d = std::abs(x - posToX(m[i], r, len)); if (d < bd) { bd = d; best = i; } }
    return best;
}

void ToolPanel::refresh() {
    const bool in = cur == V_INST, rc = cur == V_REC;
    for (auto* b : {&bBack, &bNewKit, &bLoad, &bExport, &bLoopRel, &bFollow, &bAddLayer, &bDelLayer, &bSplit, &bAddRR, &bAddLayers, &bDelReg, &bLoop, &bAutoLoop, &bSnap, &bFit}) b->setVisible(in);
    for (auto* k : {&kLo, &kHi, &kRR, &kGain, &kTune, &kXf}) k->setVisible(in);
    kRoot.setVisible(in && !spec.subtracks);
    for (auto* b : {&bToSampler, &bArm, &bStop, &bDiscard, &bNorm, &bSaveTrack, &bSaveSub, &bSaveWt, &bSavePool}) b->setVisible(rc);
    for (auto* k : {&kSrc, &kLen, &kStart, &kThr, &kSub}) k->setVisible(rc);
    recName.setVisible(rc);
    bBack.setVisible(true);
    auto tog = [](juce::TextButton& b, bool on) { b.setColour(juce::TextButton::buttonColourId, on ? pal::accent.withAlpha(0.8f) : pal::panel2); };
    tog(bLoopRel, spec.loopRel); tog(bFollow, followKey); tog(bSnap, snapZero); tog(bNorm, proc.rec.normalize);
    if (auto* r = curReg()) tog(bLoop, r->loop); else tog(bLoop, false);
    // layout
    bBack.setBounds(860, 6, 90, 32);
    if (in) {
        bNewKit.setBounds(330, 6, 130, 32); bLoad.setBounds(466, 6, 150, 32); bExport.setBounds(622, 6, 100, 32); bFollow.setBounds(728, 6, 126, 32);
        bLoopRel.setBounds(10, 100, 150, 22);
        bAddLayer.setBounds(10, 400, 80, 28); bDelLayer.setBounds(96, 400, 80, 28); bSplit.setBounds(182, 400, 110, 28);
        kLo.setBounds(300, 340, 76, 100); kHi.setBounds(382, 340, 76, 100);
        bAddRR.setBounds(490, 400, 110, 28); bAddLayers.setBounds(606, 400, 120, 28); bDelReg.setBounds(732, 400, 80, 28);
        kRR.setBounds(490, 290, 140, 104); kGain.setBounds(636, 290, 76, 104); kTune.setBounds(716, 290, 76, 104); kRoot.setBounds(796, 290, 76, 104); kXf.setBounds(876, 290, 76, 104);
        bLoop.setBounds(10, 646, 80, 30); bAutoLoop.setBounds(96, 646, 100, 30); bSnap.setBounds(202, 646, 120, 30); bFit.setBounds(328, 646, 90, 30);
    }
    if (rc) {
        bToSampler.setBounds(10, 6, 130, 32);
        kSrc.setBounds(10, 46, 170, 110); kLen.setBounds(186, 46, 110, 110); kStart.setBounds(302, 46, 120, 110); kThr.setBounds(428, 46, 110, 110);
        bNorm.setBounds(560, 84, 110, 32); recName.setBounds(680, 84, 200, 32);
        bArm.setBounds(10, 170, 120, 40); bStop.setBounds(136, 170, 100, 40); bDiscard.setBounds(242, 170, 100, 40);
        bSaveTrack.setBounds(10, 600, 150, 36); bSaveSub.setBounds(166, 600, 170, 36); kSub.setBounds(342, 572, 100, 100); bSaveWt.setBounds(450, 600, 170, 36); bSavePool.setBounds(626, 600, 150, 36);
        const int st = proc.recState.load();
        bArm.setEnabled(st == IS::RS_IDLE || st == IS::RS_DONE); bStop.setEnabled(st == IS::RS_ARMED || st == IS::RS_REC);
        const bool done = st == IS::RS_DONE && proc.recLength() > 16;
        for (auto* b : {&bDiscard, &bSaveTrack, &bSaveSub, &bSaveWt, &bSavePool}) b->setEnabled(done);
        bArm.setButtonText(st == IS::RS_ARMED ? "ARMED..." : st == IS::RS_REC ? "RECORDING" : "ARM");
    }
}

void ToolPanel::timerCallback() {
    if (!isVisible()) return;
    if (cur == V_INST) {
        if (ed.selectedTrack() != specTrack) reloadSpec();
        if (followKey && specTrack >= 0 && specTrack < 8) { const int z = proc.engine.lastZone[specTrack].load(); if (z >= 0 && z != zone && z < (int)spec.zones.size()) { zone = z; layer = 0; reg = 0; refresh(); } }
    } else refresh();
    repaint();
}

// ---------------- painting ----------------
void ToolPanel::drawWave(juce::Graphics& g, juce::Rectangle<int> r, const float* L, const float* R, int len) {
    g.setColour(pal::panel); g.fillRect(r);
    if (len <= 0 || !L) return;
    g.setColour(pal::sel.withAlpha(0.8f));
    const double a = viewA * len, b = viewB * len, per = (b - a) / r.getWidth();
    for (int x = 0; x < r.getWidth(); ++x) {
        const int i0 = (int)(a + x * per), i1 = std::max(i0 + 1, (int)(a + (x + 1) * per));
        float lo = 0, hi = 0;
        for (int i = std::max(0, i0); i < std::min(len, i1); i += std::max(1, (i1 - i0) / 64)) { const float v = R ? 0.5f * (L[i] + R[i]) : L[i]; lo = std::min(lo, v); hi = std::max(hi, v); }
        const float cy = r.getCentreY(), h = r.getHeight() * 0.48f;
        g.drawVerticalLine(r.getX() + x, cy - hi * h, cy - lo * h + 1);
    }
}

void ToolPanel::paint(juce::Graphics& g) {
    g.fillAll(pal::bg);
    g.setFont(juce::FontOptions(15.0f, juce::Font::bold));
    const int t = ed.selectedTrack();
    if (cur == V_INST) {
        g.setColour(pal::text);
        const bool sub = spec.subtracks;
        g.drawText((sub ? "SUBTRACKS KIT" : "MULTI PLAYER") + juce::String(" - TRACK ") + juce::String(t + 1) + (spec.name.isNotEmpty() ? ": " + spec.name : juce::String()), 10, 6, 316, 32, juce::Justification::centredLeft);
        if (t >= 8 || (!sub && spec.zones.empty() && proc.engine.machineOf(t) != M_MULTI)) {
            g.setColour(pal::dim); g.drawText("Pick an audio track with the Multi Player or Subtracks machine, or press NEW EMPTY KIT.", 10, 120, 940, 30, juce::Justification::centredLeft);
        }
        // zones
        if (sub) for (int i = 0; i < NUM_SUB; ++i) {
            auto r = zoneRect(i); const auto& z = spec.zones[(size_t)i]; int n = 0; for (auto& L : z.layers) n += (int)L.regs.size();
            g.setColour(i == zone ? pal::accent.withAlpha(0.85f) : pal::panel2); g.fillRoundedRectangle(r.toFloat(), 4);
            g.setColour(pal::text); g.setFont(juce::FontOptions(13.0f, juce::Font::bold));
            g.drawText("SUB " + juce::String(i + 1), r.withHeight(20), juce::Justification::centred);
            g.setFont(juce::FontOptions(11.0f)); g.drawText(n == 0 ? juce::String("empty - drop here") : juce::String((int)z.layers.size()) + " LAYER" + (z.layers.size() > 1 ? "S, " : ", ") + juce::String(n) + " SMP", r.withTrimmedTop(20), juce::Justification::centred);
        } else {
            for (int k = 0; k < 128; ++k) { auto r = zoneRect(k); const int pc = k % 12; const bool black = pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10;
                g.setColour(black ? juce::Colour(0xff3a3d44) : juce::Colour(0xffb8bcc4)); g.fillRect(r.reduced(0, black ? 6 : 0)); }
            for (int i = 0; i < (int)spec.zones.size(); ++i) { auto r = zoneRect(spec.zones[(size_t)i].root);
                g.setColour(i == zone ? pal::accent : pal::sel); g.fillRect(r.withTrimmedTop(28)); }
            g.setColour(pal::dim); g.setFont(juce::FontOptions(11.0f));
            for (int c = 0; c < 11; ++c) g.drawText("C" + juce::String(c - 1), zoneRect(c * 12).withWidth(30).translated(0, 40).withHeight(14), juce::Justification::left);
        }
        g.setColour(pal::dim); g.setFont(juce::FontOptions(12.0f));
        if (auto* z = curZone()) g.drawText((sub ? "SUBTRACK " + juce::String(zone + 1) : "ZONE " + juce::MidiMessage::getMidiNoteName(z->root, true, true, 4)) + ": VELOCITY LAYERS", 170, 100, 290, 22, juce::Justification::centredLeft);
        g.drawText("SAMPLES IN THE SELECTED LAYER", 490, 100, 300, 22, juce::Justification::centredLeft);
        // velocity bar: each layer is a coloured segment with its numbers printed (the hardware's zones were hard to read)
        auto vb = velBar(); g.setColour(pal::panel); g.fillRect(vb);
        if (auto* z = curZone()) {
            for (int i = 0; i < (int)z->layers.size(); ++i) { const auto& L = z->layers[(size_t)i];
                const int x0 = vb.getX() + L.lo * vb.getWidth() / 128, x1 = vb.getX() + (L.hi + 1) * vb.getWidth() / 128;
                g.setColour((i == layer ? pal::accent : pal::sel).withAlpha(i == layer ? 0.85f : 0.45f)); g.fillRect(x0 + 1, vb.getY() + 2, std::max(1, x1 - x0 - 2), vb.getHeight() - 4);
                g.setColour(pal::text); g.setFont(juce::FontOptions(11.0f)); if (x1 - x0 > 30) g.drawText(juce::String(L.lo) + "-" + juce::String(L.hi), x0, vb.getY(), x1 - x0, vb.getHeight(), juce::Justification::centred); }
            for (int i = 0; i < (int)z->layers.size() && i < 10; ++i) { const auto& L = z->layers[(size_t)i]; auto r = layerRow(i);
                g.setColour(i == layer ? pal::panel2.brighter(0.3f) : pal::panel); g.fillRect(r);
                g.setColour(pal::text); g.setFont(juce::FontOptions(12.0f));
                g.drawText("LAYER " + juce::String(i + 1) + "   VEL " + juce::String(L.lo) + "-" + juce::String(L.hi) + "   " + juce::String((int)L.regs.size()) + " SAMPLE" + (L.regs.size() == 1 ? "" : "S") + (L.regs.size() > 1 ? "   RR " + juce::String(kRRNames[juce::jlimit(0, 4, L.rr)]) : juce::String()),
                           r.reduced(6, 0), juce::Justification::centredLeft); }
            if (z->layers.size() > 10) { g.setColour(pal::dim); g.drawText("+" + juce::String((int)z->layers.size() - 10) + " more (click the velocity bar)", layerRow(10), juce::Justification::centredLeft); }
        }
        if (auto* L = curLayer()) for (int i = 0; i < (int)L->regs.size() && i < 7; ++i) { const auto& rs = L->regs[(size_t)i]; auto r = regRow(i);
            g.setColour(i == reg ? pal::panel2.brighter(0.3f) : pal::panel); g.fillRect(r);
            g.setColour(pal::text); g.setFont(juce::FontOptions(12.0f));
            g.drawText(juce::File(rs.path).getFileName(), r.reduced(6, 0).withTrimmedRight(170), juce::Justification::centredLeft);
            g.setColour(pal::dim); g.drawText(juce::String(rs.gainDb, 1) + " dB  " + (rs.tune >= 0 ? "+" : "") + juce::String(rs.tune, 2) + " st" + (rs.loop ? "  LOOP" : ""), r.reduced(6, 0), juce::Justification::centredRight); }
        // waveform of the selected sample, with START / END / LOOP markers
        auto wr = waveArea();
        auto* rg = curReg();
        if (rg && rg->path != wpath) { wpath = rg->path; wsmp = proc.sampleFor(wpath); viewA = 0; viewB = 1; }
        if (!rg) { wsmp = nullptr; wpath.clear(); }
        drawWave(g, wr, wsmp ? wsmp->L.data() : nullptr, wsmp && !wsmp->R.empty() ? wsmp->R.data() : nullptr, wsmp ? wsmp->len() : 0);
        if (rg && wsmp) {
            const int len = wsmp->len(); const double en = rg->en > 0 ? rg->en : len;
            auto mk = [&](double pos, juce::Colour c, const char* lab) { const int x = posToX(pos, wr, len); if (x < wr.getX() - 1 || x > wr.getRight() + 1) return;
                g.setColour(c); g.drawVerticalLine(x, (float)wr.getY(), (float)wr.getBottom()); g.setFont(juce::FontOptions(10.0f));
                const bool left = x > wr.getRight() - 44; g.drawText(lab, left ? x - 42 : x + 2, wr.getY(), 40, 12, left ? juce::Justification::right : juce::Justification::left); };
            if (rg->loop && rg->ls >= 0) { const int x0 = posToX(rg->ls, wr, len), x1 = posToX(rg->le > 0 ? rg->le : en, wr, len);
                g.setColour(pal::play.withAlpha(0.15f)); g.fillRect(juce::Rectangle<int>(x0, wr.getY(), x1 - x0, wr.getHeight()).getIntersection(wr));
                mk(rg->ls, pal::play, "LOOP"); mk(rg->le > 0 ? rg->le : en, pal::play, "L.END"); }
            mk(rg->st, pal::lock, "START"); mk(en, pal::note, "END");
            g.setColour(pal::dim); g.setFont(juce::FontOptions(11.0f));
            g.drawText(juce::String(len / wsmp->sr, 2) + " s   zoom " + juce::String(1.0 / std::max(1e-6, viewB - viewA), 1) + "x   (wheel = zoom, drag empty part = move, drag a marker = set it)", 430, 646, 520, 30, juce::Justification::centredLeft);
        }
    } else if (cur == V_REC) {
        g.setColour(pal::text); g.drawText("RECORDER - into track " + juce::String(t + 1), 150, 6, 400, 32, juce::Justification::centredLeft);
        // meter with the threshold on the same dB scale as the trigger
        auto m = meterRect(); g.setColour(pal::panel); g.fillRect(m);
        auto dbX = [&](float db) { return m.getX() + (int)std::lround((juce::jlimit(-60.0f, 0.0f, db) + 60.0f) / 60.0f * m.getWidth()); };
        const float lv = proc.recMeter.load();
        g.setColour(lv > -1.0f ? pal::note : pal::play); g.fillRect(m.getX(), m.getY() + 3, dbX(lv) - m.getX(), m.getHeight() - 6);
        if (proc.rec.start == 1) { g.setColour(pal::lock); g.fillRect(dbX(proc.rec.thrDb) - 1, m.getY() - 4, 3, m.getHeight() + 8); }
        g.setColour(pal::dim); g.setFont(juce::FontOptions(10.0f));
        for (int d = -60; d <= 0; d += 12) g.drawText(juce::String(d), dbX((float)d) - 14, m.getBottom() + 2, 28, 12, juce::Justification::centred);
        g.setColour(pal::dim); g.setFont(juce::FontOptions(11.0f)); g.drawText(juce::String("INPUT LEVEL") + (proc.rec.start == 1 ? "  (yellow line = THRESHOLD: recording starts when the bar reaches it)" : ""), m.getX(), m.getY() - 18, 600, 14, juce::Justification::left);
        const int st = proc.recState.load();
        g.setFont(juce::FontOptions(13.0f)); g.setColour(pal::text);
        g.drawText(st == IS::RS_ARMED ? "Waiting for the start..." : st == IS::RS_REC ? "Recording " + juce::String((int)(proc.recProgress.load() * 100)) + "%" :
                   st == IS::RS_DONE ? "Done. Set the trim markers, then save." : "Pick a source and press ARM.", 360, 170, 590, 40, juce::Justification::centredLeft);
        const int len = proc.recLength(); auto wr = recWave();
        const bool showData = st == IS::RS_DONE || st == IS::RS_REC;
        drawWave(g, wr, showData && len > 0 ? proc.recData(0).data() : nullptr, showData && len > 0 && !proc.recIsMono() ? proc.recData(1).data() : nullptr, showData ? len : 0);
        if (st == IS::RS_DONE && len > 0) {
            const int xa = posToX(recTrim[0], wr, len), xb = posToX(recTrim[1] > 0 ? recTrim[1] : len, wr, len);
            g.setColour(juce::Colours::black.withAlpha(0.45f)); g.fillRect(juce::Rectangle<int>(wr.getX(), wr.getY(), xa - wr.getX(), wr.getHeight()).getIntersection(wr)); g.fillRect(juce::Rectangle<int>(xb, wr.getY(), wr.getRight() - xb, wr.getHeight()).getIntersection(wr));
            g.setColour(pal::lock); g.drawVerticalLine(xa, (float)wr.getY(), (float)wr.getBottom()); g.setColour(pal::note); g.drawVerticalLine(xb, (float)wr.getY(), (float)wr.getBottom());
            g.setColour(pal::dim); g.setFont(juce::FontOptions(11.0f));
            g.drawText(juce::String((((recTrim[1] > 0 ? recTrim[1] : len) - recTrim[0])) / proc.recSampleRate(), 2) + " s kept   zoom " + juce::String(1.0 / std::max(1e-6, viewB - viewA), 1) + "x   (wheel = zoom, drag the markers to trim, double-click = zoom fit)", 10, 564, 940, 18, juce::Justification::centredLeft);
        }
    }
    if (proc.asStatus.isNotEmpty() && cur == V_REC) { g.setColour(pal::dim); g.setFont(juce::FontOptions(12.0f)); g.drawText(proc.asStatus, 10, 660, 940, 30, juce::Justification::centredLeft); }
}
void ToolPanel::paintOverChildren(juce::Graphics& g) {
    if (!dropHi) return;
    g.setColour(pal::accent.withAlpha(0.15f)); g.fillRect(getLocalBounds()); g.setColour(pal::accent); g.drawRect(getLocalBounds(), 3);
}

// ---------------- mouse ----------------
void ToolPanel::mouseDown(const juce::MouseEvent& e) {
    proc.noteUserActivity();
    const auto p = e.getPosition(); drag = -1; dragVel = -1;
    if (cur == V_INST) {
        if (spec.subtracks) { for (int i = 0; i < NUM_SUB; ++i) if (zoneRect(i).contains(p)) { zone = i; layer = 0; reg = 0; refresh(); repaint(); return; } }
        else if (p.y >= 52 && p.y < 92 && !spec.zones.empty()) {   // nearest zone root to the key clicked
            int k = 0; for (int i = 0; i < 128; ++i) if (zoneRect(i).contains(p)) k = i;
            int best = 0; for (int i = 0; i < (int)spec.zones.size(); ++i) if (std::abs(spec.zones[(size_t)i].root - k) < std::abs(spec.zones[(size_t)best].root - k)) best = i;
            zone = best; layer = 0; reg = 0; refresh(); repaint(); return;
        }
        if (auto* z = curZone()) {
            auto vb = velBar();
            if (vb.expanded(0, 4).contains(p)) {
                const int v = juce::jlimit(0, 127, (p.x - vb.getX()) * 128 / vb.getWidth());
                for (int i = 0; i + 1 < (int)z->layers.size(); ++i) { const int bx = vb.getX() + (z->layers[(size_t)i].hi + 1) * vb.getWidth() / 128; if (std::abs(bx - p.x) < 6) { dragVel = i; return; } }
                for (int i = 0; i < (int)z->layers.size(); ++i) if (v >= z->layers[(size_t)i].lo && v <= z->layers[(size_t)i].hi) { layer = i; reg = 0; }
                refresh(); repaint(); return;
            }
            for (int i = 0; i < (int)z->layers.size() && i < 10; ++i) if (layerRow(i).contains(p)) { layer = i; reg = 0; refresh(); repaint(); return; }
        }
        if (auto* L = curLayer()) for (int i = 0; i < (int)L->regs.size() && i < 7; ++i) if (regRow(i).contains(p)) { reg = i; refresh(); repaint(); return; }
        if (waveArea().contains(p) && wsmp) { drag = markerAt(p.x); if (drag < 0) { drag = 9; panX = p.x; panA = viewA; panB = viewB; } }
    } else if (cur == V_REC) {
        if (recWave().contains(p) && proc.recState.load() == IS::RS_DONE) { drag = markerAt(p.x); if (drag < 0) { drag = 9; panX = p.x; panA = viewA; panB = viewB; } }
    }
}
void ToolPanel::mouseDrag(const juce::MouseEvent& e) {
    const auto p = e.getPosition();
    if (cur == V_INST && dragVel >= 0) {
        if (auto* z = curZone()) { auto& A = z->layers[(size_t)dragVel]; auto& B = z->layers[(size_t)dragVel + 1]; auto vb = velBar();
            const int v = juce::jlimit(A.lo, std::max(A.lo, B.hi - 1), (p.x - vb.getX()) * 128 / vb.getWidth() - 1); A.hi = v; B.lo = v + 1; repaint(); }
        return;
    }
    if (drag == 9) {   // move the view
        const auto r = cur == V_INST ? waveArea() : recWave(); const double w = panB - panA, d = -(double)(p.x - panX) / r.getWidth() * w;
        viewA = juce::jlimit(0.0, 1.0 - w, panA + d); viewB = viewA + w; repaint(); return;
    }
    if (drag < 0) return;
    if (cur == V_REC) { const int len = proc.recLength(); const int pos = (int)xToPos(p.x, recWave(), len);
        if (drag == 0) recTrim[0] = juce::jlimit(0, std::max(0, (recTrim[1] > 0 ? recTrim[1] : len) - 16), pos); else recTrim[1] = juce::jlimit(recTrim[0] + 16, len, pos);
        repaint(); return; }
    auto* rg = curReg(); if (!rg || !wsmp) return;
    const int len = wsmp->len(); double pos = juce::jlimit(0.0, (double)len, xToPos(p.x, waveArea(), len));
    if (snapZero) pos = DigivertProcessor::nearestZero(*wsmp, pos, std::max(16, (int)(len * (viewB - viewA) / 200)));
    const double en = rg->en > 0 ? rg->en : len;
    switch (drag) {
        case 0: rg->st = std::min(pos, en - 32); break;
        case 1: rg->en = std::max(pos, rg->st + 32); break;
        case 2: rg->ls = juce::jlimit(rg->st, (rg->le > 0 ? rg->le : en) - 32, pos); break;
        case 3: rg->le = juce::jlimit(rg->ls + 32, en, pos); break;
        default: break;
    }
    repaint();
}
void ToolPanel::mouseUp(const juce::MouseEvent&) {
    if (cur == V_INST && (dragVel >= 0 || (drag >= 0 && drag < 4))) commit();
    drag = -1; dragVel = -1;
}
void ToolPanel::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& w) {
    const auto r = cur == V_INST ? waveArea() : recWave();
    if (!r.contains(e.getPosition())) return;
    const double f = juce::jlimit(0.0, 1.0, (double)(e.x - r.getX()) / r.getWidth()), at = viewA + f * (viewB - viewA);
    const double span = juce::jlimit(0.0005, 1.0, (viewB - viewA) * (w.deltaY > 0 ? 0.8 : 1.25));
    viewA = juce::jlimit(0.0, 1.0 - span, at - f * span); viewB = viewA + span; repaint();
}
void ToolPanel::mouseDoubleClick(const juce::MouseEvent& e) {
    if ((cur == V_INST ? waveArea() : recWave()).contains(e.getPosition())) { viewA = 0; viewB = 1; repaint(); }
}
