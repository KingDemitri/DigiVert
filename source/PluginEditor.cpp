#include "PluginEditor.h"
#include "ArrangePanel.h"
#include "ToolPanel.h"
using namespace dv;

static const char* kTrackNames[NUM_TRACKS] = {"TRACK 1","TRACK 2","TRACK 3","TRACK 4","TRACK 5","TRACK 6","TRACK 7","TRACK 8",
    "BUS 1","BUS 2","BUS 3","BUS 4","SEND 1","SEND 2","SEND 3","MIX"};
static const char* kPageNames[7] = {"TRIG","SRC","FLTR","AMP","FX","MOD","SETUP"};
static const char* kStepHelp = "Steps: click to add or remove a note trig. Ctrl/Cmd-click adds a lock trig (changes sound settings without playing a note). "
    "Right-click a step to select it: the knobs then set LOCKS for just that step (shown in yellow). Right-click it again to deselect.";

static int sliceAt(const SliceSet& ss, float f) { for (int i = 0; i < ss.n; ++i) if (f >= ss.st[i] && f < ss.en[i]) return i; return -1; }

// ---------------- Knob ----------------
void Knob::paint(juce::Graphics& g) {
    auto r = getLocalBounds().toFloat().reduced(4);
    const bool locked = isLocked && isLocked();
    g.setColour(pal::panel2); g.fillRoundedRectangle(r, 8);
    if (name.isEmpty()) return;
    const float v = get ? get() : 0, norm = hi > lo ? (v - lo) / (hi - lo) : 0;
    auto dial = r.withTrimmedTop(22).withTrimmedBottom(24).reduced(r.getWidth() * 0.18f, 0);
    const float d = std::min(dial.getWidth(), dial.getHeight()); auto c = dial.withSizeKeepingCentre(d, d);
    const float a0 = juce::MathConstants<float>::pi * 1.25f, a1 = juce::MathConstants<float>::pi * 2.75f;
    juce::Path bgArc; bgArc.addCentredArc(c.getCentreX(), c.getCentreY(), d * 0.42f, d * 0.42f, 0, a0, a1, true);
    g.setColour(pal::bg); g.strokePath(bgArc, juce::PathStrokeType(d * 0.09f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    juce::Path arc; arc.addCentredArc(c.getCentreX(), c.getCentreY(), d * 0.42f, d * 0.42f, 0, a0, a0 + (a1 - a0) * juce::jlimit(0.0f, 1.0f, norm), true);
    g.setColour(locked ? pal::lock : pal::accent); g.strokePath(arc, juce::PathStrokeType(d * 0.09f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.setColour(pal::text); g.setFont(juce::FontOptions(15.0f, juce::Font::bold));
    g.drawText(name, r.removeFromTop(22).toNearestInt(), juce::Justification::centred);
    g.setColour(locked ? pal::lock : pal::dim); g.setFont(juce::FontOptions(14.0f));
    g.drawFittedText(fmt ? fmt(v) : juce::String(v, 1), r.removeFromBottom(24).toNearestInt(), juce::Justification::centred, 1);
}
void Knob::mouseDown(const juce::MouseEvent& e) {
    if (e.mods.isPopupMenu()) { if (onMenu) onMenu(); else if (onClear) onClear(); repaint(); return; }
    dragStart = (float)e.position.y; startVal = get ? get() : 0;
    if (onGesture) onGesture(true);
}
void Knob::mouseDrag(const juce::MouseEvent& e) {
    if (!set || e.mods.isPopupMenu()) return;
    const float range = hi - lo, per = e.mods.isShiftDown() ? 800.0f : 200.0f;
    float v = startVal + (dragStart - (float)e.position.y) / per * range;
    if (discrete) v = std::round(v);
    const bool snapKey = e.mods.isCtrlDown() || e.mods.isAltDown() || e.mods.isCommandDown();
    if (snap > 0 && snapKey) v = std::min(hi, std::round(v / snap) * snap);
    if (!snapPts.empty() && snapKey) { float best = snapPts[0]; for (float sp : snapPts) if (std::fabs(sp - v) < std::fabs(best - v)) best = sp; v = best; }
    set(juce::jlimit(lo, hi, v)); repaint();
}
void Knob::mouseDoubleClick(const juce::MouseEvent&) { if (set) { set(def); repaint(); } }
void Knob::mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails& w) {
    if (!set || !get) return; const float step = discrete ? (w.deltaY > 0 ? 1.0f : -1.0f) : w.deltaY * (hi - lo) * 0.05f;
    set(juce::jlimit(lo, hi, get() + step)); repaint();
}

void UndoArrow::paintButton(juce::Graphics& g, bool over, bool down) {
    auto r = getLocalBounds().toFloat().reduced(2.0f);
    g.setColour(pal::panel2.brighter(down ? 0.25f : over ? 0.12f : 0.0f)); g.fillRoundedRectangle(r, 6.0f);
    const auto col = isEnabled() ? (over ? pal::accent : pal::text) : pal::text.withAlpha(0.25f);
    const float cx = r.getCentreX(), cy = r.getCentreY(), u = r.getHeight() * 0.07f;
    juce::Path p; p.startNewSubPath(cx - 3.2f * u, cy - 1.6f * u); p.lineTo(cx + 1.2f * u, cy - 1.6f * u);
    p.addCentredArc(cx + 1.2f * u, cy + 0.4f * u, 2.0f * u, 2.0f * u, 0.0f, 0.0f, juce::MathConstants<float>::pi, false); p.lineTo(cx - 1.0f * u, cy + 2.4f * u);
    juce::Path head; head.addTriangle(cx - 4.6f * u, cy - 1.6f * u, cx - 2.6f * u, cy - 3.3f * u, cx - 2.6f * u, cy + 0.1f * u);
    if (redo) { const auto f = juce::AffineTransform::scale(-1.0f, 1.0f, cx, cy); p.applyTransform(f); head.applyTransform(f); }
    g.setColour(col); g.strokePath(p, juce::PathStrokeType(1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded)); g.fillPath(head);
}

// ---------------- editor ----------------
DigivertEditor::DigivertEditor(DigivertProcessor& p) : AudioProcessorEditor(p), proc(p) {
    juce::PropertiesFile::Options o; o.applicationName = "Digivert"; o.filenameSuffix = ".xml"; o.folderName = "Digivert";
    o.osxLibrarySubFolder = "Application Support"; props.setStorageParameters(o);
    // content first, with its layout, before any sizing (blank-window rule)
    addAndMakeVisible(content);
    for (auto* b : {&help, &loadBtn, &kitBtn, &fillBtn, &lenDown, &lenUp, &spdBtn, &clearLocks, &kindBtn}) content.addAndMakeVisible(b);
    content.addAndMakeVisible(undoBtn); content.addAndMakeVisible(redoBtn);
    for (auto* b : {&ptnBtn, &songBtn, &smplBtn, &presetBtn, &savePresetBtn}) content.addAndMakeVisible(b);
    content.addChildComponent(bakeBtn);
    ptnBtn.onClick = [this] { showPanel(panelView() == 0 ? -1 : 0); };
    songBtn.onClick = [this] { showPanel(panelView() == 1 ? -1 : 1); };
    smplBtn.onClick = [this] { const int pv = panelView(); showPanel(pv == 2 || pv == 4 ? -1 : 2); };
    presetBtn.onClick = [this] { presetMenu(); };
    savePresetBtn.onClick = [this] { savePresetDialog(); };
    bakeBtn.onClick = [this] { bakeEuclid(); };
    ptnBtn.setTooltip("Patterns: 8 banks of 16. Pick the next pattern, set how patterns change over (TRANSITION), build a chain, set mutes and the CHORD/SCALE setup. Click again to go back to the track pages.");
    songBtn.setTooltip("Songs: arrange patterns in rows (16 songs, 256 rows each). The song follows FL's timeline. Click again to go back to the track pages.");
    smplBtn.setTooltip("Auto Sampler: sample another instrument note by note into a Multi Player instrument. Click again to go back to the track pages.");
    presetBtn.setTooltip("Load a sound onto the selected track: factory sounds by style, or your own (saved in Documents/Digivert/Presets). Loads the knobs, machine, sample or instrument, wavetables and arpeggiator.");
    savePresetBtn.setTooltip("Save the selected track's sound as a preset. Pick or make a style folder inside Presets, then type a name.");
    bakeBtn.setTooltip("Turn the Euclidean pattern into normal trigs (keeping any locks) and switch Euclidean mode off, so you can edit the steps by hand.");
    for (auto& k : knobs) content.addAndMakeVisible(k);
    for (auto& k : stepKnobs) content.addChildComponent(k);
    content.addAndMakeVisible(swing);
    for (auto* b : {&machBtn, &cntDown, &cntUp, &transBtn, &gridBtn, &linBtn, &rndBtn, &instBtn, &rrBtn, &wtLoad[0], &wtLoad[1], &wtMake[0], &wtMake[1]}) content.addChildComponent(b);
    { static const char* nm[8] = {"INIT", "FILL", "CLEAR", "RANDOM", "RAMP UP", "RAMP DOWN", "<", ">"};
      static const char* tp[8] = {"Reset the gate pattern to every other step at full strength.", "Open every step at full strength.", "Close every step.",
                                  "Random steps at random strengths.", "Make the open steps get stronger through the pattern.", "Make the open steps get weaker through the pattern.",
                                  "Rotate the pattern one step left.", "Rotate the pattern one step right."};
      for (int k = 0; k < 8; ++k) { pgBtn[k].setButtonText(nm[k]); pgBtn[k].setTooltip(tp[k]); pgBtn[k].onClick = [this, k] { pulseOp(k); }; content.addChildComponent(pgBtn[k]); } }
    for (int o = 0; o < 2; ++o) {
        wtLoad[o].onClick = [this, o] { loadWtDialog(o, false); };
        wtMake[o].onClick = [this, o] { loadWtDialog(o, true); };
    }
    for (int i = 0; i < 9; ++i) { subBtns[i].setButtonText(i == 0 ? juce::String("SUPER") : juce::String(i)); subBtns[i].setClickingTogglesState(false); content.addChildComponent(subBtns[i]);
        subBtns[i].onClick = [this, i] { setSubSel(i - 1); };
        subBtns[i].setTooltip(i == 0 ? "SUPER track: the lane and settings shared by all 8 subtracks (insert FX, track routing and level). Its trigs only change settings; they don't play."
                                     : "Subtrack " + juce::String(i) + ": click to edit its own sequencer lane and its SRC, FILTER, AMP, MOD and send settings. Drop an audio file here to load its sample. MIDI note "
                                       + juce::MidiMessage::getMidiNoteName(kSubNotes[i - 1], true, true, 4) + " plays it."); }
    machBtn.onClick = [this] { showMachineMenu(); };
    cntDown.onClick = [this] { sliceCount = std::max(2, sliceCount - (juce::ModifierKeys::currentModifiers.isShiftDown() ? 1 : sliceCount > 16 ? 8 : sliceCount > 4 ? 4 : 1)); content.repaint(); };
    cntUp.onClick = [this] { sliceCount = std::min(MAX_SLICES, sliceCount + (juce::ModifierKeys::currentModifiers.isShiftDown() ? 1 : sliceCount >= 16 ? 8 : sliceCount >= 4 ? 4 : 1)); content.repaint(); };
    transBtn.setClickingTogglesState(true); transBtn.onClick = [this] { transients = transBtn.getToggleState(); };
    gridBtn.onClick = [this] { makeSliceGrid(); };
    linBtn.onClick = [this] { sliceLocks(false); };
    rndBtn.onClick = [this] { sliceLocks(true); };
    instBtn.onClick = [this] { loadInstrumentDialog(); };
    rrBtn.onClick = [this] { rrMenu(); };
    machBtn.setTooltip("Pick this track's source machine. Each machine plays samples in its own way; its knobs are on the SRC page and its waveform on SRC > WAVE.");
    cntDown.setTooltip("Fewer slices for MAKE SLICE GRID (Shift = one at a time)."); cntUp.setTooltip("More slices for MAKE SLICE GRID, up to 64 (Shift = one at a time).");
    transBtn.setTooltip("Transient detection: MAKE SLICE GRID puts the slices on the hits it finds (up to the slice count) instead of spacing them equally.");
    gridBtn.setTooltip("Replace this track's slices with a new grid over the whole sample. Then drag the markers to adjust them.");
    linBtn.setTooltip("Give the note trigs on this track slices in order: the first trig plays slice 1, the next slice 2, and so on (it locks SLICE on each trig).");
    rndBtn.setTooltip("Give each note trig on this track a random slice (locks SLICE on each trig). Press again for a new random order.");
    instBtn.setTooltip("Multi Player: load an SFZ file, or a folder of samples named by note (Piano_C3.wav; C4 = middle C, which FL calls C5). The same note twice becomes round robin.\n"
                       "Subtracks: load an SFZ or a folder; the first 8 samples become subtracks 1-8.");
    rrBtn.setTooltip("Round robin: when a velocity layer holds several samples, which one plays next: forward, ping-pong, reverse, random, or random without repeating.");
    arrange = std::make_unique<ArrangePanel>(*this, proc);
    content.addChildComponent(*arrange);
    toolPanel = std::make_unique<ToolPanel>(*this, proc);
    content.addChildComponent(*toolPanel);
    for (auto* b : {&xformBtn, &editInstBtn}) content.addChildComponent(b);
    xformBtn.onClick = [this] { transformMenu(); };
    xformBtn.setTooltip("Change many trigs at once on this page or the whole track: random velocity (in a range you pick), velocity ramps, random octaves, humanized timing, shifting and reversing. Undo with Ctrl+Z.");
    editInstBtn.onClick = [this] { showPanel(3); };
    editInstBtn.setTooltip("Open the instrument editor: velocity layers, round robins with level and tune per sample, start / end / loop points with a zoomable waveform, auto loop, and SFZ export.");
    help.setClickingTogglesState(true); fillBtn.setClickingTogglesState(true);
    help.onClick = [this] { toggleHelp(); };
    undoBtn.onClick = [this] { proc.undo(); refreshKnobs(); content.repaint(); };
    redoBtn.onClick = [this] { proc.redo(); refreshKnobs(); content.repaint(); };
    loadBtn.onClick = [this] { loadSampleDialog(); };
    kitBtn.onClick = [this] { if (track < 8) { proc.useKitSample(track); proc.noteUserActivity(); content.repaint(); } };
    fillBtn.onClick = [this] { if (auto* f = proc.apvts.getParameter("fill")) f->setValueNotifyingHost(fillBtn.getToggleState() ? 1.0f : 0.0f); };
    lenDown.onClick = [this] { auto& ts = proc.uiPat.t[track]; ts.length = (uint16_t)std::max(1, ts.length - (juce::ModifierKeys::currentModifiers.isShiftDown() ? 1 : 16 > ts.length ? 1 : 16)); proc.patternChanged(); content.repaint(); };
    lenUp.onClick = [this] { auto& ts = proc.uiPat.t[track]; const int inc = juce::ModifierKeys::currentModifiers.isShiftDown() ? 1 : 16;
        const int old = ts.length; ts.length = (uint16_t)std::min(MAX_STEPS, ts.length + inc);
        for (int s = old; s < ts.length; ++s) ts.steps[s] = ts.steps[s % old];           // page autocopy
        proc.patternChanged(); content.repaint(); };
    spdBtn.onClick = [this] { auto& ts = proc.uiPat.t[track]; ts.speed = (uint8_t)((ts.speed + 1) % 7); proc.patternChanged(); content.repaint(); };
    clearLocks.onClick = [this] { if (stepSel >= 0) { auto& stp = laneSteps()[stepSel]; stp.nLocks = 0; proc.patternChanged(); refreshKnobs(); content.repaint(); } };
    kindBtn.onClick = [this] { if (stepSel >= 0) { auto& stp = laneSteps()[stepSel]; stp.kind = stp.kind == 1 ? 2 : 1; proc.patternChanged(); refreshKnobs(); content.repaint(); } };

    help.setTooltip("Help: turn on to show what each control does when you hover over it.");
    undoBtn.setTooltip("Undo (Ctrl+Z)"); redoBtn.setTooltip("Redo (Ctrl+Shift+Z)");
    loadBtn.setTooltip("Load a WAV/AIFF/FLAC onto the selected audio track. You can also drag files onto a track.");
    kitBtn.setTooltip("Put the built-in sound back on this track.");
    fillBtn.setTooltip("FILL mode: trigs with the FILL condition play while this is on.");
    lenDown.setTooltip("Shorter track (16 steps; Shift = 1 step)."); lenUp.setTooltip("Longer track (16 steps; Shift = 1 step). New pages copy the existing ones.");
    spdBtn.setTooltip("Track speed: 1/8X to 2X of the tempo. 2X = 32nd notes, 3/4X = triplets.");
    clearLocks.setTooltip("Remove every lock on the selected step.");
    kindBtn.setTooltip("Switch the selected step between a NOTE trig (plays) and a LOCK trig (only changes settings).");

    swing.name = "SWING"; swing.lo = 50; swing.hi = 80; swing.def = 50; swing.discrete = true;
    swing.get = [this] { return proc.uiPat.swing; }; swing.set = [this](float v) { proc.setSwing(v); };
    swing.onGesture = [this](bool on) { if (on) proc.beginSwing(); else proc.endEdit(); };
    swing.fmt = [](float v) { return juce::String((int)v) + "%"; }; swing.setTooltip("Swing: delays every second step.");

    // step editor knobs: NOTE VEL LEN PROB COND MICRO RETRIG RATE R.VEL
    static const char* sn[9] = {"NOTE", "VEL", "LEN", "PROB", "COND", "MICRO", "RETRIG", "RATE", "R.VEL"};
    static const char* sh[9] = {"This step's note (DEF = track NOTE). FL piano roll can also play tracks: channel 1 = track 1, etc.", "This step's velocity (DEF = track VEL).",
        "This step's length in eighths of a step (DEF = track LEN).", "This step's chance to play (DEF = track PROB).",
        "Trig condition: FILL, PRE (plays if the last condition on this track passed), NEI (if the track before passed), 1ST (first loop only), A:B (plays on loop A of every B). ! = the opposite.",
        "Micro timing: nudge this step earlier or later (in 24ths of a step).", "Retrig: repeat this step's note at RATE for its length.", "Retrig rate: 1/16 = once per step, 1/32 = twice, 1/12 and 1/24 = triplets.",
        "Retrig velocity fade: negative fades out, positive fades in."};
    for (int i = 0; i < 9; ++i) { stepKnobs[i].name = sn[i]; stepKnobs[i].setTooltip(sh[i]); }
    auto st = [this]() -> Step& { return laneSteps()[std::max(0, stepSel)]; };
    auto upd = [this] { proc.patternChanged(); content.repaint(); };
    stepKnobs[0].lo = -1; stepKnobs[0].hi = 127; stepKnobs[0].discrete = true; stepKnobs[0].def = -1;
    stepKnobs[0].get = [st] { return st().notes[0] == NONE8 ? -1.0f : (float)st().notes[0]; };
    stepKnobs[0].set = [this, st, upd](float v) {   // with CHORD mode or a scale GUIDE on, the step gets the chord (up to 4 notes) the keyboard would play
        auto& s0 = st(); for (auto& nn : s0.notes) nn = NONE8;
        if (v >= 0) { const auto& h = proc.uiPat.hdr; int cn[4]; const int k = (h.chordOn || h.guide >= 2) ? chordNotes((int)v, h, cn) : (cn[0] = (int)v, 1);
                      if (k == 0) s0.notes[0] = (uint8_t)v; for (int i = 0; i < k; ++i) s0.notes[i] = (uint8_t)cn[i]; }
        upd(); };
    stepKnobs[0].fmt = [st](float v) { if (v < 0) return juce::String("DEF"); juce::String r = juce::MidiMessage::getMidiNoteName((int)v, true, true, 4);
        int extra = 0; for (int i = 1; i < 4; ++i) if (st().notes[i] != NONE8) ++extra; return extra ? r + " +" + juce::String(extra) : r; };
    auto byteKnob = [&](int i, float lo, float hi, uint8_t Step::*field) { auto& k = stepKnobs[i]; k.lo = lo - 1; k.hi = hi; k.def = lo - 1; k.discrete = true;
        k.get = [st, field, lo] { return st().*field == NONE8 ? lo - 1 : (float)(st().*field); }; k.set = [st, field, lo, upd](float v) { st().*field = v < lo ? NONE8 : (uint8_t)v; upd(); };
        k.fmt = [lo](float v) { return v < lo ? juce::String("DEF") : juce::String((int)v); }; };
    byteKnob(1, 1, 127, &Step::vel); byteKnob(2, 1, 128, &Step::len); byteKnob(3, 0, 100, &Step::prob);
    stepKnobs[4].lo = 0; stepKnobs[4].hi = (float)(conds().count - 1); stepKnobs[4].discrete = true;
    stepKnobs[4].get = [st] { return (float)st().cond; }; stepKnobs[4].set = [st, upd](float v) { st().cond = (uint8_t)v; upd(); };
    stepKnobs[4].fmt = [](float v) { static const char* f[9] = {"---", "FILL", "!FILL", "PRE", "!PRE", "NEI", "!NEI", "1ST", "!1ST"}; const int c = (int)v;
        if (c < 9) return juce::String(f[c]); const auto& t = conds(); return (t.neg[c] ? "!" : "") + juce::String(t.a[c]) + ":" + juce::String(t.b[c]); };
    stepKnobs[5].lo = -23; stepKnobs[5].hi = 23; stepKnobs[5].discrete = true;
    stepKnobs[5].get = [st] { return (float)st().micro; }; stepKnobs[5].set = [st, upd](float v) { st().micro = (int8_t)v; upd(); };
    stepKnobs[5].fmt = [](float v) { return juce::String((int)v) + "/24"; };
    stepKnobs[6].lo = 0; stepKnobs[6].hi = 1; stepKnobs[6].discrete = true;
    stepKnobs[6].get = [st] { return (float)st().rtrg; }; stepKnobs[6].set = [st, upd](float v) { st().rtrg = (uint8_t)v; upd(); };
    stepKnobs[6].fmt = [](float v) { return v > 0.5f ? juce::String("ON") : juce::String("OFF"); };
    stepKnobs[7].lo = 0; stepKnobs[7].hi = 16; stepKnobs[7].discrete = true; stepKnobs[7].def = 12;
    stepKnobs[7].get = [st] { return (float)st().rtim; }; stepKnobs[7].set = [st, upd](float v) { st().rtim = (uint8_t)v; upd(); };
    stepKnobs[7].fmt = [](float v) { return "1/" + juce::String((int)kRetrigDiv[(int)v]); };
    stepKnobs[8].lo = -127; stepKnobs[8].hi = 127; stepKnobs[8].discrete = true;
    stepKnobs[8].get = [st] { return (float)st().rvel - 128.0f; }; stepKnobs[8].set = [st, upd](float v) { st().rvel = (uint8_t)(v + 128); upd(); };
    stepKnobs[8].fmt = [](float v) { return juce::String((int)v); };

    for (int i = 0; i < 8; ++i) {
        auto& k = knobs[i];
        k.get = [this, i] { const int pid = knobParam(i); return pid < 0 ? 0.0f : paramValue(pid); };
        k.set = [this, i](float v) { const int pid = knobParam(i); if (pid >= 0) setParamValue(pid, v); };
        k.isLocked = [this, i] { const int pid = knobParam(i); return stepSel >= 0 && pid >= 0 && laneSteps()[stepSel].findLock(pid) != nullptr; };
        k.onClear = [this, i] { const int pid = knobParam(i); if (stepSel >= 0 && pid >= 0) { laneSteps()[stepSel].clearLock(pid); proc.patternChanged(); } };
        k.onGesture = [this, i](bool on) { if (!on) { proc.endEdit(); return; } const int pid = knobParam(i); if (pid >= 0 && stepSel < 0) proc.beginEdit(track, isSubParam(pid) ? subSel : -1, pid); };
        k.onMenu = [this, i] { knobMenu(i); };
        k.fmt = [this, i](float v) { return fmtParam(knobParam(i), v); };
    }
    if (props.getUserSettings()->getBoolValue("help", false)) { help.setToggleState(true, juce::dontSendNotification); toggleHelp(); }
    setWantsKeyboardFocus(true);

    // scale: read the saved one BEFORE setResizable (which would resize to the minimum and overwrite it)
    const float scale = juce::jlimit(0.6f, 2.0f, proc.uiScale);
    setResizeLimits((int)(W * 0.6f), (int)(H * 0.6f), W * 2, H * 2);
    getConstrainer()->setFixedAspectRatio((double)W / H);
    setResizable(true, true);
    content.setBounds(0, 0, W, H);
    layout();
    setSize((int)(W * scale), (int)(H * scale));
    refreshKnobs();
    startTimerHz(30);
}

DigivertEditor::~DigivertEditor() { stopTimer(); proc.endEdit(); }

void DigivertEditor::resized() {
    const float s = (float)getWidth() / (float)W;
    content.setTransform(juce::AffineTransform::scale(s));
    proc.uiScale = s;
}

void DigivertEditor::toggleHelp() {
    if (help.getToggleState()) tips = std::make_unique<juce::TooltipWindow>(this, 450); else tips.reset();
    props.getUserSettings()->setValue("help", help.getToggleState()); props.saveIfNeeded();
}

const char* DigivertEditor::subTitle(int i) const {
    if (track < 8 && page == 1) {
        const int m = machine();
        static const char* syn[3] = {"SRC 1", "SRC 2", "WAVE"}; static const char* wf[3] = {"OSC 1", "OSC 2", "WAVE"}; static const char* smp[3] = {"SRC", "WAVE", nullptr};
        const char* const* t = m == M_WAVEFINDER ? wf : srcKnobs2(m) ? syn : smp; return i >= 0 && i < 3 ? t[i] : nullptr;
    }
    if (track < 8 && page == 2 && hasMachFilter(machine())) return i == 0 ? "FLTR" : nullptr;
    if (track >= 8 && page == 5) { static const char* t2[2] = {"LFO 1", "LFO 2"}; return i >= 0 && i < 2 ? t2[i] : nullptr; }
    if (track >= 8 && page == 0) { static const char* t0[2] = {"TRIG", "EUCLID"}; return i >= 0 && i < 2 ? t0[i] : nullptr; }
    return i >= 0 && i < 5 ? kPages[page][i].title : nullptr;
}
int DigivertEditor::numSub() const { int n = 0; for (int i = 0; i < 5; ++i) if (subTitle(i)) ++n; return std::max(1, n); }
int DigivertEditor::knobParam(int i) const {
    const auto kind = kindOf(track);
    if (ctlPageVisible()) return KT1D + ctlSrc * 8 + i;
    if (kind != TK_AUDIO && page == 0 && std::min(sub, numSub() - 1) == 1) return kPages[0][2].knob[i];   // EUCLID works on bus/send/mix tracks too (their trigs restart LFOs)
    if (kind != TK_AUDIO && (page == 1 || page == 2 || page == 3 || page == 0)) { if (page == 0 && i < 4) return kPages[0][0].knob[i]; return -1; }
    if (kind == TK_MIX && page == 4 && sub == 2) { static const int m[8] = {MOVD, -1, -1, -1, -1, -1, FX1T, -1}; return m[i]; }
    if (kind == TK_SEND && page == 4 && sub == 2) { static const int m[8] = {-1, SND2, SND3, ROUT, -1, -1, FX1T, -1};
        if ((m[i] == SND2 && track >= 13) || (m[i] == SND3 && track >= 14)) return -1; return m[i]; }
    if ((kind == TK_SEND || kind == TK_MIX) && page == 4 && sub == 1) return -1;
    if (kind != TK_AUDIO && page == 5) { const int s5 = std::min(sub, 1); return (s5 == 0 ? XL1SPD : XL2SPD) + i; }   // bus/send/mix: LFO 1/2 move the FX
    if (kind != TK_AUDIO && page == 6) { return i == 6 ? LEVEL : -1; }
    const int s = std::min(sub, numSub() - 1);
    int p = kPages[page][s].knob[i];
    const int mach = machine();
    if (page == 1) { const int* k2 = srcKnobs2(mach); p = s == 0 ? srcKnobs(mach)[i] : (s == 1 && k2) ? k2[i] : -1; }
    if (page == 2 && hasMachFilter(mach)) p = kMachFltKnobs[i];
    if (p == FSPR && page == 2 && isWtMachine(mach)) return -1;                      // no frequency spread on the wavetable machines
    if (page == 6 && s == 1) { if (subMode()) return -1; if ((p == UNI || p == UDTN || p == USPR) && !hasUnison(mach)) return -1; if (p == OPHS && mach != M_WAVEFINDER) return -1; }
    if (subMode()) {
        if (page == 4 && s == 2 && i == 3) return subSel >= 0 ? SROUT : ROUT;
        if (page == 6) { static const int m[8] = {CHOKE, -1, -1, OCT, CHAIN, EMODE, LEVEL, VCURV}; p = m[i]; }
        if (p < 0) return -1;
        const bool trackSends = page == 4 && (p == SND1 || p == SND2 || p == SND3);
        if (subSel >= 0) return perSub(p) ? p : -1;      // a subtrack shows only its own settings
        return (!perSub(p) || trackSends) ? p : -1;       // SUPER shows only the shared ones
    }
    if (p == SROUT || p == CHOKE) return -1;
    return p;
}

float DigivertEditor::paramValue(int p) {
    if (stepSel >= 0) if (auto* lv = laneSteps()[stepSel].findLock(p)) return *lv;
    return isSubParam(p) ? proc.getSubParam(track, subSel, p) : proc.getParam(track, p);
}

void DigivertEditor::setParamValue(int p, float v) {
    if (stepSel >= 0) { auto& s = laneSteps()[stepSel]; if (s.empty()) s.kind = 2; s.setLock(p, v); proc.patternChanged(); content.repaint(); }
    else if (isSubParam(p)) proc.setSubParam(track, subSel, p, v);
    else proc.setParam(track, p, v);
    proc.noteUserActivity();
    if (p == FX1T || p == FX2T || p == SYNC) refreshKnobs();
    if (p == SLOT || p == GRID || p == STRT || p == ENDP || p == LSTR || p == LEND || p == WT1 || p == WT2 || p == O1PS || p == O2PS || p == GPOS) content.repaint();
}

int DigivertEditor::pulseSlot() const {
    if (page != 4 || stepSel >= 0) return -1;
    const auto kind = kindOf(track); const int sl = std::min(sub, numSub() - 1);
    if (sl > 1 || ((kind == TK_SEND || kind == TK_MIX) && sl != 0)) return -1;
    return (int)std::lround(proc.getParam(track, sl ? FX2T : FX1T)) == FX_PULSE ? sl : -1;
}
void DigivertEditor::pulseOp(int op) {
    const int sl = pulseSlot(); if (sl < 0) return;
    uint8_t* pg = proc.uiPat.t[track].pulse[sl]; const int len = juce::jlimit(1, 16, (int)proc.getParam(track, (sl ? F2A : F1A) + 6));
    juce::Random r;
    switch (op) {
        case 0: for (int i = 0; i < 16; ++i) pg[i] = i % 2 == 0 ? 127 : 0; break;
        case 1: for (int i = 0; i < 16; ++i) pg[i] = 127; break;
        case 2: for (int i = 0; i < 16; ++i) pg[i] = 0; break;
        case 3: for (int i = 0; i < 16; ++i) pg[i] = r.nextFloat() < 0.55f ? (uint8_t)(30 + r.nextInt(98)) : 0; break;
        case 4: case 5: { int on = 0; for (int i = 0; i < len; ++i) if (pg[i]) ++on; int k = 0;
            for (int i = 0; i < len; ++i) if (pg[i]) { const float f = on <= 1 ? 1.0f : (float)k / (float)(on - 1); ++k; pg[i] = (uint8_t)juce::jlimit(8, 127, (int)std::lround(127.0f * (op == 4 ? 0.2f + 0.8f * f : 1.0f - 0.8f * f))); } break; }
        case 6: { const uint8_t f = pg[0]; for (int i = 0; i < len - 1; ++i) pg[i] = pg[i + 1]; pg[len - 1] = f; break; }
        default: { const uint8_t l = pg[len - 1]; for (int i = len - 1; i > 0; --i) pg[i] = pg[i - 1]; pg[0] = l; break; }
    }
    proc.patternChanged(); proc.noteUserActivity(); content.repaint();
}

void DigivertEditor::pickFx(int p, int type) {
    // A plain pick (no step selected) also loads the effect's starting knob values, like choosing a machine on the hardware.
    // The knobs go first, so the effect type is the one FL shows as last tweaked.
    if (stepSel < 0 && type != (int)paramValue(p)) { const int base = p == FX1T ? F1A : F2A; for (int k = 0; k < 8; ++k) proc.setParam(track, base + k, kFx[type].def[k]); }
    setParamValue(p, (float)type);
    refreshKnobs();
}

void DigivertEditor::setMachine(int m) {
    if (track >= 8 || m < 0 || m >= M_COUNT) return;
    proc.setParam(track, MACH, (float)m); proc.noteUserActivity();
    subSel = 0; stepSel = -1; refreshKnobs(); content.repaint();
}

void DigivertEditor::showMachineMenu() {
    if (track >= 8) return;
    juce::PopupMenu menu; const int cur = machine();
    for (int m = 0; m < M_COUNT; ++m) menu.addItem(m + 1, kMachNames[m], true, m == cur);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&machBtn),
        [safe = juce::Component::SafePointer<DigivertEditor>(this)](int r) { if (safe && r > 0) safe->setMachine(r - 1); });
}

void DigivertEditor::rrMenu() {
    juce::PopupMenu menu;
    for (int m = 0; m < 5; ++m) menu.addItem(m + 1, kRrNames[m]);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&rrBtn),
        [safe = juce::Component::SafePointer<DigivertEditor>(this)](int r) { if (safe && r > 0) { safe->proc.setRoundRobin(safe->track, r - 1); safe->proc.noteUserActivity(); safe->content.repaint(); } });
}

