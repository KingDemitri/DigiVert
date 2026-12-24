#pragma once
#include "PluginProcessor.h"

namespace pal {
const juce::Colour bg{0xff16171b}, panel{0xff22242a}, panel2{0xff2c2f36}, text{0xffe6e6e6}, dim{0xff8a8f99},
    accent{0xffff8a3d}, note{0xffe0453a}, lock{0xffe8c547}, play{0xff4fd18b}, sel{0xff57a6ff};
}

// A knob: drag up/down (Shift = fine), double-click = default, right-click = clear the step's lock.
struct Knob : juce::Component, juce::SettableTooltipClient {
    std::function<float()> get; std::function<void(float)> set; std::function<juce::String(float)> fmt;
    std::function<void(bool)> onGesture;   // true = a drag starts, false = it ended (one automation gesture for the host)
    std::function<void()> onClear, onMenu; std::function<bool()> isLocked;
    std::vector<float> snapPts;   // Ctrl-drag snaps to these (comb FREQ: the C notes)
    juce::String name; float lo = 0, hi = 127, def = 0; bool discrete = false; float snap = 0; float dragStart = 0, startVal = 0;
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override { if (onGesture) onGesture(false); }
    void mouseDoubleClick(const juce::MouseEvent&) override;
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
};

struct UndoArrow : juce::Button { bool redo; explicit UndoArrow(bool r) : juce::Button(r ? "redo" : "undo"), redo(r) {}
    void paintButton(juce::Graphics&, bool over, bool down) override; };

class ArrangePanel; class ToolPanel;
class DigivertEditor : public juce::AudioProcessorEditor, public juce::FileDragAndDropTarget, private juce::Timer {
public:
    explicit DigivertEditor(DigivertProcessor&);
    ~DigivertEditor() override;
    void paint(juce::Graphics&) override;
    void resized() override;
    bool keyPressed(const juce::KeyPress&) override;
    bool isInterestedInFileDrag(const juce::StringArray&) override { return true; }
    void filesDropped(const juce::StringArray&, int x, int y) override;
    static constexpr int W = 1200, H = 760;
    int selectedTrack() const { return track; }
    void repaintAll() { refreshKnobs(); content.repaint(); }
    // stage 5
    void showPanel(int view);                        // -1 = hide (back to the track pages)
    int panelView() const;
    ArrangePanel* panel() { return arrange.get(); }
    ToolPanel* tools() { return toolPanel.get(); }
    // stage 5.2: knob menu (lock on all trigs...), track menu (copy / paste / swap), transforms
    void knobMenu(int i); void knobMenuResult(int pid, int r);
    void trackMenu(int t); void trackMenuResult(int t, int r);
    void transformMenu(); void transform(int op, bool wholeTrack);
    void lockAll(int pid, float v, bool wholeTrack); void clearParamLocks(int pid);
    juce::TextButton xformBtn{"TRANSFORM"}, editInstBtn{"EDIT INSTRUMENT"};
    juce::Rectangle<int> muteRect(int t) const { return {182, 70 + t * 38 + 6, 24, 22}; }
    juce::Rectangle<int> arpRect(int i) const { return {230 + i * 60, 428, 56, 110}; }
    bool arpEditorVisible() const { return page == 0 && track < 8 && std::min(sub, numSub() - 1) == 1 && stepSel < 0; }
    bool eucPageVisible() const { return page == 0 && std::min(sub, numSub() - 1) == (track < 8 ? 2 : 1); }
    void bakeEuclid();
    int ctlSrc = 0;                                   // SETUP > CONTROLS: which source the knobs show
    bool ctlPageVisible() const { return page == 6 && track < 8 && numSub() > 2 && std::min(sub, numSub() - 1) == 2; }
    juce::Rectangle<int> ctlSrcRect(int i) const { return {230 + i * 160, 404, 154, 30}; }
    void presetMenu(); void savePresetDialog();
private:
    struct Content : juce::Component, juce::SettableTooltipClient { DigivertEditor& ed; explicit Content(DigivertEditor& e) : ed(e) {}
        void paint(juce::Graphics& g) override; void mouseDown(const juce::MouseEvent&) override; void mouseUp(const juce::MouseEvent&) override;
        void mouseDrag(const juce::MouseEvent&) override; void mouseDoubleClick(const juce::MouseEvent&) override; void mouseMove(const juce::MouseEvent&) override; };
    void timerCallback() override;
    void layout();
    void refreshKnobs();
    void selectTrack(int t); void selectStep(int s);
    void stepClicked(int s, const juce::MouseEvent&);
    juce::String fmtParam(int p, float v) const;
    juce::Rectangle<int> trackRect(int t) const, stepRect(int s) const, pageTabRect(int i) const, subTabRect(int i) const, seqPageRect(int i) const;
    void toggleHelp();
    void loadSampleDialog();
  public:
    int knobParam(int i) const;
    Knob& knobAt(int i) { return knobs[i]; }   // for tests
    int subSelected() const { return subSel; }
  private:
  public:   // used by the headless test
    int machine() const { return track < 8 ? (int)std::round(proc.getParam(track, dv::MACH)) : 0; }
    bool subMode() const { return track < 8 && machine() == dv::M_SUB; }
    dv::Step* laneSteps() { return subMode() && subSel >= 0 ? proc.uiPat.sub[track][subSel] : proc.uiPat.t[track].steps; }
    bool isSubParam(int p) const { return subMode() && subSel >= 0 && dv::perSub(p); }
    float paramValue(int p);                    // what a knob shows: the step's lock, the subtrack's value or the track's
    void setParamValue(int p, float v);
    void pickFx(int p, int type);
    // Pulse Gate pattern editor (FX page, when the slot holds a Pulse Gate)
    int pulseSlot() const;                           // -1 = editor hidden
    juce::Rectangle<int> pulseRect(int i) const { return {230 + i * 60, 428, 56, 110}; }
    void pulseOp(int op);
    juce::TextButton pgBtn[8];
    int pgDrag = -1;
    void setMachine(int m);
    void setPage(int pg, int sb) { page = pg; sub = sb; refreshKnobs(); content.repaint(); }
    void setSubSel(int s) { subSel = s; stepSel = -1; refreshKnobs(); content.repaint(); }
    void selectTrackPublic(int t) { selectTrack(t); }
    juce::Rectangle<int> waveRect() const { return {230, 142, 960, 204}; }
    juce::Rectangle<int> subBtnRect(int i) const { return {230 + i * 106, 548, 100, 40}; }
  private:
    void showMachineMenu();
    void layoutWaveButtons();
    void makeSliceGrid(); void sliceLocks(bool random);
    void loadInstrumentDialog();
    void rrMenu();
    bool waveVisible() const { return page == 1 && track < 8 && sub == waveSub(); }
  public:
    const char* subTitle(int i) const;          // sub-page titles depend on the track's machine
    int numSub() const;
    int waveSub() const { return numSub() - 1; }
  private:
    void loadWtDialog(int osc, bool generate);
    juce::Rectangle<int> wtPanelRect(int osc) const;
    int currentSlot();
    juce::String waveInfo();
    // waveform cache
    const dv::Sample* waveSmp = nullptr; std::vector<float> waveMin, waveMax;
    int shownTypes = -1;                             // machine and FX types on screen: the host can change them
    int dragSlice = -1, dragKind = 0;   // 0 start (linked to the previous end), 1 last end, 2 loop point
    int sliceCount = 16; bool transients = false; int selSlice = -1;

