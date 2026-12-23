// Digivert stage 5.2 UI: the instrument editor (Subtracks kits and Multi Player instruments) and the Recorder.
#pragma once
#include "PluginEditor.h"

class ToolPanel : public juce::Component, public juce::SettableTooltipClient, public juce::FileDragAndDropTarget, private juce::Timer {
public:
    enum View { V_INST = 3, V_REC = 4 };
    ToolPanel(DigivertEditor& e, DigivertProcessor& p);
    ~ToolPanel() override { stopTimer(); }
    void setView(int v);
    int view() const { return cur; }
    void paint(juce::Graphics&) override;
    void resized() override {}
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void mouseDoubleClick(const juce::MouseEvent&) override;
    bool isInterestedInFileDrag(const juce::StringArray&) override { return true; }
    void filesDropped(const juce::StringArray&, int, int) override;
    void fileDragEnter(const juce::StringArray&, int, int) override { dropHi = true; repaint(); }
    void fileDragExit(const juce::StringArray&) override { dropHi = false; repaint(); }
    void paintOverChildren(juce::Graphics&) override;
    static constexpr int PW = 960, PH = 696;

    // ---- instrument editor state (public for the headless test)
    DigivertProcessor::InstSpec spec; int specTrack = -1;
    int zone = 0, layer = 0, reg = 0;
    bool followKey = false, snapZero = true;
    void reloadSpec();                     // read the track's instrument into the editor
    void commit();                         // rebuild the instrument from the editor's copy
    DigivertProcessor::ZoneSpec* curZone() { return zone >= 0 && zone < (int)spec.zones.size() ? &spec.zones[(size_t)zone] : nullptr; }
    DigivertProcessor::LayerSpec* curLayer() { auto* z = curZone(); return z && layer >= 0 && layer < (int)z->layers.size() ? &z->layers[(size_t)layer] : nullptr; }
    DigivertProcessor::RegSpec* curReg() { auto* L = curLayer(); return L && reg >= 0 && reg < (int)L->regs.size() ? &L->regs[(size_t)reg] : nullptr; }
    void addLayer(); void removeLayer(); void splitEvenly(); void removeSample();
    void addFiles(const juce::Array<juce::File>& files, bool asLayers);
    bool autoLoop();
    // geometry
    juce::Rectangle<int> zoneRect(int i) const;          // Subtracks: 8 boxes; Multi: key i (0-127) on the keyboard strip
    juce::Rectangle<int> velBar() const { return {10, 128, 450, 26}; }
    juce::Rectangle<int> layerRow(int i) const { return {10, 160 + i * 22, 450, 20}; }
    juce::Rectangle<int> regRow(int i) const { return {490, 128 + i * 22, 460, 20}; }
    juce::Rectangle<int> waveArea() const { return {10, 486, 940, 150}; }
    juce::Rectangle<int> recWave() const { return {10, 300, 940, 260}; }
    juce::Rectangle<int> meterRect() const { return {10, 236, 940, 22}; }

    // ---- recorder state
    int recTrim[2] = {0, 0}; int recSub = 0;
    double viewA = 0, viewB = 1;   // visible part of the waveform, 0..1 of the sample

    juce::TextButton bBack{"BACK"}, bNewKit{"NEW EMPTY KIT"}, bLoad{"LOAD SFZ / FOLDER"}, bExport{"EXPORT SFZ"}, bLoopRel{"LOOP ON RELEASE"}, bFollow{"FOLLOW KEY"},
        bAddLayer{"+ LAYER"}, bDelLayer{"- LAYER"}, bSplit{"SPLIT EVENLY"}, bAddRR{"ADD SAMPLES"}, bAddLayers{"ADD AS LAYERS"}, bDelReg{"REMOVE"},
        bLoop{"LOOP"}, bAutoLoop{"AUTO LOOP"}, bSnap{"SNAP TO ZERO"}, bFit{"ZOOM FIT"},
        bToSampler{"AUTO SAMPLER"}, bArm{"ARM"}, bStop{"STOP"}, bDiscard{"DISCARD"}, bNorm{"NORMALIZE"},
        bSaveTrack{"SAVE TO TRACK"}, bSaveSub{"SAVE TO SUBTRACK"}, bSaveWt{"SAVE AS WAVETABLE"}, bSavePool{"SAVE TO POOL"};
    Knob kLo, kHi, kRR, kGain, kTune, kRoot, kXf;
    Knob kSrc, kLen, kStart, kThr, kSub;
    juce::TextEditor recName;
private:
    void timerCallback() override;
    void refresh();
    void chooseFiles(int mode);          // 0 load instrument, 1 add RR, 2 add layers
    void chooserDone(int mode, const juce::Array<juce::File>& res);
    void exportDialog();
    void saveRec(int dest);
    // waveform
    dv::SamplePtr wsmp; juce::String wpath;
    int markerAt(int x) const;           // 0 start, 1 end, 2 loop start, 3 loop end, -1 none
    double xToPos(int x, juce::Rectangle<int> r, int len) const;
    int posToX(double pos, juce::Rectangle<int> r, int len) const;
    void drawWave(juce::Graphics&, juce::Rectangle<int> r, const float* L, const float* R, int len);
    DigivertEditor& ed; DigivertProcessor& proc;
    int cur = V_INST;
    int drag = -1, dragVel = -1; double panStart = 0, panA = 0, panB = 1; int panX = 0;
    bool dropHi = false;
    std::unique_ptr<juce::FileChooser> chooser;
};