int DigivertEditor::currentSlot() { return juce::jlimit(0, POOL - 1, (int)std::round(paramValue(SLOT))); }

void DigivertEditor::makeSliceGrid() {
    if (track >= 8) return;
    auto smp = proc.slotSample(currentSlot()); auto& ss = proc.uiPat.slices[track]; ss = SliceSet();
    const int n = juce::jlimit(1, MAX_SLICES, sliceCount);
    std::vector<float> starts;
    if (transients && smp && smp->onsets.size() > 1) {
        // the strongest hits, at least 1/4 of an equal slice apart, then in time order
        std::vector<int> idx(smp->onsets.size()); for (size_t i = 0; i < idx.size(); ++i) idx[i] = (int)i;
        std::sort(idx.begin(), idx.end(), [&](int a, int b) { return smp->onsetStrength[(size_t)a] > smp->onsetStrength[(size_t)b]; });
        const double minGap = 0.25 / n; const double L = std::max(1, smp->len() - 1);
        for (int i : idx) { const float f = (float)(smp->onsets[(size_t)i] / L); bool ok = true; for (float s0 : starts) if (std::fabs(s0 - f) < minGap) ok = false; if (ok) starts.push_back(f); if ((int)starts.size() >= n) break; }
        std::sort(starts.begin(), starts.end()); if (starts.empty() || starts[0] > 0.0005f) starts.insert(starts.begin(), 0.0f); if ((int)starts.size() > n) starts.resize((size_t)n);
    } else {
        for (int i = 0; i < n; ++i) { double f = (double)i / n;
            if (smp && i > 0) f = zeroCross(*smp, f * smp->len(), (int)(smp->sr * 0.003)) / (double)std::max(1, smp->len() - 1);
            starts.push_back((float)f); }
    }
    ss.n = (int)starts.size();
    for (int i = 0; i < ss.n; ++i) { ss.st[i] = starts[(size_t)i]; ss.en[i] = i + 1 < ss.n ? starts[(size_t)i + 1] : 1.0f; ss.lp[i] = ss.st[i]; }
    selSlice = 0; proc.patternChanged(); proc.noteUserActivity(); content.repaint();
}

