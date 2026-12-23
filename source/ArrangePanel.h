// Digivert stage 5 UI: PATTERN (banks, transitions, chain, mutes, chord/scale), SONG and AUTO SAMPLER views.
#pragma once
#include "PluginEditor.h"

class ArrangePanel : public juce::Component, public juce::SettableTooltipClient, private juce::Timer {
public:
    enum View { V_PATTERN, V_SONG, V_SAMPLER };
    ArrangePanel(DigivertEditor& e, DigivertProcessor& p);
    ~ArrangePanel() override { stopTimer(); }
    void setView(int v);
    int view() const { return cur; }
    void paint(juce::Graphics&) override;
    void resized() override {}
    void mouseDown(const juce::MouseEvent&) override;
    void mouseDrag(const juce::MouseEvent&) override;
    void mouseUp(const juce::MouseEvent&) override;
    void mouseWheelMove(const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void mouseDoubleClick(const juce::MouseEvent&) override;
    void mouseMove(const juce::MouseEvent&) override;
    static constexpr int PW = 960, PH = 696;
    // geometry (used by the test)
    juce::Rectangle<int> bankRect(int i) const { return {i * 64, 8, 58, 36}; }
    juce::Rectangle<int> padRect(int i) const { return {(i % 8) * 120, 52 + (i / 8) * 76, 114, 70}; }
    juce::Rectangle<int> songSlotRect(int i) const { return {i * 60, 8, 56, 36}; }
    juce::Rectangle<int> rowRect(int vis) const { return {0, 122 + vis * 36, PW, 34}; }
    juce::Rectangle<int> muteCell(int vis, int t) const { return {500 + t * 22, 122 + vis * 36 + 6, 20, 22}; }
    juce::Rectangle<int> keyRect(int k) const;
    int bank = 0, songSel = 0, songScroll = 0;
    bool chainEdit = false;
    juce::TextButton trans[4], editChain{"EDIT CHAIN"}, playChain{"PLAY CHAIN"}, clearChain{"CLEAR CHAIN"}, chainToSong{"CHAIN > SONG"},
        memo{"MEMORIZE"}, recall{"RECALL"}, muteG{"GLOBAL"}, muteP{"PATTERN"}, chordBtn{"CHORD"},
        songMode{"PLAY SONG"}, loopBtn{"END: LOOP"}, insRow{"INSERT ROW"}, delRow{"DELETE ROW"}, copyRow{"COPY ROW"}, pasteRow{"PASTE ROW"}, fromChain{"FROM CHAIN"},
        asTest{"TEST NOTE"}, asGo{"START"}, asStop{"CANCEL"}, asRec{"RECORDER"}, asNorm{"NORMALIZE"}, asLoop{"AUTO LOOP"};
    Knob change, reset, guide, root, scale, shape;
    Knob asK[8];
    juce::TextEditor asName;
private:
    void timerCallback() override { repaint(); refreshButtons(); }
    void refreshButtons();
    void padClicked(int slot, const juce::MouseEvent&);
    void songCell(int row, int col, int delta);
    int cellAt(juce::Point<int>, int& row) const;   // song table column (-1 none)
    std::vector<dv::SongRow>& rows() { return proc.songs[proc.curSong].rows; }
    DigivertEditor& ed; DigivertProcessor& proc;
    int cur = V_PATTERN;
    int dragRow = -1, dragCol = -1, dragY = 0, dragAcc = 0;
    dv::SongRow rowClip; bool hasRowClip = false;
};
