#include "ArrangePanel.h"
using namespace dv;

static const char* kPatHelp =
    "Click a pattern to play it next (how it takes over depends on TRANSITION). While FL is stopped it switches straight away. "
    "Each pattern keeps its own sounds (every knob of every track) and its own sequence; an empty pattern starts with the sounds you came from. "
    "Right-click a pattern to copy, paste or clear it. FL can also pick patterns with MIDI program changes (0 = A01 ... 127 = H16). "
    "Chains and songs follow FL's timeline: press play from bar 1 to hear them from the start.";
static const char* kSongHelp =
    "Each row plays a pattern for LENGTH steps (AUTO = the pattern's CHANGE length), PLAYS times, then moves on. Drag a value up or down (or use the wheel) to change it; "
    "double-click LABEL for a list. Click the 16 boxes to mute tracks on that row (the first click copies the pattern's own mutes). "
    "The song follows FL's timeline: bar 1 in FL = the start of row 1, so you can arrange in FL and jump around. Row tempo is not used: FL sets the tempo.";
static const char* kAsHelp =
    "AUTO SAMPLER: Digivert plays notes to another instrument and records what comes back, then builds a Multi Player instrument on the selected track.\n"
    "FL Studio setup (once):\n"
    "1. Load the instrument you want to sample in the Channel Rack.\n"
    "2. Digivert's plugin window: gear icon (wrapper settings) > MIDI > Output port: pick a number, e.g. 10.\n"
    "3. The instrument's wrapper settings > MIDI > Input port: the same number. Now Digivert's notes play it.\n"
    "4. Send the instrument's mixer track to Digivert's mixer track as a sidechain (right-click the send arrow at the bottom of the mixer > Sidechain to this track), "
    "and turn down the instrument's normal send to the Master so you don't hear it twice.\n"
    "5. In Digivert's wrapper settings > Processing, set its audio input to that sidechain.\n"
    "Then press TEST NOTE: Digivert measures the delay and how long the sound rings out. Press START. Files go to Documents/Digivert/Auto Sampler.";