void DigivertEditor::sliceLocks(bool random) {
    if (track >= 8) return;
    const int count = machine() == M_GRID ? (int)std::round(proc.getParam(track, GRID)) : std::max(1, proc.uiPat.slices[track].n);
    auto& ts = proc.uiPat.t[track]; int k = 0; juce::Random r;
    for (int i = 0; i < ts.length; ++i) { auto& st = ts.steps[i]; if (st.kind != 1) continue;
        st.setLock(SLICE, (float)(random ? r.nextInt(count) + 1 : (k++ % count) + 1)); }
    proc.patternChanged(); proc.noteUserActivity(); content.repaint();
}

void DigivertEditor::loadInstrumentDialog() {
    chooser = std::make_unique<juce::FileChooser>("Load instrument (SFZ file or a folder of samples)", juce::File(), "*.sfz;*.wav;*.aif;*.aiff;*.flac");
    const int t = track;
    chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::canSelectDirectories,
        [safe = juce::Component::SafePointer<DigivertEditor>(this), t](const juce::FileChooser& fc) {
            if (!safe) return; const auto f = fc.getResult(); if (f != juce::File() && safe->proc.loadInstrument(t, f)) { safe->proc.noteUserActivity(); safe->content.repaint(); } });
}

juce::String DigivertEditor::waveInfo() {
    const int m = machine();
    if (m == M_MULTI || m == M_SUB) {
        auto sp = proc.instSpec(track);
        if (sp.empty()) return m == M_SUB ? "No subtracks loaded: press LOAD INSTRUMENT, or drop audio files on the subtrack buttons." : "No instrument loaded: press LOAD INSTRUMENT, or drop an SFZ file or a folder on the track.";
        int layers = 0, regs = 0; for (auto& z : sp.zones) for (auto& L : z.layers) { ++layers; regs += (int)L.regs.size(); }
        juce::String s = sp.name + ": " + juce::String((int)sp.zones.size()) + (m == M_SUB ? " subtracks, " : " key zones, ") + juce::String(layers) + " velocity layers, " + juce::String(regs) + " samples";
        if (!sp.zones.empty() && !sp.zones[0].layers.empty()) s << ", round robin " << kRrNames[juce::jlimit(0, 4, sp.zones[0].layers[0].rr)];
        return s;
    }
    const int slot = currentSlot(); juce::String s = "Slot " + juce::String(slot) + ": " + proc.slotName(slot);
    if (m == M_SLICE) s << "  |  " << proc.uiPat.slices[track].n << " slices. Drag a marker to move it; double-click to split a slice; right-click a slice to remove it; Alt-drag sets its loop point.";
    if (m == M_GRID) s << "  |  " << (int)proc.getParam(track, GRID) << " equal slices (on zero crossings).";
    return s;
}