    DigivertProcessor& proc;
    Content content{*this};
    std::unique_ptr<juce::TooltipWindow> tips;
    juce::TextButton help{"?"}, loadBtn{"LOAD SAMPLE"}, kitBtn{"KIT SOUND"}, fillBtn{"FILL"}, lenDown{"-"}, lenUp{"+"}, spdBtn{"1X"}, clearLocks{"CLEAR LOCKS"}, kindBtn{"NOTE TRIG"};
    juce::TextButton machBtn{"MACHINE"}, cntDown{"-"}, cntUp{"+"}, transBtn{"TRANSIENTS"}, gridBtn{"MAKE SLICE GRID"}, linBtn{"LINEAR LOCKS"}, rndBtn{"RANDOM LOCKS"},
        instBtn{"LOAD INSTRUMENT"}, rrBtn{"ROUND ROBIN"}, subBtns[9], wtLoad[2], wtMake[2];
    UndoArrow undoBtn{false}, redoBtn{true};
    juce::TextButton ptnBtn{"PTN A01"}, songBtn{"SONG"}, smplBtn{"SAMPLER"}, presetBtn{"PRESET"}, savePresetBtn{"SAVE"}, bakeBtn{"MAKE TRIGS"};
    std::unique_ptr<ArrangePanel> arrange;
    std::unique_ptr<ToolPanel> toolPanel;
    int arpDrag = -1;
    Knob knobs[8], stepKnobs[9], swing;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::ApplicationProperties props;
    int track = 0, page = 1, sub = 0, stepSel = -1, seqPage = 0, subSel = 0;
    bool resizing = false;
};