ArrangePanel::ArrangePanel(DigivertEditor& e, DigivertProcessor& p) : ed(e), proc(p) {
    setOpaque(true);
    for (int i = 0; i < 4; ++i) { trans[i].setButtonText(kTransNames[i]); trans[i].onClick = [this, i] { proc.setTransition(i); refreshButtons(); }; }
    trans[0].setTooltip("SEQUENTIAL: the new pattern starts when the playing one reaches its end (its CHANGE length).");
    trans[1].setTooltip("DIRECT JUMP: changes on the next step and keeps the position, so the new pattern carries on from where the old one was.");
    trans[2].setTooltip("DIRECT START: changes on the next step and starts the new pattern from its first step.");
    trans[3].setTooltip("TEMP JUMP: jumps like DIRECT JUMP, plays the new pattern to its end once, then goes back to the pattern that was playing.");
    editChain.setClickingTogglesState(true);
    editChain.onClick = [this] { chainEdit = editChain.getToggleState(); if (chainEdit) proc.setChain({}); repaint(); };
    editChain.setTooltip("Turn on, then click patterns in the order you want them to play (the same one twice plays it twice). Up to 64. Turn off when done, then PLAY CHAIN.");
    playChain.onClick = [this] { chainEdit = false; editChain.setToggleState(false, juce::dontSendNotification);
        proc.setMode(proc.mode() == DigivertProcessor::MODE_CHAIN ? DigivertProcessor::MODE_PATTERN : DigivertProcessor::MODE_CHAIN); proc.noteUserActivity(); };
    playChain.setTooltip("Play the chain over and over, following FL's timeline. Press again (or click a pattern) to go back to playing one pattern.");
    clearChain.onClick = [this] { proc.setChain({}); if (proc.mode() == DigivertProcessor::MODE_CHAIN) proc.setMode(DigivertProcessor::MODE_PATTERN); proc.noteUserActivity(); };
    clearChain.setTooltip("Remove every pattern from the chain.");
    chainToSong.onClick = [this] { proc.songFromChain(); setView(V_SONG); };
    chainToSong.setTooltip("Turn the chain into the rows of the selected song (replaces its rows).");
    memo.onClick = [this] { proc.memorizePattern(); };
    memo.setTooltip("Remember the playing pattern as it is now (sounds and sequence), so you can tweak freely and go back with RECALL. Each pattern has its own snapshot, saved with the project. Right-click a page tab (TRIG, SRC...) to recall just that page.");
    recall.onClick = [this] { proc.recallPattern(); ed.repaintAll(); };
    recall.setTooltip("Go back to what this pattern was when you pressed MEMORIZE.");
    muteG.setClickingTogglesState(false); muteP.setClickingTogglesState(false);
    muteG.onClick = [this] { proc.muteMode = 0; refreshButtons(); };
    muteP.onClick = [this] { proc.muteMode = 1; refreshButtons(); };
    muteG.setTooltip("GLOBAL mute mode: the M buttons next to the tracks mute them in every pattern.");
    muteP.setTooltip("PATTERN mute mode: the M buttons mute tracks in this pattern only (saved with the pattern).");
    chordBtn.setClickingTogglesState(true);
    chordBtn.onClick = [this] { proc.uiPat.hdr.chordOn = chordBtn.getToggleState() ? 1 : 0; proc.patternChanged(); proc.noteUserActivity(); repaint(); };
    chordBtn.setTooltip("CHORD mode: every note you play from FL (and every step NOTE you set) becomes a chord built from ROOT, SCALE and SHAPE. Stored in the pattern.");

    auto hk = [this](Knob& k, const char* name, float lo, float hi, float def, std::function<float()> g, std::function<void(float)> s, std::function<juce::String(float)> f, const char* tip) {
        k.name = name; k.lo = lo; k.hi = hi; k.def = def; k.discrete = true; k.get = std::move(g); k.set = std::move(s); k.fmt = std::move(f); k.setTooltip(tip); addChildComponent(k); };
    auto& H = proc.uiPat.hdr;
    auto upd = [this] { proc.patternChanged(); proc.noteUserActivity(); repaint(); };
    hk(change, "CHANGE", 0, 1024, 0, [&H] { return (float)H.change; }, [&H, upd](float v) { H.change = (uint16_t)v; upd(); },
       [this](float v) { return v < 1 ? "AUTO " + juce::String(patternChangeSteps(proc.uiPat)) : juce::String((int)v); },
       "CHANGE: how many steps this pattern plays before a cued or chained pattern takes over. AUTO = the length of its longest track. Songs use it as a row's default length.");
    hk(reset, "RESET", 0, 1024, 0, [&H] { return (float)H.reset; }, [&H, upd](float v) { H.reset = (uint16_t)v; upd(); },
       [](float v) { return v < 1 ? juce::String("INF") : juce::String((int)v); },
       "RESET: every track restarts from step 1 after this many steps (handy with tracks of different lengths). INF = they never restart.");
    hk(guide, "GUIDE", 0, 3, 0, [&H] { return (float)H.guide; }, [&H, upd](float v) { H.guide = (uint8_t)v; upd(); }, [](float v) { return juce::String(kGuideNames[juce::jlimit(0, 3, (int)v)]); },
       "GUIDE: OFF and LIGHT play every note as you play it. SNAP moves notes outside the scale to the nearest note in it. FILTER drops notes outside the scale.");
    hk(root, "ROOT", 0, 11, 0, [&H] { return (float)H.root; }, [&H, upd](float v) { H.root = (uint8_t)v; upd(); }, [](float v) { return juce::String(kNoteNames[juce::jlimit(0, 11, (int)v)]); },
       "ROOT: the key of the scale.");
    hk(scale, "SCALE", 0, 35, 0, [&H] { return (float)H.scale; }, [&H, upd](float v) { H.scale = (uint8_t)v; H.shape = (uint8_t)juce::jlimit(0, numShapes(H.scale) - 1, (int)H.shape); upd(); },
       [](float v) { return juce::String(kScales[juce::jlimit(0, 35, (int)v)].name); },
       "SCALE: 36 scales. With CHROMATIC, SHAPE picks a chord type (MAJ, MIN7...). With any other scale, chords are built from the scale's own notes.");
    hk(shape, "SHAPE", 0, 17, 0, [&H] { return (float)H.shape; }, [&H, upd](float v) { H.shape = (uint8_t)juce::jlimit(0, numShapes(H.scale) - 1, (int)v); upd(); },
       [&H](float v) { return juce::String(shapeName(H.scale, (int)v)); },
       "SHAPE: with CHROMATIC, the chord type. With a scale, which scale notes make the chord: 1-3-5 = root, third and fifth of the scale (C, E, G on C in C major; D, F, A on D).");

    for (int i = 0; i < 4; ++i) addChildComponent(trans[i]);
    for (auto* b : {&editChain, &playChain, &clearChain, &chainToSong, &memo, &recall, &muteG, &muteP, &chordBtn}) addChildComponent(b);
    // song
    songMode.onClick = [this] { proc.setMode(proc.mode() == DigivertProcessor::MODE_SONG ? DigivertProcessor::MODE_PATTERN : DigivertProcessor::MODE_SONG); proc.noteUserActivity(); };
    songMode.setTooltip("Play the selected song, following FL's timeline. Press again (or click a pattern) to go back to playing one pattern.");
    loopBtn.onClick = [this] { auto& sg = proc.songs[proc.curSong]; sg.loop = !sg.loop; proc.songChanged(); refreshButtons(); };
    loopBtn.setTooltip("What happens after the last row: LOOP starts the song again, STOP goes quiet (until you move FL's playhead back).");
    insRow.onClick = [this] { const juce::ScopedLock l(proc.getStateLock()); auto& r = rows(); if ((int)r.size() >= MAX_ROWS) return; SongRow nr; nr.pat = (uint8_t)proc.activeSlot();
        if (!r.empty()) nr = r[(size_t)juce::jlimit(0, (int)r.size() - 1, songSel)];
        const int at = r.empty() ? 0 : juce::jlimit(0, (int)r.size(), songSel + 1); r.insert(r.begin() + at, nr); songSel = at; proc.songChanged(); };
    insRow.setTooltip("Add a row under the selected one (a copy of it). An empty song gets a row with the playing pattern.");
    delRow.onClick = [this] { const juce::ScopedLock l(proc.getStateLock()); auto& r = rows(); if (r.empty()) return; r.erase(r.begin() + juce::jlimit(0, (int)r.size() - 1, songSel)); songSel = juce::jlimit(0, std::max(0, (int)r.size() - 1), songSel); proc.songChanged(); };
    delRow.setTooltip("Delete the selected row.");
    copyRow.onClick = [this] { auto& r = rows(); if (r.empty()) return; rowClip = r[(size_t)juce::jlimit(0, (int)r.size() - 1, songSel)]; hasRowClip = true; };
    copyRow.setTooltip("Copy the selected row.");
    pasteRow.onClick = [this] { auto& r = rows(); if (!hasRowClip || r.empty()) return; r[(size_t)juce::jlimit(0, (int)r.size() - 1, songSel)] = rowClip; proc.songChanged(); };
    pasteRow.setTooltip("Paste the copied row over the selected one.");
    fromChain.onClick = [this] { proc.songFromChain(); };
    fromChain.setTooltip("Replace this song's rows with the chain (one row per pattern).");
    for (auto* b : {&songMode, &loopBtn, &insRow, &delRow, &copyRow, &pasteRow, &fromChain}) addChildComponent(b);
    // auto sampler
    auto& A = proc.as;
    struct KD { const char* n; float lo, hi, def; const char* tip; };
    static const KD kd[8] = {{"MIDI CH", 1, 16, 1, "MIDI channel the instrument listens on."}, {"START", 0, 127, 36, "Lowest note to sample."}, {"END", 0, 127, 84, "Highest note to sample."},
                             {"EVERY", 1, 24, 3, "Sample every Nth semitone from START (3 = every minor third). Notes in between are played by the nearest sample, re-pitched."},
                             {"VEL LAYERS", 1, 8, 1, "How many velocities each note is sampled at. Set VELOCITY TO VOL (SETUP page) to OFF or a gentle curve afterwards if the layers already get louder."},
                             {"LENGTH", 1, 200, 20, "How long each note is held, in tenths of a second."},
                             {"RELEASE", 0, 200, 10, "How long to keep recording after each note ends, in tenths of a second. TEST NOTE sets it."},
                             {"LATENCY", 0, 500, 0, "Delay between Digivert sending a note and the sound arriving back, in milliseconds. TEST NOTE measures it."}};
    for (int i = 0; i < 8; ++i) {
        auto& k = asK[i]; k.name = kd[i].n; k.lo = kd[i].lo; k.hi = kd[i].hi; k.def = kd[i].def; k.discrete = true; k.setTooltip(kd[i].tip); addChildComponent(k);
        k.get = [&A, i] { switch (i) { case 0: return (float)A.ch; case 1: return (float)A.lo; case 2: return (float)A.hi; case 3: return (float)A.every; case 4: return (float)A.vels;
                                       case 5: return std::round(A.lenSec * 10.0f); case 6: return std::round(A.relSec * 10.0f); default: return std::round(A.latMs); } };
        k.set = [&A, i](float v) { switch (i) { case 0: A.ch = (int)v; break; case 1: A.lo = (int)v; break; case 2: A.hi = (int)v; break; case 3: A.every = (int)v; break; case 4: A.vels = (int)v; break;
                                                case 5: A.lenSec = v / 10.0f; break; case 6: A.relSec = v / 10.0f; break; default: A.latMs = v; } };
        k.fmt = [i](float v) { if (i == 1 || i == 2) return juce::MidiMessage::getMidiNoteName((int)v, true, true, 4); if (i == 5 || i == 6) return juce::String(v / 10.0f, 1) + " s";
                               if (i == 7) return juce::String((int)v) + " ms"; return juce::String((int)v); };
    }
    asName.setText(A.name, false); asName.onTextChange = [this] { proc.as.name = asName.getText(); };
    asName.setTooltip("Name of the instrument (and its folder in Documents/Digivert/Auto Sampler).");
    asName.setFont(juce::FontOptions(16.0f)); addChildComponent(asName);
    asTest.onClick = [this] { proc.asStart(true, ed.selectedTrack()); };
    asGo.onClick = [this] { proc.asStart(false, ed.selectedTrack()); };
    asStop.onClick = [this] { proc.asCancel(); };
    asTest.setTooltip("Plays one C4 through the instrument and measures LATENCY and RELEASE. Do this first, with FL playing or stopped.");
    asGo.setTooltip(kAsHelp);
    asStop.setTooltip("Stop sampling.");
    for (auto* b : {&asTest, &asGo, &asStop, &asRec, &asNorm, &asLoop}) addChildComponent(b);
    asRec.onClick = [this] { ed.showPanel(4); };
    asRec.setTooltip("The Recorder: record Digivert's input, the mix, a track or a bus, trim it and put it on a track, a subtrack, a wavetable or the pool.");
    asNorm.onClick = [this] { proc.as.normalize = !proc.as.normalize; refreshButtons(); };
    asNorm.setTooltip("NORMALIZE: raise every sample by the same amount so the loudest one peaks at -1 dBFS. Soft layers stay softer than loud ones. Turn off to keep the instrument's own level.");
    asLoop.onClick = [this] { proc.as.autoLoop = !proc.as.autoLoop; refreshButtons(); };
    asLoop.setTooltip("AUTO LOOP: find a smooth loop in the held part of each sample, so notes can be held longer than they were sampled. Best for sustained sounds (pads, organs, strings).");

    // layout
    for (int i = 0; i < 4; ++i) trans[i].setBounds(110 + i * 150, 208, 144, 32);
    editChain.setBounds(0, 250, 140, 32); playChain.setBounds(146, 250, 140, 32); clearChain.setBounds(292, 250, 140, 32); chainToSong.setBounds(438, 250, 150, 32);
    change.setBounds(0, 316, 120, 120); reset.setBounds(126, 316, 120, 120);
    memo.setBounds(270, 330, 140, 34); recall.setBounds(270, 372, 140, 34);
    muteG.setBounds(440, 330, 150, 34); muteP.setBounds(440, 372, 150, 34);
    chordBtn.setBounds(0, 484, 110, 44); guide.setBounds(120, 466, 120, 120); root.setBounds(246, 466, 120, 120); scale.setBounds(372, 466, 150, 120); shape.setBounds(528, 466, 120, 120);
    songMode.setBounds(0, 52, 150, 32); loopBtn.setBounds(156, 52, 120, 32); insRow.setBounds(282, 52, 110, 32); delRow.setBounds(398, 52, 110, 32);
    copyRow.setBounds(514, 52, 110, 32); pasteRow.setBounds(630, 52, 110, 32); fromChain.setBounds(746, 52, 150, 32);
    for (int i = 0; i < 8; ++i) asK[i].setBounds(i * 120, 8, 116, 120);
    asName.setBounds(70, 140, 220, 32); asTest.setBounds(300, 140, 130, 32); asGo.setBounds(436, 140, 130, 32); asStop.setBounds(572, 140, 100, 32);
    asNorm.setBounds(680, 140, 110, 32); asLoop.setBounds(796, 140, 110, 32); asRec.setBounds(806, 646, 150, 36);
    setView(V_PATTERN);
    startTimerHz(15);
}