juce::String DigivertEditor::fmtParam(int p, float v) const {
    if (p < 0) return {};
    const int iv = (int)std::round(v);
    switch (p) {
        case NOTE: return juce::MidiMessage::getMidiNoteName(iv, true, true, 4);
        case FREQ: { const float hz = knobHz(v); juce::String r = hz >= 1000 ? juce::String(hz / 1000.0f, 2) + " kHz" : juce::String((int)std::lround(hz)) + " Hz";
            if (track < 8) { const int fm = (int)proc.getParam(track, FMACH);   // comb: show the note it rings at
                if (fm == 3 || fm == 4) { const double nn = 69.0 + 12.0 * std::log2(hz / 440.0); const int ni = (int)std::lround(nn); const int cents = (int)std::lround((nn - ni) * 100);
                    r = juce::MidiMessage::getMidiNoteName(ni, true, true, 4) + (cents ? (cents > 0 ? " +" : " ") + juce::String(cents) + "c" : juce::String()); } }
            return r; }
        case LEN: return iv >= 128 ? juce::String("INF") : juce::String(v / 8.0f, 3) + " st";
        case PROB: return juce::String(iv) + "%";
        case PORT: case MRST: case REUSE: return iv ? "ON" : "OFF";
        case PLAY: return kPlayNames[juce::jlimit(0, 3, iv)];
        case TUNE: return (iv > 0 ? "+" : "") + juce::String(iv) + " st";
        case AHLD: return iv >= 127 ? juce::String("NOTE") : juce::String(iv);
        case ROUT: return kRouteNames[juce::jlimit(0, 11, iv)];
        case FX1T: case FX2T: return kFx[juce::jlimit(0, FX_COUNT - 1, iv)].name;
        case L1MUL: case L2MUL: { const int m = kMult[juce::jlimit(0, 11, iv)]; return m >= 1024 ? juce::String(m / 1024) + "K" : juce::String(m); }
        case XL1DST: case XL2DST: { const int d = juce::jlimit(0, 21, iv);
            if (d >= 1 && d <= 16) { const int sl = (d - 1) / 8, ty = (int)proc.getParam(track, sl ? FX2T : FX1T); const char* kn = kFx[ty].knob[(d - 1) % 8];
                if (kn && *kn) return juce::String("FX") + juce::String(sl + 1) + ":" + kn; }
            return kXlDestNames[d]; }
        case XL1MUL: case XL2MUL: return juce::String(kMult[juce::jlimit(0, 11, iv)]);
        case XL1WAV: case XL2WAV: return kWaveNames[juce::jlimit(0, 6, iv)];
        case XL1MOD: case XL2MOD: return kLfoModeNames[juce::jlimit(0, 4, iv)];
        case FMACH: { static const char* fn[6] = {"MULTI-MODE", "LOWPASS 4", "EQ", "COMB-", "COMB+", "LEGACY"}; return fn[juce::jlimit(0, 5, iv)]; }
        case PBD: return juce::String(iv) + " st";
        case KT1D: case KT2D: case KT3D: case KT4D: case VM1D: case VM2D: case VM3D: case VM4D: case PB1D: case PB2D: case PB3D: case PB4D:
        case AT1D: case AT2D: case AT3D: case AT4D: case MW1D: case MW2D: case MW3D: case MW4D: case BC1D: case BC2D: case BC3D: case BC4D:
        case L1DST: case L2DST: case MDST: return iv <= 0 ? juce::String("NONE") : juce::String(kPageNames[kParams[iv - 1].page]) + ":" + kParams[iv - 1].name;
        case L1WAV: case L2WAV: return kWaveNames[juce::jlimit(0, 6, iv)];
        case L1MOD: case L2MOD: return kLfoModeNames[juce::jlimit(0, 4, iv)];
        case PMODE: return kPModeNames[juce::jlimit(0, 3, iv)];
        case CHAIN: return kChainNames[juce::jlimit(0, 5, iv)];
        case EMODE: return iv ? "ADSR" : "AHD";
        case VCURV: return kVcurveNames[juce::jlimit(0, 4, iv)];
        case POLY: case OCT: return juce::String(iv);
        case MACH: return kMachNames[juce::jlimit(0, M_COUNT - 1, iv)];
        case SLOT: { if (iv <= 0) return juce::String("OFF"); const auto nm = proc.slotName(iv); return juce::String(iv) + (nm.isEmpty() ? juce::String(": empty") : ": " + nm); }
        case BARS: return juce::String(kBarsNames[juce::jlimit(0, 13, iv)]) + (iv > 4 ? " bars" : " bar");
        case SMOD: return kSmodNames[juce::jlimit(0, 3, iv)];
        case SLICE: return iv <= 0 ? juce::String("NOTE") : juce::String(iv);
        case ALGO: return kAlgoNames[juce::jlimit(0, 2, iv)];
        case SYNC: return iv <= 0 ? juce::String("OFF") : juce::String(iv) + " st";
        case STRC: { const int sync = (int)std::round(const_cast<DigivertEditor*>(this)->paramValue(SYNC));
            if (sync > 0) { static const char* d[5] = {"x1/8", "x1/4", "x1/2", "x1", "x2"}; return d[juce::jlimit(0, 4, (int)std::lround((v - 106.0f) / 21.0f) + 3)]; }
            return juce::String(std::pow(2.0, v / 127.0 * 6.0 - 5.0), 3) + "x"; }
        case SROUT: return kSroutNames[juce::jlimit(0, 4, iv)];
        case CHOKE: return kChokeNames[juce::jlimit(0, 2, iv)];
        case ARPM: return kArpModes[juce::jlimit(0, 5, iv)];
        case ASPD: return kArpDivNames[juce::jlimit(0, 9, iv)];
        case ARNG: return juce::String(iv) + (iv == 1 ? " OCT" : " OCTS");
        case ANLN: return iv >= 128 ? juce::String("HOLD") : juce::String(v / 8.0f, 3) + " st";
        case ALEN: return juce::String(iv) + " steps";
        case EUC: return iv ? "ON" : "OFF";
        case EOP: return kEopNames[juce::jlimit(0, 3, iv)];
        case RO1: case RO2: case TRO: return (iv > 0 ? "+" : "") + juce::String(iv);
        case SLEN: case GRID: case GAMT: return juce::String(iv);
        case GDIR: return juce::String(iv) + "% FWD";
        case GMOD: return kGmodNames[juce::jlimit(0, 2, iv)];
        case DENS: { if ((int)std::round(const_cast<DigivertEditor*>(this)->paramValue(GMOD)) == 1) return kGrainDivNames[grainSyncIdx(v, const_cast<DigivertEditor*>(this)->paramValue(GSIZ))]; return juce::String(iv); }
        case GSIZ: { const double ms = 10.0 * std::pow(200.0, v / 127.0); return ms >= 1000 ? juce::String(ms / 1000.0, 2) + " s" : juce::String((int)ms) + " ms"; }
        case SCAN: return juce::String(v / 32.0f, 2) + "x";
        case MTYP: return kMtypNames[juce::jlimit(0, 7, iv)];
        case LOG: case HIG: return juce::String(v / 64.0f * 18.0f, 1) + " dB";
        case LOF: case HIF: { const float hz = knobHz(v); return hz >= 1000 ? juce::String(hz / 1000.0f, 1) + " kHz" : juce::String((int)hz) + " Hz"; }
        case WT1: case WT2: { if (iv <= 0) return juce::String("OFF"); const auto nm = proc.wtName(iv); return juce::String(iv) + (nm.isEmpty() ? juce::String(": empty") : ": " + nm); }
        case O1AN: case O2AN: return kAnimNames[juce::jlimit(0, 11, iv)];
        case O1SP: case O2SP: { const int an = (int)std::round(const_cast<DigivertEditor*>(this)->paramValue(p == O1SP ? O1AN : O2AN));
            if (an <= 4) { const double sec = 20.0 * std::pow(0.0005, v / 127.0); return sec >= 1 ? juce::String(sec, 2) + " s" : juce::String((int)(sec * 1000)) + " ms"; }
            return kAnimBeatNames[juce::jlimit(0, 17, (int)std::lround(v / 127.0f * 17.0f))]; }
        case O2DT: return (v >= 0 ? "+" : "") + juce::String(v, 2) + " st";
        case MOCT: return iv == 0 ? juce::String("0") : juce::String(iv) + " oct";
        case WRTG: return kRtrgNames[juce::jlimit(0, 3, iv)];
        case UNI: return iv <= 1 ? juce::String("OFF") : juce::String(iv) + " voices";
        case OPHS: return iv ? "RAND" : "RESET";
        default: break;
    }
    if (p >= F1A && p <= F2H) {
        const int slot = p >= F2A ? 1 : 0; const int type = (int)proc.getParam(track, slot ? FX2T : FX1T);
        if (type == FX_DELAY && p - (slot ? F2A : F1A) == 1) return iv >= 64 ? "ON" : "OFF";
        if (type == FX_COMP && p - (slot ? F2A : F1A) == 4) { static const char* r[8] = {"1.5","2","3","4","6","8","16","20"}; return r[juce::jlimit(0, 7, iv / 16)]; }
        const int kx = p - (slot ? F2A : F1A);
        if (type == FX_PULSE) {
            if (kx == 4) { static const char* m[3] = {"NOTE","SEQ+NOTE","SEQ+FREE"}; return m[juce::jlimit(0, 2, iv / 43)]; }
            if (kx == 5) return kPulsePatNames[juce::jlimit(0, 12, (int)(v / 127.0f * 12.0f + 0.5f))];
            if (kx == 6) return juce::String(juce::jlimit(1, 16, iv)) + " steps";
            if (kx == 7) { static const char* m[5] = {"1/4x","1/2x","1x","2x","4x"}; return m[juce::jlimit(0, 4, iv / 26)]; }
        }
        if (type == FX_FOLDER && kx == 6) { static const char* m[8] = {"LP4","LP2","BP2","HP2","LP NOTCH","NOTCH 1","NOTCH 2","OFF"}; return m[juce::jlimit(0, 7, iv / 16)]; }
        if (type == FX_COMP && kx == 5) return kScsNames[juce::jlimit(0, 12, (int)std::lround(v / 127.0f * 12.0f))];
        if (type == FX_TRANS && kx == 2) return iv >= 64 ? "POST" : "PRE";
        if (type == FX_TRANS && kx == 3 && iv <= 0) return "OFF";
        if (type == FX_CHRONO && kx == 0) { const int st = juce::jlimit(-24, 24, iv - 64); return (st > 0 ? "+" : "") + juce::String(st) + " st"; }
        if (type == FX_WARPER && kx == 2 && iv <= 0) return "OFF";
        if (type == FX_WARBLE && kx == 0 && iv <= 0) return "RAND";
        if ((type == FX_DAISY && kx == 1) || (type == FX_DELAY && kx == 0)) { const int t128 = std::max(1, iv); return t128 % 32 == 0 ? juce::String(t128 / 32) + "/4" : t128 % 8 == 0 ? juce::String(t128 / 8) + "/16" : juce::String(t128) + "/128"; }
    }
    return kParams[p].discrete ? juce::String(iv) : juce::String(v, std::fabs(v) < 10 ? 2 : 1);
}

void DigivertEditor::refreshKnobs() {
    for (int i = 0; i < 8; ++i) {
        auto& k = knobs[i]; const int p = knobParam(i);
        if (p < 0) { k.name = {}; k.set = nullptr; k.setTooltip({}); k.repaint(); continue; }
        k.lo = kParams[p].lo; k.hi = kParams[p].hi; k.def = Engine::defVal(track, p); k.discrete = kParams[p].discrete; k.name = kParams[p].name; k.snap = (p == DENS || p == GSIZ) ? 16.0f : 0.0f;
        k.snapPts.clear();
        if (p == FREQ && track < 8) { const int fm = (int)proc.getParam(track, FMACH);
            if (fm == 3 || fm == 4) for (int oct = 0; oct < 11; ++oct) { const double hz = 16.3516 * std::pow(2.0, oct);   // C0..C10 (Tonverk: FUNC snaps comb FREQ to octaves of C)
                const float kv = (float)(127.0 / 10.0 * std::log2(hz / 20.0)); if (kv >= 0 && kv <= 127) k.snapPts.push_back(kv); } }
        juce::String tip = kParams[p].help;
        if ((p == RESO || p == FTYP) && track < 8) {   // the filter machine renames these two knobs
            const int fm = (int)proc.getParam(track, FMACH);
            static const char* rn[6] = {"RESO", "RESO", "GAIN", "FDBK", "FDBK", "RESO"}; static const char* tn[6] = {"TYPE", "", "Q", "LPF", "LPF", "LP/HP"};
            k.name = p == RESO ? rn[fm] : tn[fm];
            if (k.name.isEmpty()) { k.set = nullptr; k.setTooltip({}); k.repaint(); continue; }
            if (fm == 2) tip = p == RESO ? "EQ gain: boost (right) or cut (left) around FREQ, up to 18 dB." : "EQ Q: higher = narrower band.";
            if (fm == 3 || fm == 4) tip = p == RESO ? "Comb feedback: how strongly the tuned resonance rings. Can get loud on COMB+." : "Low-pass filter inside the comb's feedback: lower = darker, softer ringing.";
            if (fm == 5 && p == FTYP) tip = "Legacy filter: left half = low-pass, right half = high-pass.";
        }
        if (p >= KT1D && p <= BC4A) { static const char* sn[6] = {"KEY", "VEL", "BEND", "AFTERT", "MODWH", "BREATH"}; k.name = juce::String(sn[(p - KT1D) / 8]) + " " + kParams[p].name; }
        if (p >= F1A && p <= F2H) {
            const int slot = p >= F2A ? 1 : 0, type = (int)proc.getParam(track, slot ? FX2T : FX1T), idx = p - (slot ? F2A : F1A);
            k.name = kFx[type].knob[idx]; if (type == FX_COMP && idx == 5 && (kindOf(track) == TK_AUDIO || kindOf(track) == TK_SEND)) k.name = {};
            if (k.name.isEmpty()) { k.set = nullptr; k.setTooltip({}); k.repaint(); continue; }
            tip = juce::String(kFx[type].name) + ": " + kFx[type].help;
        }
        k.get = [this, i] { const int pid = knobParam(i); return pid < 0 ? 0.0f : paramValue(pid); };
        k.fmt = [this, i](float v) { return fmtParam(knobParam(i), v); };
        k.set = [this, i](float v) { const int pp = knobParam(i); if (pp >= 0) setParamValue(pp, v); };
        if (kindOf(track) == TK_SEND && (p == SND2 || p == SND3)) { k.name = p == SND2 ? "> SEND B" : "> SEND C";
            tip = "Feeds this send effect's output into send " + juce::String(p == SND2 ? "B (track 14)" : "C (track 15)") + ", like the Digitakt II's chorus > delay > reverb chain. Sends only feed the ones after them, so there are no loops."; }
        if (p == FX1T || p == FX2T) {
            tip = "Pick the effect. Its knobs are on the FX 1 / FX 2 pages. Only the effects the hardware allows in this spot are listed, in its order. Picking one loads its starting settings.";
            const int bit = kindOf(track) == TK_AUDIO ? FXL_TRACK : kindOf(track) == TK_BUS ? FXL_BUS : kindOf(track) == TK_SEND ? FXL_SEND : FXL_MIX;
            auto list = std::make_shared<std::vector<int>>(); for (int m = 0; m < FX_COUNT; ++m) if (kFxWhere[kFxMenu[m]] & bit) list->push_back(kFxMenu[m]);
            const int cur = (int)paramValue(p); if (std::find(list->begin(), list->end(), cur) == list->end()) list->push_back(cur);   // old projects keep their choice
            k.lo = 0; k.hi = (float)(list->size() - 1); k.discrete = true; k.def = 0;
            k.get = [this, i, list] { const int pid = knobParam(i); const int ty = pid < 0 ? 0 : (int)paramValue(pid); auto it = std::find(list->begin(), list->end(), ty); return it == list->end() ? 0.0f : (float)(it - list->begin()); };
            k.fmt = [list](float v) { return juce::String(kFx[(*list)[(size_t)juce::jlimit(0, (int)list->size() - 1, (int)std::lround(v))]].name); };
            k.set = [this, i, list](float v) { const int pp = knobParam(i); if (pp >= 0) pickFx(pp, (*list)[(size_t)juce::jlimit(0, (int)list->size() - 1, (int)std::lround(v))]); };
        }
        k.setTooltip(tip + (stepSel >= 0 ? "\n(Step selected: turning this sets a lock for that step. Right-click clears it.)" : ""));
        if (isSubParam(p)) k.def = kParams[p].def;
        k.repaint();
    }
    for (auto& k : stepKnobs) { k.setVisible(stepSel >= 0 && kindOf(track) == TK_AUDIO); k.repaint(); }
    { const bool pg = pulseSlot() >= 0; for (auto& b : pgBtn) b.setVisible(pg); }
    const int mach = machine();
    machBtn.setVisible(page == 1 && track < 8); machBtn.setButtonText("MACHINE: " + juce::String(kMachNames[mach]));
    const bool wv = waveVisible(), sliceM = mach == M_SLICE, gridM = mach == M_GRID, instM = mach == M_MULTI || mach == M_SUB;
    for (auto& k : knobs) k.setVisible(!wv);
    for (auto* b : {&cntDown, &cntUp, &transBtn, &gridBtn}) b->setVisible(wv && sliceM);
    linBtn.setVisible(wv && (sliceM || gridM)); rndBtn.setVisible(wv && (sliceM || gridM));
    instBtn.setVisible(wv && instM); rrBtn.setVisible(wv && instM); editInstBtn.setVisible(wv && instM);
    xformBtn.setVisible(panelView() < 0 && kindOf(track) == TK_AUDIO);
    const bool wtM = isWtMachine(mach);
    for (int o = 0; o < 2; ++o) {
        const bool show = wv && wtM && (o == 0 || mach == M_WAVEFINDER);
        wtLoad[o].setVisible(show); wtMake[o].setVisible(show);
        const juce::String suffix = mach == M_WAVEFINDER ? " > OSC " + juce::String(o + 1) : juce::String();
        wtLoad[o].setButtonText("LOAD TABLE" + suffix); wtMake[o].setButtonText("MAKE FROM SAMPLE" + suffix);
        wtLoad[o].setTooltip("Load a wavetable file (WAV/AIFF/FLAC) into the project's wavetable pool and play it on " + (mach == M_WAVEFINDER ? "oscillator " + juce::String(o + 1) : juce::String("this track"))
            + ". The file is read as single cycles one after another: 2048 samples each unless the name says otherwise (my-table_wt256.wav = 256). Add r after the number (_wt128r) for a raw, stepped sound. "
              "Tables with more than 64 waves are thinned to 64. With a step selected it becomes a table lock on that step.");
        wtMake[o].setTooltip("Make a wavetable from any recording (a note, a vocal, a chord, a sweep): it finds the pitch at 64 points through the sound, cuts one cycle at each and lines them up, "
                             "so moving POS plays through the recording's changing tone. Unpitched sounds get looped slices instead. Name shown with a ~ in front.");
    }
    for (int i = 0; i < 9; ++i) { subBtns[i].setVisible(subMode()); subBtns[i].setToggleState(i - 1 == subSel, juce::dontSendNotification);
        subBtns[i].setColour(juce::TextButton::buttonOnColourId, pal::accent); }
    loadBtn.setButtonText(wtM ? juce::String("LOAD TABLE") : instM ? (mach == M_SUB && subSel >= 0 ? "LOAD SUB " + juce::String(subSel + 1) : juce::String("LOAD INSTR.")) : juce::String("LOAD SAMPLE"));
    loadBtn.setTooltip(instM ? (mach == M_SUB ? "Load a sample onto the selected subtrack (or, with SUPER selected, a whole instrument: SFZ file or folder)." : "Load an instrument: an SFZ file or a folder of samples named by note.")
                             : "Load a WAV/AIFF/FLAC into the project's sample pool and play it on this track. With a step selected it becomes a sample lock on that step. You can also drag files onto a track.");
    clearLocks.setVisible(stepSel >= 0); kindBtn.setVisible(stepSel >= 0);
    if (stepSel >= 0) kindBtn.setButtonText(proc.uiPat.t[track].steps[stepSel].kind == 2 ? "LOCK TRIG" : "NOTE TRIG");
    spdBtn.setButtonText(kSpeedNames[proc.uiPat.t[track].speed]);
    if (wtM) loadBtn.setTooltip("Load a wavetable file onto " + juce::String(mach == M_WAVEFINDER ? (sub == 1 ? "oscillator 2 (you're on the OSC 2 page)" : "oscillator 1 (open the OSC 2 page to load oscillator 2)") : "this track")
                                + ". More options, including MAKE FROM SAMPLE, are on SRC > WAVE. You can also drop audio files on the track.");
    loadBtn.setEnabled(track < 8); kitBtn.setEnabled(track < 8 && machine() != M_MULTI && machine() != M_SUB && !wtM);
}

