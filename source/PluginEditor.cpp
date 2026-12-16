#include "PluginEditor.h"
using namespace dv;

static const char* kTrackNames[NUM_TRACKS] = {"TRACK 1","TRACK 2","TRACK 3","TRACK 4","TRACK 5","TRACK 6","TRACK 7","TRACK 8",
    "BUS 1","BUS 2","BUS 3","BUS 4","SEND 1","SEND 2","SEND 3","MIX"};
static const char* kPageNames[7] = {"TRIG","SRC","FLTR","AMP","FX","MOD","SETUP"};
static const char* kStepHelp = "Steps: click to add or remove a note trig. Ctrl/Cmd-click adds a lock trig (changes sound settings without playing a note). "
    "Right-click a step to select it: the knobs then set LOCKS for just that step (shown in yellow). Right-click it again to deselect.";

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
    if (e.mods.isPopupMenu()) { if (onClear) onClear(); repaint(); return; }
    dragStart = (float)e.position.y; startVal = get ? get() : 0;
}
void Knob::mouseDrag(const juce::MouseEvent& e) {
    if (!set || e.mods.isPopupMenu()) return;
    const float range = hi - lo, per = e.mods.isShiftDown() ? 800.0f : 200.0f;
    float v = startVal + (dragStart - (float)e.position.y) / per * range;
    if (discrete) v = std::round(v);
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
    for (auto& k : knobs) content.addAndMakeVisible(k);
    for (auto& k : stepKnobs) content.addChildComponent(k);
    content.addAndMakeVisible(swing);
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
    clearLocks.onClick = [this] { if (stepSel >= 0) { auto& st = proc.uiPat.t[track].steps[stepSel]; st.nLocks = 0; proc.patternChanged(); refreshKnobs(); content.repaint(); } };
    kindBtn.onClick = [this] { if (stepSel >= 0) { auto& st = proc.uiPat.t[track].steps[stepSel]; st.kind = st.kind == 1 ? 2 : 1; proc.patternChanged(); refreshKnobs(); content.repaint(); } };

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
    swing.get = [this] { return proc.uiPat.swing; }; swing.set = [this](float v) { proc.uiPat.swing = v; proc.patternChanged(); };
    swing.fmt = [](float v) { return juce::String((int)v) + "%"; }; swing.setTooltip("Swing: delays every second step.");

    // step editor knobs: NOTE VEL LEN PROB COND MICRO RETRIG RATE R.VEL
    static const char* sn[9] = {"NOTE", "VEL", "LEN", "PROB", "COND", "MICRO", "RETRIG", "RATE", "R.VEL"};
    static const char* sh[9] = {"This step's note (DEF = track NOTE). FL piano roll can also play tracks: channel 1 = track 1, etc.", "This step's velocity (DEF = track VEL).",
        "This step's length in eighths of a step (DEF = track LEN).", "This step's chance to play (DEF = track PROB).",
        "Trig condition: FILL, PRE (plays if the last condition on this track passed), NEI (if the track before passed), 1ST (first loop only), A:B (plays on loop A of every B). ! = the opposite.",
        "Micro timing: nudge this step earlier or later (in 24ths of a step).", "Retrig: repeat this step's note at RATE for its length.", "Retrig rate: 1/16 = once per step, 1/32 = twice, 1/12 and 1/24 = triplets.",
        "Retrig velocity fade: negative fades out, positive fades in."};
    for (int i = 0; i < 9; ++i) { stepKnobs[i].name = sn[i]; stepKnobs[i].setTooltip(sh[i]); }
    auto st = [this]() -> Step& { return proc.uiPat.t[track].steps[std::max(0, stepSel)]; };
    auto upd = [this] { proc.patternChanged(); content.repaint(); };
    stepKnobs[0].lo = -1; stepKnobs[0].hi = 127; stepKnobs[0].discrete = true; stepKnobs[0].def = -1;
    stepKnobs[0].get = [st] { return st().notes[0] == NONE8 ? -1.0f : (float)st().notes[0]; }; stepKnobs[0].set = [st, upd](float v) { st().notes[0] = v < 0 ? NONE8 : (uint8_t)v; upd(); };
    stepKnobs[0].fmt = [](float v) { return v < 0 ? juce::String("DEF") : juce::MidiMessage::getMidiNoteName((int)v, true, true, 4); };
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
        k.get = [this, i] { const int p = knobParam(i); if (p < 0) return 0.0f;
            if (stepSel >= 0) if (auto* lv = proc.uiPat.t[track].steps[stepSel].findLock(p)) return *lv; return proc.getParam(track, p); };
        k.set = [this, i](float v) { const int p = knobParam(i); if (p < 0) return;
            if (stepSel >= 0) { auto& s = proc.uiPat.t[track].steps[stepSel]; if (s.empty()) s.kind = 2; s.setLock(p, v); proc.patternChanged(); content.repaint(); }
            else proc.setParam(track, p, v);
            proc.noteUserActivity(); if (p == FX1T || p == FX2T) refreshKnobs(); };
        k.isLocked = [this, i] { const int p = knobParam(i); return stepSel >= 0 && p >= 0 && proc.uiPat.t[track].steps[stepSel].findLock(p) != nullptr; };
        k.onClear = [this, i] { const int p = knobParam(i); if (stepSel >= 0 && p >= 0) { proc.uiPat.t[track].steps[stepSel].clearLock(p); proc.patternChanged(); } };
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

DigivertEditor::~DigivertEditor() { stopTimer(); }

void DigivertEditor::resized() {
    const float s = (float)getWidth() / (float)W;
    content.setTransform(juce::AffineTransform::scale(s));
    proc.uiScale = s;
}

void DigivertEditor::toggleHelp() {
    if (help.getToggleState()) tips = std::make_unique<juce::TooltipWindow>(this, 450); else tips.reset();
    props.getUserSettings()->setValue("help", help.getToggleState()); props.saveIfNeeded();
}

int DigivertEditor::numSub() const { int n = 0; for (int i = 0; i < 3; ++i) if (kPages[page][i].title) ++n; return n; }
int DigivertEditor::knobParam(int i) const {
    const auto kind = kindOf(track);
    if (kind != TK_AUDIO && (page == 1 || page == 2 || page == 3 || page == 0)) { if (page == 0 && i < 4) return kPages[0][0].knob[i]; return -1; }
    if (kind == TK_MIX && page == 4 && sub == 2) { static const int m[8] = {-1, -1, -1, -1, -1, -1, FX1T, -1}; return m[i]; }
    if (kind == TK_SEND && page == 4 && sub == 2) { static const int m[8] = {-1, -1, -1, ROUT, -1, -1, FX1T, -1}; return m[i]; }
    if ((kind == TK_SEND || kind == TK_MIX) && page == 4 && sub == 1) return -1;
    if (kind != TK_AUDIO && page == 5) return -1;       // stage 1: bus/send/mix LFOs come with the FX library
    if (kind != TK_AUDIO && page == 6) { return i == 6 ? LEVEL : -1; }
    const int s = std::min(sub, numSub() - 1);
    return kPages[page][s].knob[i];
}

juce::String DigivertEditor::fmtParam(int p, float v) const {
    if (p < 0) return {};
    const int iv = (int)std::round(v);
    switch (p) {
        case NOTE: return juce::MidiMessage::getMidiNoteName(iv, true, true, 4);
        case LEN: return iv >= 128 ? juce::String("INF") : juce::String(v / 8.0f, 3) + " st";
        case PROB: return juce::String(iv) + "%";
        case PORT: case MRST: case REUSE: return iv ? "ON" : "OFF";
        case PLAY: return kPlayNames[juce::jlimit(0, 3, iv)];
        case TUNE: return (iv > 0 ? "+" : "") + juce::String(iv) + " st";
        case AHLD: return iv >= 127 ? juce::String("NOTE") : juce::String(iv);
        case ROUT: return kRouteNames[juce::jlimit(0, 11, iv)];
        case FX1T: case FX2T: return kFx[juce::jlimit(0, FX_COUNT - 1, iv)].name;
        case L1MUL: case L2MUL: { const int m = kMult[juce::jlimit(0, 11, iv)]; return m >= 1024 ? juce::String(m / 1024) + "K" : juce::String(m); }
        case L1DST: case L2DST: case MDST: return iv <= 0 ? juce::String("NONE") : juce::String(kPageNames[kParams[iv - 1].page]) + ":" + kParams[iv - 1].name;
        case L1WAV: case L2WAV: return kWaveNames[juce::jlimit(0, 6, iv)];
        case L1MOD: case L2MOD: return kLfoModeNames[juce::jlimit(0, 4, iv)];
        case PMODE: return kPModeNames[juce::jlimit(0, 3, iv)];
        case CHAIN: return kChainNames[juce::jlimit(0, 5, iv)];
        case EMODE: return iv ? "ADSR" : "AHD";
        case VCURV: return kVcurveNames[juce::jlimit(0, 4, iv)];
        case POLY: case OCT: return juce::String(iv);
        default: break;
    }
    if (p >= F1A && p <= F2H) {
        const int slot = p >= F2A ? 1 : 0; const int type = (int)proc.getParam(track, slot ? FX2T : FX1T);
        if (type == FX_DELAY && p - (slot ? F2A : F1A) == 1) return iv >= 64 ? "ON" : "OFF";
        if (type == FX_COMP && p - (slot ? F2A : F1A) == 4) { static const char* r[8] = {"1.5","2","3","4","6","8","16","20"}; return r[juce::jlimit(0, 7, iv / 16)]; }
    }
    return kParams[p].discrete ? juce::String(iv) : juce::String(v, std::fabs(v) < 10 ? 2 : 1);
}

void DigivertEditor::refreshKnobs() {
    for (int i = 0; i < 8; ++i) {
        auto& k = knobs[i]; const int p = knobParam(i);
        if (p < 0) { k.name = {}; k.set = nullptr; k.setTooltip({}); k.repaint(); continue; }
        k.lo = kParams[p].lo; k.hi = kParams[p].hi; k.def = Engine::defVal(track, p); k.discrete = kParams[p].discrete; k.name = kParams[p].name;
        juce::String tip = kParams[p].help;
        if (p >= F1A && p <= F2H) {
            const int slot = p >= F2A ? 1 : 0, type = (int)proc.getParam(track, slot ? FX2T : FX1T), idx = p - (slot ? F2A : F1A);
            k.name = kFx[type].knob[idx]; if (k.name.isEmpty()) { k.set = nullptr; k.setTooltip({}); k.repaint(); continue; }
            tip = juce::String(kFx[type].name) + ": " + kFx[type].help;
        }
        if (p == FX1T || p == FX2T) tip = "Pick the insert effect. Its knobs are on the FX 1 / FX 2 pages.";
        k.setTooltip(tip + (stepSel >= 0 ? "\n(Step selected: turning this sets a lock for that step. Right-click clears it.)" : ""));
        k.set = [this, i](float v) { const int pp = knobParam(i); if (pp < 0) return;
            if (stepSel >= 0) { auto& s = proc.uiPat.t[track].steps[stepSel]; if (s.empty()) s.kind = 2; s.setLock(pp, v); proc.patternChanged(); content.repaint(); }
            else proc.setParam(track, pp, v);
            proc.noteUserActivity(); if (pp == FX1T || pp == FX2T) refreshKnobs(); };
        k.repaint();
    }
    for (auto& k : stepKnobs) { k.setVisible(stepSel >= 0 && kindOf(track) == TK_AUDIO); k.repaint(); }
    clearLocks.setVisible(stepSel >= 0); kindBtn.setVisible(stepSel >= 0);
    if (stepSel >= 0) kindBtn.setButtonText(proc.uiPat.t[track].steps[stepSel].kind == 2 ? "LOCK TRIG" : "NOTE TRIG");
    spdBtn.setButtonText(kSpeedNames[proc.uiPat.t[track].speed]);
    loadBtn.setEnabled(track < 8); kitBtn.setEnabled(track < 8);
}

void DigivertEditor::selectTrack(int t) { track = t; stepSel = -1; seqPage = 0; refreshKnobs(); content.repaint(); }
void DigivertEditor::selectStep(int s) { stepSel = (stepSel == s) ? -1 : s; refreshKnobs(); content.repaint(); }

// geometry (design coordinates)
juce::Rectangle<int> DigivertEditor::trackRect(int t) const { return {12, 70 + t * 38, 200, 34}; }
juce::Rectangle<int> DigivertEditor::pageTabRect(int i) const { return {230 + i * 137, 70, 131, 34}; }
juce::Rectangle<int> DigivertEditor::subTabRect(int i) const { return {230 + i * 160, 110, 154, 26}; }
juce::Rectangle<int> DigivertEditor::stepRect(int s) const { return {230 + s * 60, 640, 56, 64}; }
juce::Rectangle<int> DigivertEditor::seqPageRect(int i) const { return {600 + i * 36, 600, 32, 28}; }

void DigivertEditor::layout() {
    help.setBounds(1140, 12, 44, 34); undoBtn.setBounds(1040, 12, 44, 34); redoBtn.setBounds(1088, 12, 44, 34);
    fillBtn.setBounds(940, 12, 90, 34); swing.setBounds(840, 2, 90, 54);
    loadBtn.setBounds(12, 690, 98, 34); kitBtn.setBounds(114, 690, 98, 34);
    for (int i = 0; i < 8; ++i) knobs[i].setBounds(230 + (i % 4) * 240, 142 + (i / 4) * 128, 234, 124);
    for (int i = 0; i < 9; ++i) stepKnobs[i].setBounds(230 + i * 96, 424, 92, 96);
    clearLocks.setBounds(1094, 430, 94, 40); kindBtn.setBounds(1094, 476, 94, 40);
    lenDown.setBounds(230, 600, 32, 28); lenUp.setBounds(370, 600, 32, 28); spdBtn.setBounds(420, 600, 70, 28);
}

void DigivertEditor::paint(juce::Graphics& g) { g.fillAll(pal::bg); }

void DigivertEditor::Content::paint(juce::Graphics& g) {
    auto& e = ed; auto& pr = e.proc;
    g.fillAll(pal::bg);
    g.setColour(pal::accent); g.setFont(juce::FontOptions(30.0f, juce::Font::bold)); g.drawText("DIGIVERT", 14, 10, 220, 40, juce::Justification::centredLeft);
    g.setColour(pal::dim); g.setFont(juce::FontOptions(14.0f)); g.drawText("stage 1 build", 196, 22, 140, 20, juce::Justification::centredLeft);
    // tracks
    for (int t = 0; t < NUM_TRACKS; ++t) {
        auto r = e.trackRect(t).toFloat(); const bool on = t == e.track;
        g.setColour(on ? pal::accent.withAlpha(0.85f) : pal::panel); g.fillRoundedRectangle(r, 6);
        if (t == 8 || t == 12 || t == 15) { g.setColour(pal::dim.withAlpha(0.4f)); g.drawLine(r.getX(), r.getY() - 2, r.getRight(), r.getY() - 2, 1); }
        g.setColour(on ? pal::bg : pal::text); g.setFont(juce::FontOptions(14.0f, juce::Font::bold));
        g.drawText(kTrackNames[t], r.reduced(8, 0).toNearestInt(), juce::Justification::centredLeft);
        g.setFont(juce::FontOptions(12.0f)); g.setColour(on ? pal::bg : pal::dim);
        juce::String sub = t < 8 ? pr.sampleName(t) : t < 12 ? juce::String(kFx[(int)pr.getParam(t, FX1T)].name) : t < 15 ? juce::String(kFx[(int)pr.getParam(t, FX1T)].name) : juce::String("main FX + out");
        g.drawFittedText(sub, r.reduced(8, 0).withTrimmedLeft(72).toNearestInt(), juce::Justification::centredRight, 1);
        if (pr.playStep[t].load() >= 0 && !pr.uiPat.t[t].steps[pr.playStep[t].load()].empty()) { g.setColour(pal::play); g.fillEllipse(r.getRight() - 6, r.getY() + 4, 4, 4); }
    }
    // page tabs
    for (int i = 0; i < 7; ++i) { auto r = e.pageTabRect(i).toFloat(); g.setColour(i == e.page ? pal::accent : pal::panel); g.fillRoundedRectangle(r, 6);
        g.setColour(i == e.page ? pal::bg : pal::text); g.setFont(juce::FontOptions(15.0f, juce::Font::bold)); g.drawText(kPageNames[i], r.toNearestInt(), juce::Justification::centred); }
    for (int i = 0; i < e.numSub(); ++i) { auto r = e.subTabRect(i).toFloat(); const bool on = i == std::min(e.sub, e.numSub() - 1);
        g.setColour(on ? pal::panel2.brighter(0.2f) : pal::panel); g.fillRoundedRectangle(r, 5);
        g.setColour(on ? pal::accent : pal::dim); g.setFont(juce::FontOptions(13.0f, juce::Font::bold)); g.drawText(kPages[e.page][i].title, r.toNearestInt(), juce::Justification::centred); }
    // step editor title
    if (e.stepSel >= 0) { g.setColour(pal::sel); g.setFont(juce::FontOptions(14.0f, juce::Font::bold));
        g.drawText("STEP " + juce::String(e.stepSel + 1) + " selected: the knobs above now set LOCKS for this step", 230, 402, 900, 18, juce::Justification::centredLeft); }
    else { g.setColour(pal::dim); g.setFont(juce::FontOptions(14.0f)); g.drawText("Right-click a step to select it and lock settings for that step.", 230, 402, 900, 18, juce::Justification::centredLeft); }
    // sequencer header
    const auto& ts = pr.uiPat.t[e.track];
    g.setColour(pal::text); g.setFont(juce::FontOptions(15.0f, juce::Font::bold));
    g.drawText("LEN " + juce::String(ts.length), 264, 600, 104, 28, juce::Justification::centred);
    const int pages = (ts.length + 15) / 16;
    for (int i = 0; i < pages; ++i) { auto r = e.seqPageRect(i).toFloat(); g.setColour(i == e.seqPage ? pal::accent : pal::panel); g.fillRoundedRectangle(r, 4);
        g.setColour(i == e.seqPage ? pal::bg : pal::dim); g.setFont(juce::FontOptions(12.0f, juce::Font::bold)); g.drawText(juce::String(i + 1), r.toNearestInt(), juce::Justification::centred); }
    const int ps = pr.playStep[e.track].load();
    for (int s = 0; s < 16; ++s) {
        const int idx = e.seqPage * 16 + s; auto r = e.stepRect(s).toFloat();
        const bool inRange = idx < ts.length; const auto& st = ts.steps[std::min(idx, MAX_STEPS - 1)];
        juce::Colour c = !inRange ? pal::bg.brighter(0.04f) : st.kind == 1 ? pal::note : st.kind == 2 ? pal::lock : pal::panel;
        g.setColour(c); g.fillRoundedRectangle(r, 6);
        if (idx == e.stepSel) { g.setColour(pal::sel); g.drawRoundedRectangle(r.reduced(1), 6, 3); }
        if (idx == ps) { g.setColour(pal::play); g.drawRoundedRectangle(r.reduced(4), 5, 2); }
        if (inRange && st.nLocks > 0) { g.setColour(pal::bg); g.fillEllipse(r.getRight() - 12, r.getY() + 6, 6, 6); }
        if (inRange && (st.cond || st.rtrg || st.micro)) { g.setColour(pal::bg.withAlpha(0.8f)); g.setFont(juce::FontOptions(10.0f, juce::Font::bold));
            g.drawText(juce::String(st.cond ? "C" : "") + (st.rtrg ? "R" : "") + (st.micro ? "u" : ""), r.reduced(4).toNearestInt(), juce::Justification::bottomLeft); }
        g.setColour(s % 4 == 0 ? pal::text : pal::dim); g.setFont(juce::FontOptions(11.0f)); g.drawText(juce::String(idx + 1), r.translated(0, 66).withHeight(14).toNearestInt(), juce::Justification::centred);
    }
    g.setColour(pal::dim); g.setFont(juce::FontOptions(12.0f));
    g.drawFittedText(kStepHelp, 230, 724, 958, 32, juce::Justification::centredLeft, 2);
}

void DigivertEditor::Content::mouseDown(const juce::MouseEvent& ev) {
    if (ev.eventComponent != this) return;
    auto& e = ed; const auto p = ev.getPosition();
    e.proc.noteUserActivity();
    for (int t = 0; t < NUM_TRACKS; ++t) if (e.trackRect(t).contains(p)) { e.selectTrack(t); return; }
    for (int i = 0; i < 7; ++i) if (e.pageTabRect(i).contains(p)) { if (e.page == i) e.sub = (e.sub + 1) % e.numSub(); else { e.page = i; e.sub = 0; } e.refreshKnobs(); repaint(); return; }
    for (int i = 0; i < e.numSub(); ++i) if (e.subTabRect(i).contains(p)) { e.sub = i; e.refreshKnobs(); repaint(); return; }
    const int pages = (e.proc.uiPat.t[e.track].length + 15) / 16;
    for (int i = 0; i < pages; ++i) if (e.seqPageRect(i).contains(p)) { e.seqPage = i; repaint(); return; }
    for (int s = 0; s < 16; ++s) if (e.stepRect(s).contains(p)) { e.stepClicked(e.seqPage * 16 + s, ev); return; }
}
void DigivertEditor::Content::mouseUp(const juce::MouseEvent&) {}

void DigivertEditor::stepClicked(int s, const juce::MouseEvent& ev) {
    auto& ts = proc.uiPat.t[track]; if (s >= ts.length) return;
    auto& st = ts.steps[s];
    if (ev.mods.isPopupMenu()) { selectStep(s); return; }
    if (ev.mods.isCommandDown() || ev.mods.isCtrlDown()) st.kind = st.kind == 2 ? 0 : 2;
    else { if (st.kind == 1) { st = Step(); if (stepSel == s) stepSel = -1; } else st.kind = 1; }
    if (st.kind == 0) st = Step();
    proc.patternChanged(); proc.noteUserActivity(); refreshKnobs(); content.repaint();
}

void DigivertEditor::loadSampleDialog() {
    chooser = std::make_unique<juce::FileChooser>("Load sample", juce::File(), "*.wav;*.aif;*.aiff;*.flac");
    const int t = track;
    chooser->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
        [safe = juce::Component::SafePointer<DigivertEditor>(this), t](const juce::FileChooser& fc) {
            if (!safe) return; const auto f = fc.getResult(); if (f.existsAsFile() && safe->proc.loadSample(t, f)) { safe->proc.noteUserActivity(); safe->content.repaint(); } });
}