void ArrangePanel::setView(int v) {
    cur = v;
    const bool P = v == V_PATTERN, S = v == V_SONG, A = v == V_SAMPLER;
    for (auto& b : trans) b.setVisible(P);
    for (juce::Component* c : std::initializer_list<juce::Component*>{&editChain, &playChain, &clearChain, &chainToSong, &memo, &recall, &muteG, &muteP, &chordBtn, &change, &reset, &guide, &root, &scale, &shape}) c->setVisible(P);
    for (juce::Component* c : std::initializer_list<juce::Component*>{&songMode, &loopBtn, &insRow, &delRow, &copyRow, &pasteRow, &fromChain}) c->setVisible(S);
    for (auto& k : asK) k.setVisible(A);
    for (juce::Component* c : std::initializer_list<juce::Component*>{&asName, &asTest, &asGo, &asStop, &asRec, &asNorm, &asLoop}) c->setVisible(A);
    refreshButtons(); repaint();
}

void ArrangePanel::refreshButtons() {
    asNorm.setColour(juce::TextButton::buttonColourId, proc.as.normalize ? pal::accent.withAlpha(0.8f) : pal::panel2);
    asLoop.setColour(juce::TextButton::buttonColourId, proc.as.autoLoop ? pal::accent.withAlpha(0.8f) : pal::panel2);
    const int tm = proc.engine.transMode.load();
    for (int i = 0; i < 4; ++i) trans[i].setColour(juce::TextButton::buttonColourId, i == tm ? pal::accent.withAlpha(0.8f) : pal::panel2);
    muteG.setColour(juce::TextButton::buttonColourId, proc.muteMode == 0 ? pal::accent.withAlpha(0.8f) : pal::panel2);
    muteP.setColour(juce::TextButton::buttonColourId, proc.muteMode == 1 ? pal::accent.withAlpha(0.8f) : pal::panel2);
    playChain.setColour(juce::TextButton::buttonColourId, proc.mode() == DigivertProcessor::MODE_CHAIN ? pal::play.withAlpha(0.7f) : pal::panel2);
    songMode.setColour(juce::TextButton::buttonColourId, proc.mode() == DigivertProcessor::MODE_SONG ? pal::play.withAlpha(0.7f) : pal::panel2);
    chordBtn.setToggleState(proc.uiPat.hdr.chordOn != 0, juce::dontSendNotification);
    loopBtn.setButtonText(proc.songs[proc.curSong].loop ? "END: LOOP" : "END: STOP");
    recall.setEnabled(proc.hasMemo());
    const int st = proc.asState.load(); const bool busy = st == DigivertProcessor::AS_TEST || st == DigivertProcessor::AS_RUN;
    asTest.setEnabled(!busy); asGo.setEnabled(!busy); asStop.setEnabled(busy);
}