void DigivertEditor::selectTrack(int t) { track = t; stepSel = -1; seqPage = 0; subSel = 0; refreshKnobs(); content.repaint(); }
void DigivertEditor::selectStep(int s) { stepSel = (stepSel == s) ? -1 : s; refreshKnobs(); content.repaint(); }

// geometry (design coordinates)
juce::Rectangle<int> DigivertEditor::trackRect(int t) const { return {12, 70 + t * 38, 200, 34}; }
juce::Rectangle<int> DigivertEditor::pageTabRect(int i) const { return {230 + i * 137, 70, 131, 34}; }
juce::Rectangle<int> DigivertEditor::subTabRect(int i) const { return numSub() > 3 ? juce::Rectangle<int>{230 + i * 124, 110, 118, 26} : juce::Rectangle<int>{230 + i * 160, 110, 154, 26}; }
juce::Rectangle<int> DigivertEditor::stepRect(int s) const { return {230 + s * 60, 640, 56, 64}; }
juce::Rectangle<int> DigivertEditor::seqPageRect(int i) const { return {600 + i * 36, 600, 32, 28}; }

void DigivertEditor::layout() {
    help.setBounds(1140, 12, 44, 34); undoBtn.setBounds(1040, 12, 44, 34); redoBtn.setBounds(1088, 12, 44, 34);
    ptnBtn.setBounds(350, 12, 116, 34); songBtn.setBounds(472, 12, 84, 34); smplBtn.setBounds(562, 12, 96, 34);
    presetBtn.setBounds(12, 728, 98, 28); savePresetBtn.setBounds(114, 728, 98, 28); bakeBtn.setBounds(1060, 108, 130, 28);
    if (arrange) arrange->setBounds(230, 62, ArrangePanel::PW, ArrangePanel::PH);
    if (toolPanel) toolPanel->setBounds(230, 62, ToolPanel::PW, ToolPanel::PH);
    xformBtn.setBounds(1090, 600, 100, 28); editInstBtn.setBounds(646, 352, 200, 36);
    fillBtn.setBounds(940, 12, 90, 34); swing.setBounds(840, 2, 90, 54);
    loadBtn.setBounds(12, 690, 98, 34); kitBtn.setBounds(114, 690, 98, 34);
    for (int i = 0; i < 8; ++i) knobs[i].setBounds(230 + (i % 4) * 240, 142 + (i / 4) * 128, 234, 124);
    for (int i = 0; i < 9; ++i) stepKnobs[i].setBounds(230 + i * 96, 424, 92, 96);
    clearLocks.setBounds(1094, 430, 94, 40); kindBtn.setBounds(1094, 476, 94, 40);
    lenDown.setBounds(230, 600, 32, 28); lenUp.setBounds(370, 600, 32, 28); spdBtn.setBounds(420, 600, 70, 28);
    machBtn.setBounds(860, 108, 330, 30);
    cntDown.setBounds(230, 352, 36, 36); cntUp.setBounds(356, 352, 36, 36); transBtn.setBounds(400, 352, 130, 36); gridBtn.setBounds(538, 352, 170, 36);
    for (int k = 0; k < 8; ++k) pgBtn[k].setBounds(230 + k * 118, 546, 110, 28);
    linBtn.setBounds(716, 352, 150, 36); rndBtn.setBounds(874, 352, 150, 36);
    instBtn.setBounds(230, 352, 200, 36); rrBtn.setBounds(438, 352, 200, 36);
    wtLoad[0].setBounds(230, 352, 225, 36); wtMake[0].setBounds(461, 352, 225, 36); wtLoad[1].setBounds(710, 352, 225, 36); wtMake[1].setBounds(941, 352, 249, 36);
    for (int i = 0; i < 9; ++i) subBtns[i].setBounds(subBtnRect(i));
}

void DigivertEditor::paint(juce::Graphics& g) { g.fillAll(pal::bg); }

