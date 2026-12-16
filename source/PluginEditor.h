#pragma once
#include "PluginProcessor.h"

namespace pal {
const juce::Colour bg{0xff16171b}, panel{0xff22242a}, panel2{0xff2c2f36}, text{0xffe6e6e6}, dim{0xff8a8f99},
    accent{0xffff8a3d}, note{0xffe0453a}, lock{0xffe8c547}, play{0xff4fd18b}, sel{0xff57a6ff};
}

// A knob: drag up/down (Shift = fine), double-click = default, right-click = clear the step's lock.
struct Knob : juce::Component, juce::SettableTooltipClient {
    std::function<float()> get; std::function<void(float)> set; std::function<juce::String(float)> fmt;
    std::function<void()> onClear; std::function<bool()> isLocked;
    juce::String name; float lo = 0, hi = 127, def = 0; bool discrete = false; float dragStart = 0, startVal = 0;
    void paint(juce::Graphics&) override;
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseDoubleClick(const juce::MouseEvent&) override;
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
};

struct UndoArrow : juce::Button { bool redo; explicit UndoArrow(bool r) : juce::Button(r ? "redo" : "undo"), redo(r) {}
    void paintButton(juce::Graphics&, bool over, bool down) override; };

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
private:
    struct Content : juce::Component { DigivertEditor& ed; explicit Content(DigivertEditor& e) : ed(e) {}
        void paint(juce::Graphics& g) override; void mouseDown(const juce::MouseEvent&) override; void mouseUp(const juce::MouseEvent&) override; };
    void timerCallback() override;
    void layout();
    void refreshKnobs();
    void selectTrack(int t); void selectStep(int s);
    void stepClicked(int s, const juce::MouseEvent&);
    juce::String fmtParam(int p, float v) const;
    juce::Rectangle<int> trackRect(int t) const, stepRect(int s) const, pageTabRect(int i) const, subTabRect(int i) const, seqPageRect(int i) const;
    int numSub() const;
    void toggleHelp();
    void loadSampleDialog();
    int knobParam(int i) const;

    DigivertProcessor& proc;
    Content content{*this};
    std::unique_ptr<juce::TooltipWindow> tips;
    juce::TextButton help{"?"}, loadBtn{"LOAD SAMPLE"}, kitBtn{"KIT SOUND"}, fillBtn{"FILL"}, lenDown{"-"}, lenUp{"+"}, spdBtn{"1X"}, clearLocks{"CLEAR LOCKS"}, kindBtn{"NOTE TRIG"};
    UndoArrow undoBtn{false}, redoBtn{true};
    Knob knobs[8], stepKnobs[9], swing;
    std::unique_ptr<juce::FileChooser> chooser;
    juce::ApplicationProperties props;
    int track = 0, page = 1, sub = 0, stepSel = -1, seqPage = 0;
    bool resizing = false;
};