juce::Rectangle<int> ArrangePanel::keyRect(int k) const {
    static const int wx[12] = {0, 0, 1, 1, 2, 3, 3, 4, 4, 5, 5, 6}; static const bool blk[12] = {false, true, false, true, false, false, true, false, true, false, true, false};
    const int kw = 40; return blk[k] ? juce::Rectangle<int>{670 + wx[k] * kw + kw * 2 / 3, 480, kw * 2 / 3, 56} : juce::Rectangle<int>{670 + wx[k] * kw, 480, kw - 2, 96};
}

void ArrangePanel::paint(juce::Graphics& g) {
    g.fillAll(pal::bg);
    auto label = [&](const juce::String& s, int x, int y, int w, float sz = 14.0f, juce::Colour c = pal::dim, bool bold = true) {
        g.setColour(c); g.setFont(juce::FontOptions(sz, bold ? juce::Font::bold : juce::Font::plain)); g.drawText(s, x, y, w, 20, juce::Justification::centredLeft); };
    if (cur == V_PATTERN) {
        const int act = proc.activeSlot(), cue = proc.cuedSlot();
        for (int b = 0; b < 8; ++b) { auto r = bankRect(b).toFloat(); bool any = false; for (int i = 0; i < 16; ++i) any |= proc.slotUsed(b * 16 + i);
            g.setColour(b == bank ? pal::accent : pal::panel); g.fillRoundedRectangle(r, 6);
            g.setColour(b == bank ? pal::bg : any ? pal::text : pal::dim); g.setFont(juce::FontOptions(17.0f, juce::Font::bold)); g.drawText(juce::String::charToString((juce::juce_wchar)('A' + b)), r.toNearestInt(), juce::Justification::centred);
            if (act / 16 == b && b != bank) { g.setColour(pal::note); g.fillEllipse(r.getRight() - 10, r.getY() + 4, 6, 6); } }
        const bool blink = (juce::Time::getMillisecondCounter() / 250) % 2 == 0;
        for (int i = 0; i < 16; ++i) {
            const int s = bank * 16 + i; auto r = padRect(i).toFloat();
            const bool used = proc.slotUsed(s), isAct = s == act, isCue = s == cue;
            juce::Colour c = isAct ? pal::note : used ? pal::panel2.brighter(0.25f) : pal::panel;
            if (isCue && blink) c = pal::note.withAlpha(0.55f);
            g.setColour(c); g.fillRoundedRectangle(r, 8);
            g.setColour(isAct ? pal::bg : used ? pal::text : pal::dim); g.setFont(juce::FontOptions(18.0f, juce::Font::bold));
            g.drawText(DigivertProcessor::patName(s), r.toNearestInt().reduced(10, 6), juce::Justification::topLeft);
            g.setFont(juce::FontOptions(12.0f));
            juce::String sub = isAct ? "PLAYING" : isCue ? "NEXT" : used ? "" : "empty";
            int inChain = 0; for (int v : proc.chain) if (v == s) ++inChain;
            if (inChain) sub += (sub.isEmpty() ? "" : "  ") + juce::String("chain x") + juce::String(inChain);
            g.drawText(sub, r.toNearestInt().reduced(10, 6), juce::Justification::bottomLeft);
        }
        label("TRANSITION", 0, 214, 110);
        juce::String ch; for (size_t i = 0; i < proc.chain.size(); ++i) ch << (i ? " > " : "") << DigivertProcessor::patName(proc.chain[i]);
        label(chainEdit ? "Click patterns to add them..." : proc.chain.empty() ? "No chain" : ch, 600, 256, 360, 13.0f, chainEdit ? pal::lock : pal::text, false);
        g.setColour(pal::panel2); g.fillRect(0, 296, PW, 1);
        label("PATTERN " + DigivertProcessor::patName(act) + " SETTINGS", 0, 300, 400);
        label("MUTE MODE (the M buttons)", 440, 306, 300);
        label("TEMPORARY SNAPSHOT", 270, 306, 170);
        g.setColour(pal::panel2); g.fillRect(0, 446, PW, 1);
        label("CHORD / SCALE: shapes the notes you play from FL's piano roll, and step NOTE values", 0, 450, 900);
        // keyboard: notes of the scale lit, the chord C (or ROOT) makes outlined
        const auto& H = proc.uiPat.hdr; int cn[4] = {0, 0, 0, 0}; const int nc = chordNotes(60 + H.root, H, cn);
        for (int pass = 0; pass < 2; ++pass) for (int k = 0; k < 12; ++k) {
            static const bool blk[12] = {false, true, false, true, false, false, true, false, true, false, true, false}; if (blk[k] != (pass == 1)) continue;
            auto r = keyRect(k).toFloat(); const bool in = inScale(k, H.root, H.scale);
            g.setColour(blk[k] ? (in ? pal::accent.darker(0.3f) : juce::Colour(0xff101114)) : (in ? pal::accent.withAlpha(0.85f) : pal::text.withAlpha(0.85f))); g.fillRoundedRectangle(r, 3);
            bool inChord = false; for (int i = 0; i < nc; ++i) if (((cn[i] % 12) + 12) % 12 == k) inChord = true;
            if (inChord) { g.setColour(pal::play); g.drawRoundedRectangle(r.reduced(1.5f), 3, 3); }
        }
        label("lit = in scale, green = chord on " + juce::String(kNoteNames[H.root]), 670, 580, 290, 12.0f, pal::dim, false);
        g.setColour(pal::dim); g.setFont(juce::FontOptions(12.5f)); g.drawFittedText(kPatHelp, 0, 606, PW, 84, juce::Justification::topLeft, 5);
    } else if (cur == V_SONG) {
        for (int i = 0; i < NUM_SONGS; ++i) { auto r = songSlotRect(i).toFloat(); const bool on = i == proc.curSong, used = !proc.songs[i].rows.empty();
            g.setColour(on ? pal::accent : pal::panel); g.fillRoundedRectangle(r, 6);
            g.setColour(on ? pal::bg : used ? pal::text : pal::dim); g.setFont(juce::FontOptions(15.0f, juce::Font::bold)); g.drawText(juce::String(i + 1), r.toNearestInt(), juce::Justification::centred); }
        g.setColour(pal::dim); g.setFont(juce::FontOptions(12.0f, juce::Font::bold));
        static const char* hd[6] = {"ROW", "LABEL", "PATTERN", "PLAYS", "LENGTH", "MUTES (click)"}; static const int hx[6] = {6, 56, 182, 288, 374, 500};
        for (int i = 0; i < 6; ++i) g.drawText(hd[i], hx[i], 98, 160, 20, juce::Justification::centredLeft);
        auto& rs = rows(); const int playing = proc.mode() == DigivertProcessor::MODE_SONG ? proc.songRow() : -1;
        for (int v = 0; v < 14; ++v) {
            const int ri = songScroll + v; auto r = rowRect(v).toFloat();
            if (ri > (int)rs.size()) break;
            if (ri == (int)rs.size()) { g.setColour(pal::panel); g.fillRoundedRectangle(r, 5); g.setColour(pal::dim); g.setFont(juce::FontOptions(14.0f, juce::Font::bold));
                g.drawText(juce::String("END: ") + (proc.songs[proc.curSong].loop ? "LOOP" : "STOP") + (rs.empty() ? "   (empty song: press INSERT ROW)" : ""), r.toNearestInt().reduced(8, 0), juce::Justification::centredLeft); break; }
            const auto& row = rs[(size_t)ri];
            g.setColour(ri == songSel ? pal::panel2.brighter(0.2f) : pal::panel); g.fillRoundedRectangle(r, 5);
            if (ri == playing) { g.setColour(pal::play.withAlpha(0.25f)); g.fillRoundedRectangle(r.withWidth(PW * juce::jlimit(0.02f, 1.0f, proc.engine.rowProgress.load())), 5);
                g.setColour(pal::play); g.drawRoundedRectangle(r.reduced(1), 5, 2); }
            g.setColour(pal::text); g.setFont(juce::FontOptions(15.0f, juce::Font::bold));
            g.drawText(juce::String(ri + 1), 6, (int)r.getY(), 44, 34, juce::Justification::centredLeft);
            g.setFont(juce::FontOptions(15.0f));
            g.drawText(kRowLabels[row.label % 16], 56, (int)r.getY(), 120, 34, juce::Justification::centredLeft);
            g.drawText(DigivertProcessor::patName(row.pat), 182, (int)r.getY(), 100, 34, juce::Justification::centredLeft);
            g.drawText("x" + juce::String(row.reps), 288, (int)r.getY(), 80, 34, juce::Justification::centredLeft);
            g.drawText(row.len ? juce::String(row.len) : "AUTO " + juce::String(proc.rowSteps(row)), 374, (int)r.getY(), 120, 34, juce::Justification::centredLeft);
            for (int t = 0; t < NUM_TRACKS; ++t) { auto mr = muteCell(v, t).toFloat(); const bool mu = row.muteSet ? ((row.mute >> t) & 1) : false;
                g.setColour(mu ? pal::note : row.muteSet ? pal::panel2.brighter(0.3f) : pal::panel2); g.fillRoundedRectangle(mr, 3);
                if (t == 8 || t == 12 || t == 15) { g.setColour(pal::dim.withAlpha(0.5f)); g.fillRect(mr.getX() - 2, mr.getY(), 1.0f, mr.getHeight()); } }
        }
        g.setColour(pal::dim); g.setFont(juce::FontOptions(12.5f)); g.drawFittedText(kSongHelp, 0, 632, PW, 60, juce::Justification::topLeft, 4);
    } else {
        label("NAME", 0, 146, 70);
        auto pr = juce::Rectangle<float>(0, 186, PW, 12); g.setColour(pal::panel); g.fillRoundedRectangle(pr, 4);
        const int st = proc.asState.load(); const bool busy = st == DigivertProcessor::AS_TEST || st == DigivertProcessor::AS_RUN;
        if (busy) { g.setColour(pal::play); g.fillRoundedRectangle(pr.withWidth(PW * proc.asProgress.load()), 4); }
        label(proc.asStatus.isEmpty() ? (proc.hasSamplerInput() ? "Ready. Samples go to TRACK " + juce::String(ed.selectedTrack() + 1) + "." : "Digivert's audio input is off: see step 5 below.") : proc.asStatus,
              0, 206, PW, 15.0f, proc.asStatus.startsWith("Done") ? pal::play : pal::text, false);
        label("Estimate: " + proc.asEstimate(), 684, 146, 276, 13.0f, pal::dim, false);
        label("Samples go to the selected track: TRACK " + juce::String(juce::jlimit(0, 7, ed.selectedTrack()) + 1) + (ed.selectedTrack() >= 8 ? " (select an audio track first)" : ""), 0, 232, PW, 13.0f);
        g.setColour(pal::text.withAlpha(0.85f)); g.setFont(juce::FontOptions(14.0f)); g.drawFittedText(kAsHelp, 0, 262, PW, 300, juce::Justification::topLeft, 14);
    }
}