void DigivertEditor::filesDropped(const juce::StringArray& files, int x, int y) {
    const auto p = content.getLocalPoint(this, juce::Point<int>(x, y));
    int t = track; for (int i = 0; i < 8; ++i) if (trackRect(i).contains(p)) t = i;
    if (t >= 8 || files.isEmpty()) return;
    for (int i = 0; i < files.size() && t + i < 8; ++i) proc.loadSample(t + i, juce::File(files[i]));
    proc.noteUserActivity(); content.repaint();
}

bool DigivertEditor::keyPressed(const juce::KeyPress& k) {
    if (k.getModifiers().isCommandDown() && (k.getKeyCode() == 'Z' || k.getKeyCode() == 'z')) { if (k.getModifiers().isShiftDown()) proc.redo(); else proc.undo(); refreshKnobs(); content.repaint(); return true; }
    if (k.getModifiers().isCommandDown() && (k.getKeyCode() == 'Y' || k.getKeyCode() == 'y')) { proc.redo(); refreshKnobs(); content.repaint(); return true; }
    return false;
}

void DigivertEditor::timerCallback() {
    undoBtn.setEnabled(proc.canUndo()); redoBtn.setEnabled(proc.canRedo());
    content.repaint(0, 60, 220, 620);
    content.repaint(220, 630, 980, 90);
}