void DigivertEditor::Content::paint(juce::Graphics& g) {
    auto& e = ed; auto& pr = e.proc;
    g.fillAll(pal::bg);
    g.setColour(pal::accent); g.setFont(juce::FontOptions(30.0f, juce::Font::bold)); g.drawText("DIGIVERT", 14, 10, 220, 40, juce::Justification::centredLeft);
    g.setColour(pal::dim); g.setFont(juce::FontOptions(14.0f)); g.drawText("stage 5.2 build", 196, 22, 140, 20, juce::Justification::centredLeft);
    {   // what's playing: pattern / chain / song position
        juce::String ms; const int md = pr.mode();
        if (md == DigivertProcessor::MODE_SONG) { const int r = pr.songRow(); ms = "SONG " + juce::String(pr.curSong + 1) + (pr.engine.songEnded.load() ? "  END" : r >= 0 ? "  ROW " + juce::String(r + 1) + "/" + juce::String((int)pr.songs[pr.curSong].rows.size()) : juce::String()); }
        else if (md == DigivertProcessor::MODE_CHAIN) ms = "CHAIN (" + juce::String((int)pr.chain.size()) + ")";
        else { const int c = pr.cuedSlot(); ms = c >= 0 ? "NEXT " + DigivertProcessor::patName(c) : juce::String(); }
        g.setColour(md == DigivertProcessor::MODE_PATTERN ? pal::lock : pal::play); g.setFont(juce::FontOptions(14.0f, juce::Font::bold)); g.drawText(ms, 664, 12, 172, 34, juce::Justification::centredLeft); }
    // tracks
    for (int t = 0; t < NUM_TRACKS; ++t) {
        auto r = e.trackRect(t).toFloat(); const bool on = t == e.track;
        g.setColour(on ? pal::accent.withAlpha(0.85f) : pal::panel); g.fillRoundedRectangle(r, 6);
        if (t == 8 || t == 12 || t == 15) { g.setColour(pal::dim.withAlpha(0.4f)); g.drawLine(r.getX(), r.getY() - 2, r.getRight(), r.getY() - 2, 1); }
        g.setColour(on ? pal::bg : pal::text); g.setFont(juce::FontOptions(14.0f, juce::Font::bold));
        g.drawText(kTrackNames[t], r.reduced(8, 0).toNearestInt(), juce::Justification::centredLeft);
        g.setFont(juce::FontOptions(12.0f)); g.setColour(on ? pal::bg : pal::dim);
        juce::String sub = t < 8 ? pr.sampleName(t) : t < 12 ? juce::String(kFx[(int)pr.getParam(t, FX1T)].name) : t < 15 ? juce::String(kFx[(int)pr.getParam(t, FX1T)].name) : juce::String("main FX + out");
        g.drawFittedText(sub, r.reduced(8, 0).withTrimmedLeft(72).withTrimmedRight(26).toNearestInt(), juce::Justification::centredRight, 1);
        { const auto mr = e.muteRect(t).toFloat(); const bool mu = pr.isMuted(t);
          g.setColour(mu ? pal::note : (on ? pal::bg.withAlpha(0.35f) : pal::panel2)); g.fillRoundedRectangle(mr, 4);
          g.setColour(mu ? pal::text : (on ? pal::bg : pal::dim)); g.setFont(juce::FontOptions(12.0f, juce::Font::bold)); g.drawText("M", mr.toNearestInt(), juce::Justification::centred); }
        if (pr.playStep[t].load() >= 0 && !pr.uiPat.t[t].steps[pr.playStep[t].load()].empty()) { g.setColour(pal::play); g.fillEllipse(r.getRight() - 6, r.getY() + 4, 4, 4); }
    }
    // page tabs
    for (int i = 0; i < 7; ++i) { auto r = e.pageTabRect(i).toFloat(); g.setColour(i == e.page ? pal::accent : pal::panel); g.fillRoundedRectangle(r, 6);
        g.setColour(i == e.page ? pal::bg : pal::text); g.setFont(juce::FontOptions(15.0f, juce::Font::bold)); g.drawText(kPageNames[i], r.toNearestInt(), juce::Justification::centred); }
    for (int i = 0; i < e.numSub(); ++i) { auto r = e.subTabRect(i).toFloat(); const bool on = i == std::min(e.sub, e.numSub() - 1);
        g.setColour(on ? pal::panel2.brighter(0.2f) : pal::panel); g.fillRoundedRectangle(r, 5);
        g.setColour(on ? pal::accent : pal::dim); g.setFont(juce::FontOptions(13.0f, juce::Font::bold)); g.drawText(e.subTitle(i), r.toNearestInt(), juce::Justification::centred); }
    // SRC > WAVE: waveform, markers, slices
    if (e.waveVisible() && isWtMachine(e.machine())) {
        // wavetable view: a stack of the table's waves, with the one POS picks drawn on top
        const int nP = e.machine() == M_WAVEFINDER ? 2 : 1;
        for (int o = 0; o < nP; ++o) {
            const auto pr2 = e.wtPanelRect(o); g.setColour(pal::panel); g.fillRoundedRectangle(pr2.toFloat(), 8);
            const int slot = (int)std::round(e.paramValue(o ? WT2 : WT1)); auto w = pr.wtTable(slot);
            const auto area = pr2.reduced(14, 10).withTrimmedBottom(24);
            g.setColour(pal::text); g.setFont(juce::FontOptions(13.0f));
            const juce::String head = (nP > 1 ? "OSC " + juce::String(o + 1) + ": " : juce::String()) + (w ? juce::String(slot) + " " + pr.wtName(slot) + "  |  " + juce::String(w->frames) + (w->frames == 1 ? " wave" : " waves") + (w->raw ? ", raw" : "") : juce::String("no table"));
            g.drawFittedText(head, pr2.reduced(10, 4).removeFromBottom(22), juce::Justification::centredLeft, 1);
            if (!w) continue;
            const float depth = 46.0f; const auto base = area.withTrimmedTop((int)depth).withTrimmedRight((int)depth).toFloat();
            auto wavePath = [&](float frame, juce::Point<float> off) { juce::Path pth; const int Wd = (int)base.getWidth();
                for (int x = 0; x <= Wd; x += 2) { const float y = w->read(0, frame, (float)x / (float)(Wd + 1)); const float px = base.getX() + (float)x + off.x, py = base.getCentreY() - y * base.getHeight() * 0.45f + off.y;
                    if (x == 0) pth.startNewSubPath(px, py); else pth.lineTo(px, py); } return pth; };
            const int shown = std::min(w->frames, 16);
            for (int j = shown - 1; j >= 0; --j) { const float fr = shown > 1 ? (float)j / (float)(shown - 1) * (float)(w->frames - 1) : 0.0f; const float k = shown > 1 ? (float)j / (float)(shown - 1) : 0.0f;
                g.setColour(pal::dim.withAlpha(0.25f + 0.2f * (1 - k))); g.strokePath(wavePath(fr, {k * depth, -k * depth}), juce::PathStrokeType(1.0f)); }
            const float pos = juce::jlimit(0.0f, 1.0f, e.paramValue(o ? O2PS : O1PS) / 127.0f);
            g.setColour(pal::accent); g.strokePath(wavePath(pos * (float)(w->frames - 1), {pos * depth, -pos * depth}), juce::PathStrokeType(2.2f));
        }
    }
    else if (e.waveVisible()) {
        const auto wr = e.waveRect(); g.setColour(pal::panel); g.fillRoundedRectangle(wr.toFloat(), 8);
        const int mach = e.machine(); const Sample* smp = nullptr; InstPtr keep; SamplePtr keepS;
        if (mach == M_MULTI || mach == M_SUB) { keep = pr.instrument(e.track);
            if (keep) { int zi = -1; if (mach == M_SUB) zi = std::max(0, e.subSel); else { int best = 1 << 20; for (int i = 0; i < (int)keep->zones.size(); ++i) { const int d = std::abs(keep->zones[(size_t)i].root - 60); if (d < best) { best = d; zi = i; } } }
                if (zi >= 0 && zi < (int)keep->zones.size() && !keep->zones[(size_t)zi].layers.empty() && !keep->zones[(size_t)zi].layers[0].regs.empty()) smp = keep->zones[(size_t)zi].layers[0].regs[0].s; } }
        else { keepS = pr.slotSample(e.currentSlot()); smp = keepS.get(); }
        const auto area = wr.reduced(8).withTrimmedBottom(26); const int W = area.getWidth();
        if (smp && smp->len() > 1) {
            if (smp != e.waveSmp || (int)e.waveMin.size() != W) {
                e.waveSmp = smp; e.waveMin.assign((size_t)W, 0.0f); e.waveMax.assign((size_t)W, 0.0f);
                const int n = smp->len();
                for (int x = 0; x < W; ++x) { const int a = (int)((juce::int64)x * n / W), b = std::max(a + 1, (int)((juce::int64)(x + 1) * n / W)); float mn = 0, mx = 0;
                    for (int i = a; i < b && i < n; i += std::max(1, (b - a) / 64)) { mn = std::min(mn, smp->L[(size_t)i]); mx = std::max(mx, smp->L[(size_t)i]); }
                    e.waveMin[(size_t)x] = mn; e.waveMax[(size_t)x] = mx; }
            }
            float pk = 1e-6f; for (int x = 0; x < W; ++x) pk = std::max(pk, std::max(-e.waveMin[(size_t)x], e.waveMax[(size_t)x]));
            const float cy = (float)area.getCentreY(), hh = area.getHeight() * 0.48f / pk;
            auto fx = [&](double f) { return (float)area.getX() + (float)(f * W); };
            // slices / grid shading
            if (mach == M_SLICE) { const auto& ss = pr.uiPat.slices[e.track];
                for (int i = 0; i < ss.n; ++i) { const float x0 = fx(ss.st[i]), x1 = fx(ss.en[i]);
                    g.setColour((i == e.selSlice ? pal::sel : (i % 2 ? pal::panel2 : pal::panel2.brighter(0.08f))).withAlpha(i == e.selSlice ? 0.35f : 1.0f)); g.fillRect(x0, (float)area.getY(), std::max(1.0f, x1 - x0), (float)area.getHeight());
                    g.setColour(pal::text); g.drawLine(x0, (float)area.getY(), x0, (float)area.getBottom(), 1.5f);
                    g.setColour(pal::lock.withAlpha(0.8f)); const float xl = fx(ss.lp[i]); if (std::fabs(xl - x0) > 1) { for (float yy = (float)area.getY(); yy < area.getBottom(); yy += 8) g.drawLine(xl, yy, xl, yy + 4, 1.0f); }
                    g.setColour(pal::dim); g.setFont(juce::FontOptions(11.0f, juce::Font::bold)); g.drawText(juce::String(i + 1), (int)x0 + 3, area.getY() + 2, 30, 14, juce::Justification::left); } }
            if (mach == M_GRID) { const int gN = (int)std::round(e.paramValue(GRID)); g.setColour(pal::dim.withAlpha(0.6f)); for (int i = 1; i < gN; ++i) { const float xx = fx((double)i / gN); g.drawLine(xx, (float)area.getY(), xx, (float)area.getBottom(), 1.0f); } }
            g.setColour(pal::accent.withAlpha(0.9f));
            for (int x = 0; x < W; ++x) g.drawVerticalLine(area.getX() + x, cy - e.waveMax[(size_t)x] * hh, cy - e.waveMin[(size_t)x] * hh + 1);
            auto marker = [&](double f, juce::Colour c, const char* lbl) { const float xx = fx(f); g.setColour(c); g.drawLine(xx, (float)area.getY(), xx, (float)area.getBottom(), 2.0f);
                g.setFont(juce::FontOptions(11.0f, juce::Font::bold)); g.drawText(lbl, (int)xx + 3, area.getBottom() - 16, 40, 14, juce::Justification::left); };
            if (mach == M_SINGLE || mach == M_REPITCH || mach == M_STRETCH || mach == M_STRETCHER) { marker(e.paramValue(STRT) / 127.0, pal::play, "STRT"); marker(e.paramValue(ENDP) / 127.0, pal::note, "END"); }
            if (mach == M_SINGLE) { marker(e.paramValue(LSTR) / 127.0, pal::lock, "LSTR"); marker(e.paramValue(LEND) / 127.0, pal::lock, "LEND"); }
            if (mach == M_GRAINER) marker(e.paramValue(GPOS) / 127.0, pal::play, "POS");
            if (mach == M_SUB) { marker(e.paramValue(STRT) / 127.0, pal::play, "STRT"); marker(e.paramValue(ENDP) / 127.0, pal::note, "END"); }
        } else { g.setColour(pal::dim); g.setFont(juce::FontOptions(16.0f)); g.drawText("no sample", area, juce::Justification::centred); }
        g.setColour(pal::text); g.setFont(juce::FontOptions(13.0f));
        g.drawFittedText(e.waveInfo(), wr.reduced(10, 4).removeFromBottom(22), juce::Justification::centredLeft, 1);
        if (mach == M_SLICE) { g.setColour(pal::text); g.setFont(juce::FontOptions(15.0f, juce::Font::bold)); g.drawText(juce::String(e.sliceCount), 266, 352, 90, 36, juce::Justification::centred); }
    }
    if (e.subMode()) { g.setColour(pal::dim); g.setFont(juce::FontOptions(12.0f)); g.drawText(e.subSel < 0 ? "Editing the SUPER track (shared FX, routing, level)" : "Editing subtrack " + juce::String(e.subSel + 1) + ": its lane and its own settings", 230, 528, 900, 18, juce::Justification::centredLeft); }
    // step editor title
    if (e.stepSel >= 0) { g.setColour(pal::sel); g.setFont(juce::FontOptions(14.0f, juce::Font::bold));
        g.drawText("STEP " + juce::String(e.stepSel + 1) + " selected: the knobs above now set LOCKS for this step", 230, 402, 900, 18, juce::Justification::centredLeft); }
    else if (e.pulseSlot() < 0 && !e.arpEditorVisible() && !e.ctlPageVisible()) { g.setColour(pal::dim); g.setFont(juce::FontOptions(14.0f)); g.drawText("Right-click a step to select it and lock settings for that step.", 230, 402, 900, 18, juce::Justification::centredLeft); }
    // sequencer header
    const auto& ts = pr.uiPat.t[e.track];
    g.setColour(pal::text); g.setFont(juce::FontOptions(15.0f, juce::Font::bold));
    g.drawText("LEN " + juce::String(ts.length), 264, 600, 104, 28, juce::Justification::centred);
    const int pages = (ts.length + 15) / 16;
    for (int i = 0; i < pages; ++i) { auto r = e.seqPageRect(i).toFloat(); g.setColour(i == e.seqPage ? pal::accent : pal::panel); g.fillRoundedRectangle(r, 4);
        g.setColour(i == e.seqPage ? pal::bg : pal::dim); g.setFont(juce::FontOptions(12.0f, juce::Font::bold)); g.drawText(juce::String(i + 1), r.toNearestInt(), juce::Justification::centred); }
    const int ps = pr.playStep[e.track].load();
    const bool eucOn = !e.subMode() || e.subSel < 0 ? pr.getParam(e.track, EUC) >= 0.5f : false;
    auto eucGen = [&](int j) {   // the same rule the engine uses
        const int L = std::max<int>(1, ts.length), jj = (((j - (int)pr.getParam(e.track, TRO)) % L) + L) % L, op = (int)pr.getParam(e.track, EOP);
        const bool a = eucHit(jj, (int)pr.getParam(e.track, PL1), L, (int)pr.getParam(e.track, RO1)), b = eucHit(jj, (int)pr.getParam(e.track, PL2), L, (int)pr.getParam(e.track, RO2));
        return op == 0 ? (a || b) : op == 1 ? (a != b) : op == 2 ? (a && b) : (a && !b); };
    if (eucOn && !e.subMode()) { g.setColour(pal::sel); g.setFont(juce::FontOptions(13.0f, juce::Font::bold)); g.drawText("EUCLIDEAN", 900, 600, 120, 28, juce::Justification::centredLeft); }
    for (int s = 0; s < 16; ++s) {
        const int idx = e.seqPage * 16 + s; auto r = e.stepRect(s).toFloat();
        const bool inRange = idx < ts.length; const auto& st = e.laneSteps()[std::min(idx, MAX_STEPS - 1)];
        juce::Colour c = !inRange ? pal::bg.brighter(0.04f) : st.kind == 1 ? pal::note : st.kind == 2 ? pal::lock : pal::panel;
        if (eucOn && !e.subMode() && inRange) c = eucGen(idx) ? pal::sel : pal::panel.withAlpha(st.empty() ? 1.0f : 0.6f);
        g.setColour(c); g.fillRoundedRectangle(r, 6);
        if (idx == e.stepSel) { g.setColour(pal::sel); g.drawRoundedRectangle(r.reduced(1), 6, 3); }
        if (idx == ps) { g.setColour(pal::play); g.drawRoundedRectangle(r.reduced(4), 5, 2); }
        if (inRange && st.nLocks > 0) { g.setColour(pal::bg); g.fillEllipse(r.getRight() - 12, r.getY() + 6, 6, 6); }
        if (inRange && (st.cond || st.rtrg || st.micro)) { g.setColour(pal::bg.withAlpha(0.8f)); g.setFont(juce::FontOptions(10.0f, juce::Font::bold));
            g.drawText(juce::String(st.cond ? "C" : "") + (st.rtrg ? "R" : "") + (st.micro ? "u" : ""), r.reduced(4).toNearestInt(), juce::Justification::bottomLeft); }
        g.setColour(s % 4 == 0 ? pal::text : pal::dim); g.setFont(juce::FontOptions(11.0f)); g.drawText(juce::String(idx + 1), r.translated(0, 66).withHeight(14).toNearestInt(), juce::Justification::centred);
    }
    if (e.ctlPageVisible()) {
        static const char* sn[6] = {"KEY TRACKING", "VELOCITY", "PITCH BEND", "AFTERTOUCH", "MOD WHEEL", "BREATH"};
        for (int i = 0; i < 6; ++i) { const auto r = e.ctlSrcRect(i).toFloat(); bool used = false; for (int k = 0; k < 4; ++k) used |= e.proc.getParam(e.track, KT1D + i * 8 + k) > 0.5f && std::fabs(e.proc.getParam(e.track, KT1A + i * 8 + k)) > 0.5f;
            g.setColour(i == e.ctlSrc ? pal::accent : pal::panel2); g.fillRoundedRectangle(r, 5);
            g.setColour(i == e.ctlSrc ? pal::bg : used ? pal::text : pal::dim); g.setFont(juce::FontOptions(13.0f, juce::Font::bold)); g.drawText(sn[i], r.toNearestInt(), juce::Justification::centred);
            if (used && i != e.ctlSrc) { g.setColour(pal::play); g.fillEllipse(r.getRight() - 12, r.getY() + 5, 6, 6); } }
        g.setColour(pal::dim); g.setFont(juce::FontOptions(13.0f));
        g.drawFittedText("Pick a source above. DEST 1-4 choose the parameters it moves, DEP 1-4 how far (either way). Key tracking is centred on middle C (C5 in FL). Pitch bend also bends the pitch by PB.DEP (SETUP 2).", 230, 446, 958, 36, juce::Justification::topLeft, 2);
    }
    if (e.arpEditorVisible()) {
        const int alen = juce::jlimit(1, 16, (int)e.proc.getParam(e.track, ALEN)), mutes = (int)e.proc.getParam(e.track, AMSK);
        g.setColour(pal::dim); g.setFont(juce::FontOptions(13.0f));
        g.drawText("ARP STEPS: drag a step up or down to transpose the note it plays (semitones), right-click to mute it, double-click to reset. A.LEN sets how many are used.", 230, 404, 958, 18, juce::Justification::centredLeft);
        for (int i = 0; i < 16; ++i) {
            const auto r = e.arpRect(i).toFloat(); const bool in = i < alen, mu = (mutes >> i) & 1;
            g.setColour(pal::panel2.withAlpha(in ? 1.0f : 0.4f)); g.fillRoundedRectangle(r, 5);
            const float cy = r.getCentreY(), ofs = e.proc.getParam(e.track, AO1 + i), h = (r.getHeight() / 2 - 8) * std::fabs(ofs) / 24.0f;
            g.setColour(pal::dim.withAlpha(0.5f)); g.fillRect(r.getX() + 4, cy, r.getWidth() - 8, 1.0f);
            if (!mu && std::fabs(ofs) > 0.5f) { g.setColour(pal::accent.withAlpha(in ? 1.0f : 0.35f)); g.fillRoundedRectangle(r.getX() + 6, ofs > 0 ? cy - h : cy, r.getWidth() - 12, std::max(2.0f, h), 3); }
            if (mu) { g.setColour(pal::note.withAlpha(in ? 0.9f : 0.4f)); g.drawLine(r.getX() + 10, r.getY() + 20, r.getRight() - 10, r.getBottom() - 20, 2.5f); g.drawLine(r.getRight() - 10, r.getY() + 20, r.getX() + 10, r.getBottom() - 20, 2.5f); }
            g.setColour(in ? pal::text : pal::dim); g.setFont(juce::FontOptions(11.0f, juce::Font::bold));
            g.drawText(juce::String(i + 1), r.toNearestInt().removeFromTop(16), juce::Justification::centred);
            g.drawText(mu ? juce::String("OFF") : (ofs > 0.5f ? "+" : "") + juce::String((int)std::lround(ofs)), r.toNearestInt().removeFromBottom(16), juce::Justification::centred);
        }
    }
    if (const int sl = e.pulseSlot(); sl >= 0) {
        const uint8_t* pg = e.proc.uiPat.t[e.track].pulse[sl]; const int len = juce::jlimit(1, 16, (int)e.proc.getParam(e.track, (sl ? F2A : F1A) + 6));
        g.setColour(pal::dim); g.setFont(juce::FontOptions(13.0f));
        g.drawText("PULSE GATE PATTERN (used when PATT = EDIT): click a step to open or close it, drag up or down to set its strength", 230, 404, 958, 18, juce::Justification::centredLeft);
        for (int i = 0; i < 16; ++i) {
            const auto r = e.pulseRect(i).toFloat(); const bool in = i < len;
            g.setColour(pal::panel2.withAlpha(in ? 1.0f : 0.4f)); g.fillRoundedRectangle(r, 5);
            if (pg[i] > 0) { const float h = (r.getHeight() - 6) * pg[i] / 127.0f; g.setColour(pal::accent.withAlpha(in ? 1.0f : 0.3f)); g.fillRoundedRectangle(r.getX() + 3, r.getBottom() - 3 - h, r.getWidth() - 6, h, 4); }
            g.setColour(in ? pal::text : pal::dim); g.setFont(juce::FontOptions(11.0f)); g.drawText(juce::String(i + 1), r.toNearestInt().removeFromTop(16), juce::Justification::centred);
        }
    }
    g.setColour(pal::dim); g.setFont(juce::FontOptions(12.0f));
    g.drawFittedText(kStepHelp, 230, 724, 958, 32, juce::Justification::centredLeft, 2);
}