void ArrangePanel::padClicked(int s, const juce::MouseEvent& e) {
    if (e.mods.isPopupMenu()) {
        juce::PopupMenu m;
        m.addItem(1, "Copy " + DigivertProcessor::patName(s));
        m.addItem(2, "Paste here", proc.hasClipboard());
        m.addItem(3, "Clear sequence (keep sounds)", proc.slotUsed(s));
        m.addItem(4, s == proc.activeSlot() ? "Clear whole pattern (sounds back to the start kit)" : "Clear whole pattern", proc.slotUsed(s));
        m.showMenuAsync(juce::PopupMenu::Options(), [safe = juce::Component::SafePointer<ArrangePanel>(this), s](int r) {
            if (!safe) return; auto& p = safe->proc;
            if (r == 1) p.copyPattern(s); else if (r == 2) p.pastePattern(s); else if (r == 3) p.clearPattern(s, false); else if (r == 4) p.clearPattern(s, true);
            safe->ed.repaintAll(); });
        return;
    }
    if (chainEdit) { auto c = proc.chain; if ((int)c.size() < MAX_CHAIN) c.push_back(s); proc.setChain(c); repaint(); return; }
    proc.selectPattern(s);
    repaint();
}

int ArrangePanel::cellAt(juce::Point<int> p, int& row) const {
    for (int v = 0; v < 14; ++v) if (rowRect(v).contains(p)) { row = songScroll + v;
        const int x = p.x; if (x < 50) return 0; if (x < 180) return 1; if (x < 286) return 2; if (x < 372) return 3; if (x < 496) return 4;
        for (int t = 0; t < NUM_TRACKS; ++t) if (muteCell(v, t).contains(p)) return 10 + t; return -1; }
    row = -1; return -1;
}

