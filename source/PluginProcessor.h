#pragma once
#include <JuceHeader.h>
#include "Engine.h"

class DigivertProcessor : public juce::AudioProcessor, private juce::Timer {
public:
    DigivertProcessor();
    ~DigivertProcessor() override;

    void prepareToPlay(double sampleRate, int samplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported(const BusesLayout& layouts) const override;
    void processBlock(juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }
    const juce::String getName() const override { return "Digivert"; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    double getTailLengthSeconds() const override { return 8.0; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return "Default"; }
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock&) override;
    void setStateInformation(const void*, int) override;

    // ---- used by the editor (message thread)
    dv::Engine engine;
    dv::Pattern uiPat;                       // the editable pattern; pushed to the audio thread on change
    void patternChanged() { const juce::SpinLock::ScopedLockType l(patLock); patDirty = true; }
    float getParam(int t, int p) const { return engine.base[t][p].load(); }
    void setParam(int t, int p, float v) { engine.base[t][p].store(juce::jlimit(dv::kParams[p].lo, dv::kParams[p].hi, v)); }
    bool loadSample(int track, const juce::File& f);
    void useKitSample(int track);
    juce::String sampleName(int t) const { const juce::ScopedLock l(stateLock); return sampleNames[t]; }
    std::atomic<int> playStep[dv::NUM_TRACKS];       // for the UI playhead (-1 = stopped)
    float uiScale = 1.0f;

    // undo / redo (Tailform pattern)
    void undo(); void redo(); bool canUndo() const { return historyPos > 0; } bool canRedo() const { return historyPos + 1 < (int)history.size(); }
    void noteUserActivity() { userActivity = true; }

    juce::AudioProcessorValueTreeState apvts;
private:
    static BusesProperties makeBuses() {
        auto b = BusesProperties().withOutput("Main", juce::AudioChannelSet::stereo(), true);
        for (int i = 2; i <= dv::NUM_OUTS; ++i) b = b.withOutput("Out " + juce::String(i), juce::AudioChannelSet::stereo(), false);
        return b;
    }
    void timerCallback() override;
    juce::String stateString();
    void applyStateString(const juce::String&, bool includeUi);
    juce::uint64 stateHash();
    void captureIfChanged(bool force);

    juce::SpinLock patLock; bool patDirty = true;
    mutable juce::CriticalSection stateLock;
    juce::String sampleNames[8], samplePaths[8];
    std::vector<dv::SamplePtr> graveyard;
    juce::AudioFormatManager formats;
    std::vector<dv::Engine::MidiEv> midiScratch;
    std::shared_ptr<bool> alive = std::make_shared<bool>(true);

    std::vector<juce::String> history; int historyPos = -1; juce::uint64 baseline = 0, pendingHash = 0; int steadyTicks = 0; bool userActivity = false;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(DigivertProcessor)
};