void DigivertEditor::Content::mouseDown(const juce::MouseEvent& ev) {
    if (ev.eventComponent != this) return;
    auto& e = ed; const auto p = ev.getPosition();
    e.proc.noteUserActivity();
    for (int t = 0; t < NUM_TRACKS; ++t) if (e.muteRect(t).contains(p)) { e.proc.toggleMute(t); repaint(); return; }
    for (int t = 0; t < NUM_TRACKS; ++t) if (e.trackRect(t).contains(p)) { e.selectTrack(t); if (ev.mods.isPopupMenu()) e.trackMenu(t); return; }
    if (e.ctlPageVisible()) for (int i = 0; i < 6; ++i) if (e.ctlSrcRect(i).contains(p)) { e.ctlSrc = i; e.refreshKnobs(); repaint(); return; }
    if (e.arpEditorVisible()) for (int i = 0; i < 16; ++i) if (e.arpRect(i).contains(p)) {
        if (ev.mods.isPopupMenu()) { const int m = (int)e.proc.getParam(e.track, AMSK) ^ (1 << i); e.proc.setParam(e.track, AMSK, (float)m); }
        else { e.arpDrag = i; mouseDrag(ev); }
        repaint(); return; }
    if (e.waveVisible() && e.machine() == M_SLICE && e.waveRect().contains(p)) {
        auto& ss = e.proc.uiPat.slices[e.track]; const auto wr = e.waveRect().reduced(8);
        const float f = juce::jlimit(0.0f, 1.0f, (float)(ev.position.x - wr.getX()) / (float)wr.getWidth());
        const int at = sliceAt(ss, f);
        if (ev.mods.isPopupMenu()) {   // remove the slice area (the audio stays)
            if (at >= 0) { for (int k = at; k < ss.n - 1; ++k) { ss.st[k] = ss.st[k + 1]; ss.en[k] = ss.en[k + 1]; ss.lp[k] = ss.lp[k + 1]; } --ss.n; e.selSlice = -1; e.proc.patternChanged(); repaint(); }
            return; }
        if (ev.mods.isAltDown() && at >= 0) { e.dragSlice = at; e.dragKind = 2; e.selSlice = at; mouseDrag(ev); return; }
        const float tol = 6.0f / (float)wr.getWidth();
        for (int i = 0; i < ss.n; ++i) if (std::fabs(ss.st[i] - f) < tol) { e.dragSlice = i; e.dragKind = 0; e.selSlice = i; repaint(); return; }
        if (ss.n > 0 && std::fabs(ss.en[ss.n - 1] - f) < tol) { e.dragSlice = ss.n - 1; e.dragKind = 1; repaint(); return; }
        e.selSlice = at; repaint(); return;
    }
    if (const int sl = e.pulseSlot(); sl >= 0) for (int i = 0; i < 16; ++i) if (e.pulseRect(i).contains(p)) {
        uint8_t& lv = e.proc.uiPat.t[e.track].pulse[sl][i];
        lv = ev.mods.isPopupMenu() ? 0 : (lv > 0 ? 0 : 127); if (!ev.mods.isPopupMenu() && lv > 0) e.pgDrag = i;
        e.proc.patternChanged(); repaint(); return; }
    for (int i = 0; i < 7; ++i) if (e.pageTabRect(i).contains(p) && ev.mods.isPopupMenu()) {
        juce::PopupMenu m; m.addItem(1, "Recall this page from MEMORIZE", e.proc.hasMemo());
        m.showMenuAsync(juce::PopupMenu::Options(), [safe = juce::Component::SafePointer<DigivertEditor>(&e), i](int r) {
            if (safe && r == 1) { safe->proc.recallPage(safe->track, i); safe->refreshKnobs(); safe->content.repaint(); } });
        return; }
    for (int i = 0; i < 7; ++i) if (e.pageTabRect(i).contains(p)) { if (e.page == i) e.sub = (e.sub + 1) % e.numSub(); else { e.page = i; e.sub = 0; } e.refreshKnobs(); repaint(); return; }
    for (int i = 0; i < e.numSub(); ++i) if (e.subTabRect(i).contains(p)) { e.sub = i; e.refreshKnobs(); repaint(); return; }
    const int pages = (e.proc.uiPat.t[e.track].length + 15) / 16;
    for (int i = 0; i < pages; ++i) if (e.seqPageRect(i).contains(p)) { e.seqPage = i; repaint(); return; }
    for (int s = 0; s < 16; ++s) if (e.stepRect(s).contains(p)) { e.stepClicked(e.seqPage * 16 + s, ev); return; }
}
void DigivertEditor::Content::mouseUp(const juce::MouseEvent&) { ed.arpDrag = -1; if (ed.dragSlice >= 0) { ed.dragSlice = -1; ed.proc.patternChanged(); } if (ed.pgDrag >= 0) { ed.pgDrag = -1; ed.proc.patternChanged(); } }

void DigivertEditor::Content::mouseMove(const juce::MouseEvent& ev) {
    auto& e = ed; const bool onWave = e.waveVisible() && e.waveRect().contains(ev.getPosition());
    setTooltip(onWave && e.machine() == M_SLICE ? "Slice editor: drag a white marker to move a slice start (it moves the previous slice's end with it). Double-click to split a slice in two. "
                                                  "Right-click a slice to remove it (the audio stays). Alt-drag inside a slice to set its loop point (yellow, used by the loop play modes)."
               : onWave && isWtMachine(e.machine()) ? "The wavetable: its waves stacked from first (front) to last (back). The orange wave is the one POS picks (before any animation). Drop an audio file here to load it as a table"
                                                     + juce::String(e.machine() == M_WAVEFINDER ? " (on the right panel = oscillator 2)." : ".")
               : onWave ? "The sample this track plays, with its start, end and loop points." : juce::String());
}


void DigivertEditor::Content::mouseDrag(const juce::MouseEvent& ev) {
    auto& e = ed;
    if (e.arpDrag >= 0) { const auto r = e.arpRect(e.arpDrag);
        const float f = juce::jlimit(-1.0f, 1.0f, (float)(r.getCentreY() - ev.getPosition().y) / (float)(r.getHeight() / 2 - 8));
        e.proc.setParam(e.track, AO1 + e.arpDrag, (float)std::lround(f * 24.0f)); e.proc.noteUserActivity(); repaint(); return; }
    if (e.pgDrag >= 0) { const int sl = e.pulseSlot(); if (sl < 0) return;
        const auto r = e.pulseRect(e.pgDrag); const float f = juce::jlimit(0.0f, 1.0f, (float)(r.getBottom() - 3 - ev.getPosition().y) / (float)(r.getHeight() - 6));
        e.proc.uiPat.t[e.track].pulse[sl][e.pgDrag] = (uint8_t)juce::jlimit(1, 127, (int)std::lround(f * 127.0f)); e.proc.patternChanged(); repaint(); return; }
    if (e.dragSlice < 0 || e.track >= 8) return;
    auto& ss = e.proc.uiPat.slices[e.track]; const auto wr = e.waveRect().reduced(8);
    const float f = juce::jlimit(0.0f, 1.0f, (float)(ev.position.x - wr.getX()) / (float)wr.getWidth()); const float gap = 0.0005f;
    const int i = e.dragSlice; if (i >= ss.n) return;
    if (e.dragKind == 0) {
        const float lo = i > 0 ? ss.st[i - 1] + gap : 0.0f, hi = ss.en[i] - gap;
        const float old = ss.st[i]; const float nv = juce::jlimit(lo, std::max(lo, hi), f);
        if (i > 0 && std::fabs(ss.en[i - 1] - old) < 1e-6f) ss.en[i - 1] = nv;     // linked to the previous slice's end
        ss.st[i] = nv; if (ss.lp[i] < nv || std::fabs(ss.lp[i] - old) < 1e-6f) ss.lp[i] = nv;
    } else if (e.dragKind == 1) ss.en[i] = juce::jlimit(ss.st[i] + gap, 1.0f, f);
    else ss.lp[i] = juce::jlimit(ss.st[i], ss.en[i], f);
    e.proc.patternChanged(); repaint();
}

void DigivertEditor::Content::mouseDoubleClick(const juce::MouseEvent& ev) {
    auto& e = ed;
    if (e.arpEditorVisible()) for (int i = 0; i < 16; ++i) if (e.arpRect(i).contains(ev.getPosition())) { e.proc.setParam(e.track, AO1 + i, 0); repaint(); return; } if (!e.waveVisible() || e.machine() != M_SLICE || !e.waveRect().contains(ev.getPosition())) return;
    auto& ss = e.proc.uiPat.slices[e.track]; const auto wr = e.waveRect().reduced(8);
    const float f = juce::jlimit(0.0f, 1.0f, (float)(ev.position.x - wr.getX()) / (float)wr.getWidth());
    if (ss.n == 0) { ss.n = 1; ss.st[0] = 0; ss.en[0] = 1; ss.lp[0] = 0; }
    const int i = sliceAt(ss, f); if (i < 0 || ss.n >= MAX_SLICES || f - ss.st[i] < 0.001f || ss.en[i] - f < 0.001f) return;
    for (int k = ss.n; k > i + 1; --k) { ss.st[k] = ss.st[k - 1]; ss.en[k] = ss.en[k - 1]; ss.lp[k] = ss.lp[k - 1]; }
    ss.st[i + 1] = f; ss.en[i + 1] = ss.en[i]; ss.lp[i + 1] = f; ss.en[i] = f; if (ss.lp[i] > f) ss.lp[i] = ss.st[i]; ++ss.n;
    e.selSlice = i + 1; e.proc.patternChanged(); e.proc.noteUserActivity(); repaint();
}

void DigivertEditor::stepClicked(int s, const juce::MouseEvent& ev) {
    auto& ts = proc.uiPat.t[track]; if (s >= ts.length) return;
    auto& st = laneSteps()[s];
    if (ev.mods.isPopupMenu()) { selectStep(s); return; }
    if (!subMode() && proc.getParam(track, EUC) >= 0.5f) { selectStep(stepSel == s ? -1 : s); return; }   // Euclidean mode: trigs come from the generators; click selects a step for locks
    if (ev.mods.isCommandDown() || ev.mods.isCtrlDown()) st.kind = st.kind == 2 ? 0 : 2;
    else { if (st.kind == 1) { st = Step(); if (stepSel == s) stepSel = -1; } else st.kind = 1; }
    if (st.kind == 0) st = Step();
    proc.patternChanged(); proc.noteUserActivity(); refreshKnobs(); content.repaint();
}

void DigivertEditor::loadSampleDialog() {
    if (track >= 8) return;
    const int mach = machine();
    if (mach == M_MULTI || (mach == M_SUB && subSel < 0)) { loadInstrumentDialog(); return; }
    if (isWtMachine(mach)) { loadWtDialog(mach == M_WAVEFINDER && page == 1 && sub == 1 ? 1 : 0, false); return; }
    chooser = std::make_unique<juce::FileChooser>("Load sample", juce::File(), "*.wav;*.aif;*.aiff;*.flac");
    const int t = track, sb = mach == M_SUB ? subSel : -1, step = stepSel;
    chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
        [safe = juce::Component::SafePointer<DigivertEditor>(this), t, sb, step](const juce::FileChooser& fc) {
            if (!safe) return; const auto f = fc.getResult(); if (!f.existsAsFile()) return;
            const bool ok = sb >= 0 ? safe->proc.setSubtrackSample(t, sb, f) : safe->proc.loadSample(t, f, step) > 0;
            if (ok) { safe->proc.noteUserActivity(); safe->refreshKnobs(); safe->content.repaint(); } });
}

juce::Rectangle<int> DigivertEditor::wtPanelRect(int osc) const {
    if (machine() == M_WAVEFINDER) return {230 + osc * 484, 142, 476, 204};
    return waveRect();
}

void DigivertEditor::loadWtDialog(int osc, bool generate) {
    if (track >= 8) return;
    chooser = std::make_unique<juce::FileChooser>(generate ? "Make a wavetable from a sample" : "Load wavetable", juce::File(), "*.wav;*.aif;*.aiff;*.flac");
    const int t = track, step = stepSel;
    chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
        [safe = juce::Component::SafePointer<DigivertEditor>(this), t, step, osc, generate](const juce::FileChooser& fc) {
            if (!safe) return; const auto f = fc.getResult(); if (!f.existsAsFile()) return;
            if (safe->proc.loadWavetable(t, f, osc, step, generate) > 0) { safe->proc.noteUserActivity(); safe->refreshKnobs(); safe->content.repaint(); } });
}

void DigivertEditor::filesDropped(const juce::StringArray& files, int x, int y) {
    const auto p = content.getLocalPoint(this, juce::Point<int>(x, y));
    if (files.isEmpty()) return;
    // onto a subtrack button: that subtrack (and the next ones for several files)
    if (subMode()) for (int i = 1; i < 9; ++i) if (subBtnRect(i).contains(p)) {
        for (int k = 0; k < files.size() && i - 1 + k < NUM_SUB; ++k) proc.setSubtrackSample(track, i - 1 + k, juce::File(files[k]));
        proc.noteUserActivity(); refreshKnobs(); content.repaint(); return; }
    int t = track; bool onTrack = false; for (int i = 0; i < 8; ++i) if (trackRect(i).contains(p)) { t = i; onTrack = true; }
    if (t >= 8) return;
    const juce::File f0(files[0]); const int mach = (int)std::round(proc.getParam(t, MACH));
    if (isWtMachine(mach)) {      // onto osc 2's panel = osc 2; with a step selected = a table lock
        const int osc = (!onTrack && t == track && waveVisible() && mach == M_WAVEFINDER && wtPanelRect(1).contains(p)) || (!onTrack && t == track && mach == M_WAVEFINDER && page == 1 && sub == 1) ? 1 : 0;
        proc.loadWavetable(t, f0, osc, (!onTrack && t == track) ? stepSel : -1);
        proc.noteUserActivity(); refreshKnobs(); content.repaint(); return;
    }
    if (mach == M_MULTI || mach == M_SUB) {
        if (mach == M_SUB && !f0.isDirectory() && !f0.hasFileExtension("sfz")) { const int first = t == track ? std::max(0, subSel) : 0;
            for (int k = 0; k < files.size() && first + k < NUM_SUB; ++k) proc.setSubtrackSample(t, first + k, juce::File(files[k])); }
        else proc.loadInstrument(t, f0);
    } else if (!onTrack && t == track && stepSel >= 0) proc.loadSample(t, f0, stepSel);      // onto the editor with a step selected: sample lock
    else for (int i = 0; i < files.size() && t + i < 8; ++i) proc.loadSample(t + i, juce::File(files[i]));
    proc.noteUserActivity(); refreshKnobs(); content.repaint();
}

bool DigivertEditor::keyPressed(const juce::KeyPress& k) {
    if (k.getModifiers().isCommandDown() && (k.getKeyCode() == 'Z' || k.getKeyCode() == 'z')) { if (k.getModifiers().isShiftDown()) proc.redo(); else proc.undo(); refreshKnobs(); content.repaint(); return true; }
    if (k.getModifiers().isCommandDown() && (k.getKeyCode() == 'Y' || k.getKeyCode() == 'y')) { proc.redo(); refreshKnobs(); content.repaint(); return true; }
    return false;
}

void DigivertEditor::timerCallback() {
    undoBtn.setEnabled(proc.canUndo()); redoBtn.setEnabled(proc.canRedo());
    {   // FL may be moving the knobs: keep them live, and re-label them when it changes the machine or an effect
        const int types = track * 1000000 + machine() * 10000 + (int)proc.getParam(track, FX1T) * 100 + (int)proc.getParam(track, FX2T);
        if (types != shownTypes) { if (shownTypes >= 0 && shownTypes / 1000000 == track && shownTypes / 10000 != types / 10000) { subSel = 0; stepSel = -1; } shownTypes = types; refreshKnobs(); content.repaint(); }
        for (auto& k : knobs) if (k.isVisible()) k.repaint();
        swing.repaint(); }
    {   const juce::String pt = "PTN " + DigivertProcessor::patName(proc.activeSlot()); if (ptnBtn.getButtonText() != pt) { ptnBtn.setButtonText(pt); refreshKnobs(); content.repaint(); }
        const int pv = panelView();
        ptnBtn.setColour(juce::TextButton::buttonColourId, pv == 0 ? pal::accent.withAlpha(0.8f) : pal::panel2);
        songBtn.setColour(juce::TextButton::buttonColourId, pv == 1 ? pal::accent.withAlpha(0.8f) : proc.mode() == DigivertProcessor::MODE_SONG ? pal::play.withAlpha(0.5f) : pal::panel2);
        smplBtn.setColour(juce::TextButton::buttonColourId, pv == 2 || pv == 4 ? pal::accent.withAlpha(0.8f) : pal::panel2);
        presetBtn.setEnabled(track < 8); savePresetBtn.setEnabled(track < 8);
        bakeBtn.setVisible(pv < 0 && eucPageVisible() && proc.getParam(track, EUC) >= 0.5f);
        content.repaint(330, 0, 520, 60); }
    content.repaint(0, 60, 220, 620);
    content.repaint(220, 630, 980, 90);
}