void ArrangePanel::songCell(int ri, int col, int d) {
    auto& rs = rows(); if (ri < 0 || ri >= (int)rs.size() || d == 0) return;
    auto& r = rs[(size_t)ri];
    switch (col) {
        case 1: r.label = (uint8_t)((r.label + 16 + d) % 16); break;
        case 2: r.pat = (uint8_t)juce::jlimit(0, NUM_SLOTS - 1, (int)r.pat + d); break;
        case 3: r.reps = (uint16_t)juce::jlimit(1, 99, (int)r.reps + d); break;
        case 4: { int L = r.len ? r.len : 0; const int stepSz = L >= 64 ? 16 : L >= 16 ? 4 : 1; L += d * stepSz; if (L > 0 && L < 2) L = d > 0 ? 2 : 0; r.len = (uint16_t)juce::jlimit(0, 8192, L); break; }
        default: return;
    }
    proc.songChanged(); repaint();
}

void ArrangePanel::mouseDown(const juce::MouseEvent& e) {
    proc.noteUserActivity();
    const auto p = e.getPosition();
    if (cur == V_PATTERN) {
        for (int b = 0; b < 8; ++b) if (bankRect(b).contains(p)) { bank = b; repaint(); return; }
        for (int i = 0; i < 16; ++i) if (padRect(i).contains(p)) { padClicked(bank * 16 + i, e); return; }
        return;
    }
    if (cur == V_SONG) {
        for (int i = 0; i < NUM_SONGS; ++i) if (songSlotRect(i).contains(p)) { proc.curSong = i; songSel = 0; songScroll = 0; proc.songChanged(); refreshButtons(); repaint(); return; }
        int ri; const int col = cellAt(p, ri);
        if (ri < 0 || ri >= (int)rows().size()) return;
        songSel = ri;
        if (col >= 10) { auto& r = rows()[(size_t)ri]; if (!r.muteSet) { r.muteSet = 1; r.mute = r.pat == proc.activeSlot() ? proc.uiPat.hdr.mute : 0; }
                         r.mute = (uint16_t)(r.mute ^ (1 << (col - 10))); proc.songChanged(); repaint(); return; }
        if (e.mods.isPopupMenu() && col == 4) { rows()[(size_t)ri].len = 0; proc.songChanged(); }
        dragRow = ri; dragCol = col; dragY = p.y; dragAcc = 0; repaint();
    }
}
void ArrangePanel::mouseDrag(const juce::MouseEvent& e) {
    if (cur != V_SONG || dragRow < 0 || dragCol < 1 || dragCol > 4) return;
    const int dy = dragY - e.getPosition().y; const int per = 8;
    const int steps = dy / per - dragAcc; if (steps != 0) { songCell(dragRow, dragCol, steps); dragAcc += steps; }
}
void ArrangePanel::mouseUp(const juce::MouseEvent&) { dragRow = -1; dragCol = -1; }
void ArrangePanel::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& w) {
    if (cur != V_SONG) return;
    int ri; const int col = cellAt(e.getPosition(), ri);
    const int d = w.deltaY > 0 ? 1 : w.deltaY < 0 ? -1 : 0;
    if (col >= 1 && col <= 4 && ri < (int)rows().size()) { songCell(ri, col, d); return; }
    songScroll = juce::jlimit(0, std::max(0, (int)rows().size() + 1 - 14), songScroll - d); repaint();
}
void ArrangePanel::mouseDoubleClick(const juce::MouseEvent& e) {
    if (cur != V_SONG) return;
    int ri; const int col = cellAt(e.getPosition(), ri);
    if (col != 1 || ri < 0 || ri >= (int)rows().size()) return;
    juce::PopupMenu m; for (int i = 0; i < 16; ++i) m.addItem(i + 1, kRowLabels[i]);
    m.showMenuAsync(juce::PopupMenu::Options(), [safe = juce::Component::SafePointer<ArrangePanel>(this), ri](int r) {
        if (!safe || r <= 0) return; auto& rs = safe->rows(); if (ri < (int)rs.size()) { rs[(size_t)ri].label = (uint8_t)(r - 1); safe->proc.songChanged(); safe->repaint(); } });
}
void ArrangePanel::mouseMove(const juce::MouseEvent& e) {
    juce::String tip;
    if (cur == V_PATTERN) { for (int i = 0; i < 16; ++i) if (padRect(i).contains(e.getPosition())) tip = "Pattern " + DigivertProcessor::patName(bank * 16 + i) + ". " + kPatHelp;
                            for (int b = 0; b < 8; ++b) if (bankRect(b).contains(e.getPosition())) tip = "Bank " + juce::String::charToString((juce::juce_wchar)('A' + b)) + ": shows its 16 patterns."; }
    if (cur == V_SONG) { int ri; const int col = cellAt(e.getPosition(), ri);
        if (col >= 10) tip = "Mute " + juce::String(col - 10 < 8 ? "track " + juce::String(col - 9) : col - 10 < 12 ? "bus " + juce::String(col - 17) : col - 10 < 15 ? "send " + juce::String(col - 21) : juce::String("the mix")) + " on this row.";
        else if (col >= 1) tip = kSongHelp;
        for (int i = 0; i < NUM_SONGS; ++i) if (songSlotRect(i).contains(e.getPosition())) tip = "Song " + juce::String(i + 1) + ": click to edit it. PLAY SONG plays the selected song."; }
    setTooltip(tip);
}