// ---------------- stage 5 ----------------
int DigivertEditor::panelView() const {
    if (toolPanel && toolPanel->isVisible()) return toolPanel->view();
    return arrange && arrange->isVisible() ? arrange->view() : -1; }
void DigivertEditor::showPanel(int v) {
    if (!arrange || !toolPanel) return;
    if (v < 0) { arrange->setVisible(false); toolPanel->setVisible(false); refreshKnobs(); content.repaint(); return; }
    if (v >= ToolPanel::V_INST) { arrange->setVisible(false); toolPanel->setView(v); toolPanel->setVisible(true); toolPanel->toFront(false); }
    else { toolPanel->setVisible(false); arrange->setView(v); arrange->setVisible(true); arrange->toFront(false); }
    refreshKnobs(); content.repaint();
}

// ---------------- stage 5.2: knob menu, track menu, transforms ----------------
// Requested by Digitakt / Tonverk owners: put one value on every trig at once (instead of locking trig by trig),
// and clear one parameter's locks without losing the others.
void DigivertEditor::knobMenu(int i) {
    const int pid = knobParam(i); if (pid < 0) return;
    const bool audio = kindOf(track) == TK_AUDIO;
    juce::PopupMenu m;
    m.addSectionHeader(juce::String(kParams[pid].name) + " = " + fmtParam(pid, paramValue(pid)));
    m.addItem(1, "Clear this step's lock", stepSel >= 0 && laneSteps()[stepSel].findLock(pid) != nullptr);
    m.addItem(2, "Lock this value on every trig on this page", audio);
    m.addItem(3, "Lock this value on every trig of the track", audio);
    m.addItem(4, "Clear this knob's locks on the whole track", audio);
    m.addSeparator();
    m.addItem(5, "Reset to default");
    if (isSubParam(pid) && stepSel < 0) {   // subtrack knobs share the automation slots
        const int slot = proc.autoSlotOf(track, subSel, pid);
        if (slot >= 0) m.addItem(6, "Free its FL automation slot (" + juce::String(slot + 1) + ")");
        else if (proc.freeAutoSlots() == 0) m.addItem(-1, "FL automation: all " + juce::String(DigivertProcessor::NUM_AUTO) + " subtrack slots are in use", false);
        else m.addItem(7, "Make it available to FL automation");
    }
    m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&knobs[i]), [safe = juce::Component::SafePointer<DigivertEditor>(this), pid](int r) { if (safe && r > 0) safe->knobMenuResult(pid, r); });
}
void DigivertEditor::knobMenuResult(int pid, int r) {
    const float v = paramValue(pid);
    if (r == 1 && stepSel >= 0) { laneSteps()[stepSel].clearLock(pid); proc.patternChanged(); }
    else if (r == 2 || r == 3) lockAll(pid, v, r == 3);
    else if (r == 4) clearParamLocks(pid);
    else if (r == 6) proc.releaseAutoSlot(proc.autoSlotOf(track, subSel, pid));
    else if (r == 7) { proc.beginEdit(track, subSel, pid); proc.endEdit(); }
    else if (r == 5) { if (stepSel >= 0) { laneSteps()[stepSel].clearLock(pid); proc.patternChanged(); } else setParamValue(pid, Engine::defVal(track, pid)); }
    proc.noteUserActivity(); refreshKnobs(); content.repaint();
}
void DigivertEditor::lockAll(int pid, float v, bool wholeTrack) {
    auto* st = laneSteps(); const int L = std::max<int>(1, proc.uiPat.t[track].length);
    const int a = wholeTrack ? 0 : seqPage * 16, b = wholeTrack ? L : std::min(L, a + 16);
    for (int s = a; s < b; ++s) if (st[s].kind == 1) st[s].setLock(pid, v);
    proc.patternChanged();
}
void DigivertEditor::clearParamLocks(int pid) {
    auto* st = laneSteps();
    for (int s = 0; s < MAX_STEPS; ++s) { st[s].clearLock(pid); if (st[s].kind == 2 && st[s].nLocks == 0) st[s] = Step(); }
    proc.patternChanged();
}

void DigivertEditor::trackMenu(int t) {
    juce::PopupMenu m, sw;
    m.addSectionHeader(kTrackNames[t]);
    m.addItem(1, "Copy track (sound + sequence)");
    m.addItem(2, "Paste track", proc.hasTrackClip());
    for (int o = 0; o < NUM_TRACKS; ++o) if (o != t && kindOf(o) == kindOf(t)) sw.addItem(100 + o, kTrackNames[o]);
    m.addSubMenu("Swap with", sw);
    m.addSeparator();
    m.addItem(3, "Clear this track's sequence");
    m.showMenuAsync(juce::PopupMenu::Options(), [safe = juce::Component::SafePointer<DigivertEditor>(this), t](int r) { if (safe && r > 0) safe->trackMenuResult(t, r); });
}
void DigivertEditor::trackMenuResult(int t, int r) {
    if (r == 1) proc.copyTrack(t);
    else if (r == 2) proc.pasteTrack(t);
    else if (r == 3) { auto& ts = proc.uiPat.t[t]; for (auto& s : ts.steps) s = Step(); if (t < 8) for (auto& lane : proc.uiPat.sub[t]) for (auto& s : lane) s = Step(); proc.patternChanged(); }
    else if (r >= 100) { const int o = r - 100; if (proc.swapTracks(t, o)) selectTrack(o); }
    proc.noteUserActivity(); refreshKnobs(); content.repaint();
}

void DigivertEditor::transformMenu() {
    juce::PopupMenu m;
    auto ops = [](juce::PopupMenu& p, int base) {
        p.addItem(base + 0, "Random velocity: soft (30-80)"); p.addItem(base + 1, "Random velocity: medium (60-110)"); p.addItem(base + 2, "Random velocity: hard (90-127)"); p.addItem(base + 3, "Random velocity: full (1-127)");
        p.addItem(base + 4, "Random velocity: around current +/-15");
        p.addSeparator();
        p.addItem(base + 5, "Velocity ramp up"); p.addItem(base + 6, "Velocity ramp down"); p.addItem(base + 7, "Accent every 4th step");
        p.addSeparator();
        p.addItem(base + 8, "Random octave (+/-1)"); p.addItem(base + 9, "Humanize timing (small micro-timing nudges)"); p.addItem(base + 10, "Random probability (50-100%)");
        p.addSeparator();
        p.addItem(base + 11, "Shift trigs left"); p.addItem(base + 12, "Shift trigs right"); p.addItem(base + 13, "Reverse");
        p.addSeparator();
        p.addItem(base + 14, "Reset velocity, timing and probability"); p.addItem(base + 15, "Clear every lock"); };
    juce::PopupMenu pageM, whole; ops(pageM, 1000); ops(whole, 2000);
    m.addSubMenu("This page (steps " + juce::String(seqPage * 16 + 1) + "-" + juce::String(seqPage * 16 + 16) + ")", pageM);
    m.addSubMenu("Whole track", whole);
    m.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&xformBtn), [safe = juce::Component::SafePointer<DigivertEditor>(this)](int r) { if (safe && r >= 1000) safe->transform(r % 1000, r >= 2000); });
}
void DigivertEditor::transform(int op, bool wholeTrack) {
    if (kindOf(track) != TK_AUDIO) return;
    auto* st = laneSteps(); const int L = std::max<int>(1, proc.uiPat.t[track].length);
    const int a = wholeTrack ? 0 : std::min(L - 1, seqPage * 16), b = wholeTrack ? L : std::min(L, a + 16);
    juce::Random rnd;
    std::vector<int> trig; for (int s = a; s < b; ++s) if (st[s].kind == 1) trig.push_back(s);
    const int n = (int)trig.size();
    auto velOf = [&](const Step& s) { return s.vel == NONE8 ? (int)std::lround(proc.getParam(track, VEL)) : (int)s.vel; };
    static const int vr[4][2] = {{30, 80}, {60, 110}, {90, 127}, {1, 127}};
    switch (op) {
        case 0: case 1: case 2: case 3: for (int s : trig) st[s].vel = (uint8_t)(vr[op][0] + rnd.nextInt(vr[op][1] - vr[op][0] + 1)); break;
        case 4: for (int s : trig) st[s].vel = (uint8_t)juce::jlimit(1, 127, velOf(st[s]) + rnd.nextInt(31) - 15); break;
        case 5: case 6: for (int i = 0; i < n; ++i) { const float f = n > 1 ? (float)i / (float)(n - 1) : 1.0f; st[trig[(size_t)i]].vel = (uint8_t)juce::jlimit(1, 127, (int)std::lround(op == 5 ? 30 + 97 * f : 127 - 97 * f)); } break;
        case 7: for (int s : trig) st[s].vel = (uint8_t)((s % 4) == 0 ? 120 : 75); break;
        case 8: for (int s : trig) { const int base = st[s].notes[0] == NONE8 ? (int)std::lround(proc.getParam(track, NOTE)) : st[s].notes[0];
                    const int nn = juce::jlimit(0, 127, base + 12 * (rnd.nextInt(3) - 1)); st[s].notes[0] = (uint8_t)nn; } break;
        case 9: for (int s : trig) st[s].micro = (int8_t)juce::jlimit(-23, 23, rnd.nextInt(7) - 3); break;
        case 10: for (int s : trig) st[s].prob = (uint8_t)(50 + rnd.nextInt(51)); break;
        case 11: case 12: case 13: {
            std::vector<Step> tmp((size_t)(b - a)); for (int s = a; s < b; ++s) tmp[(size_t)(s - a)] = st[s];
            const int w = b - a;
            for (int s = a; s < b; ++s) { const int k = s - a; const int from = op == 11 ? (k + 1) % w : op == 12 ? (k + w - 1) % w : w - 1 - k; st[s] = tmp[(size_t)from]; }
            break; }
        case 14: for (int s : trig) { st[s].vel = NONE8; st[s].micro = 0; st[s].prob = NONE8; } break;
        case 15: for (int s = a; s < b; ++s) { st[s].nLocks = 0; if (st[s].kind == 2) st[s] = Step(); } break;
        default: break;
    }
    proc.patternChanged(); proc.noteUserActivity(); refreshKnobs(); content.repaint();
}
void DigivertEditor::bakeEuclid() {
    if (subMode()) return;
    auto& ts = proc.uiPat.t[track]; const int L = std::max<int>(1, ts.length);
    const int p1 = (int)proc.getParam(track, PL1), p2 = (int)proc.getParam(track, PL2), r1 = (int)proc.getParam(track, RO1), r2 = (int)proc.getParam(track, RO2), tro = (int)proc.getParam(track, TRO), op = (int)proc.getParam(track, EOP);
    for (int j = 0; j < L; ++j) {
        const int jj = (((j - tro) % L) + L) % L; const bool a = eucHit(jj, p1, L, r1), b = eucHit(jj, p2, L, r2);
        const bool on = op == 0 ? (a || b) : op == 1 ? (a != b) : op == 2 ? (a && b) : (a && !b);
        auto& st = ts.steps[j];
        if (on) st.kind = 1; else if (st.kind == 1 || st.nLocks == 0) st = Step(); else st.kind = 2;   // generated = note trig; others keep only their locks
    }
    proc.setParam(track, EUC, 0); proc.patternChanged(); proc.noteUserActivity(); refreshKnobs(); content.repaint();
}
void DigivertEditor::presetMenu() {
    if (track >= 8) return;
    juce::PopupMenu menu; std::map<juce::String, juce::PopupMenu> cats; std::vector<juce::String> order;
    const auto& fp = DigivertProcessor::factoryPresets();
    for (int i = 0; i < (int)fp.size(); ++i) { const juce::String c = fp[(size_t)i].cat; if (!cats.count(c)) order.push_back(c); cats[c].addItem(1 + i, fp[(size_t)i].name); }
    menu.addSectionHeader("FACTORY"); for (auto& c : order) menu.addSubMenu(c, cats[c]);
    // user presets: Documents/Digivert/Presets/<style>/<name>.dvpreset
    std::vector<juce::File> files; const auto root = DigivertProcessor::presetRoot();
    auto dirs = root.findChildFiles(juce::File::findDirectories, false); std::sort(dirs.begin(), dirs.end());
    juce::PopupMenu user; int uid = 1000;
    for (auto& d : dirs) { juce::PopupMenu sm; auto fs = d.findChildFiles(juce::File::findFiles, false, "*.dvpreset"); std::sort(fs.begin(), fs.end());
        for (auto& f : fs) { files.push_back(f); sm.addItem(uid++, f.getFileNameWithoutExtension()); }
        if (sm.getNumItems() > 0) user.addSubMenu(d.getFileName(), sm); }
    { auto fs = root.findChildFiles(juce::File::findFiles, false, "*.dvpreset"); std::sort(fs.begin(), fs.end()); for (auto& f : fs) { files.push_back(f); user.addItem(uid++, f.getFileNameWithoutExtension()); } }
    menu.addSectionHeader("YOUR PRESETS");
    if (user.getNumItems() > 0) for (juce::PopupMenu::MenuItemIterator it(user); it.next();) menu.addItem(it.getItem()); else menu.addItem(999, "(none yet: use SAVE)", false);
    menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(&presetBtn),
        [safe = juce::Component::SafePointer<DigivertEditor>(this), files](int r) {
            if (!safe || r <= 0) return; auto& e = *safe;
            if (r < 1000) e.proc.loadFactoryPreset(e.track, r - 1); else if (r - 1000 < (int)files.size()) e.proc.loadPreset(e.track, files[(size_t)(r - 1000)]);
            e.refreshKnobs(); e.content.repaint(); });
}
void DigivertEditor::savePresetDialog() {
    if (track >= 8) return;
    const auto root = DigivertProcessor::presetRoot(); root.getChildFile("My Sounds").createDirectory();
    chooser = std::make_unique<juce::FileChooser>("Save preset (pick or make a style folder)", root.getChildFile("My Sounds").getChildFile("New Sound.dvpreset"), "*.dvpreset");
    chooser->launchAsync(juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles | juce::FileBrowserComponent::warnAboutOverwriting,
        [safe = juce::Component::SafePointer<DigivertEditor>(this)](const juce::FileChooser& fc) {
            if (!safe) return; auto f = fc.getResult(); if (f == juce::File()) return;
            if (!f.hasFileExtension("dvpreset")) f = f.withFileExtension("dvpreset");
            safe->proc.savePreset(safe->track, f); });
}
