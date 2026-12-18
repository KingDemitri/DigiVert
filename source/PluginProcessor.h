#pragma once
#include <JuceHeader.h>
#include "Engine.h"
#include <map>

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
    // ---- sample pool (stage 2): every track picks a pool slot with its SAMPLE knob; steps can lock another slot
    int loadSample(int track, const juce::File& f, int lockStep = -1);   // into a free pool slot; returns the slot (0 = failed)
    void useKitSample(int track);
    juce::String sampleName(int t) const;                                 // what the track shows (slot or instrument name)
    juce::String slotName(int slot) const { const juce::ScopedLock l(stateLock); return slot > 0 && slot < dv::POOL ? poolNames[slot] : juce::String(); }
    dv::SamplePtr slotSample(int slot) const { const juce::ScopedLock l(stateLock); return slot > 0 && slot < dv::POOL ? engine.poolOwn[slot] : nullptr; }
    // ---- wavetable pool (stage 3): slots 1-8 hold the built-in tables; WT1/WT2 pick a slot, steps can lock another
    // generate = build the table from the sound of a recording instead of reading the file as raw cycles
    int loadWavetable(int track, const juce::File& f, int osc, int lockStep = -1, bool generate = false);
    juce::String wtName(int slot) const { const juce::ScopedLock l(stateLock); return slot > 0 && slot < dv::WTPOOL ? wtNames[slot] : juce::String(); }
    dv::WtPtr wtTable(int slot) const { const juce::ScopedLock l(stateLock); return slot > 0 && slot < dv::WTPOOL ? engine.wtOwn[slot] : nullptr; }
    // ---- instruments (Multi Player / Subtracks)
    struct RegSpec { juce::String path; int root = 60; double st = 0, en = -1, ls = -1, le = -1; bool loop = false; float xf = 0; float lorand = -1, hirand = -1; };
    struct LayerSpec { int lo = 0, hi = 127, rr = 0; std::vector<RegSpec> regs; };
    struct ZoneSpec { int root = 60; std::vector<LayerSpec> layers; };
    struct InstSpec { juce::String name; bool subtracks = false; std::vector<ZoneSpec> zones; bool empty() const { return zones.empty(); } };
    bool loadInstrument(int track, const juce::File& f);                  // .sfz, a folder, or one audio file
    bool setSubtrackSample(int track, int sub, const juce::File& f);
    void setRoundRobin(int track, int mode);                              // every layer of the instrument
    InstSpec instSpec(int t) const { const juce::ScopedLock l(stateLock); return insts[t]; }
    dv::InstPtr instrument(int t) const { const juce::ScopedLock l(stateLock); return engine.instOwn[t]; }
    static bool parseSfz(const juce::File& f, InstSpec& out, juce::String& err);
    static int noteFromName(const juce::String& fileName);
    static juce::String specString(const InstSpec&);                // "Piano_C#3" -> 49 (C4 = 60), -1 if none
    // ---- subtracks
    float getSubParam(int t, int s, int p) const { return engine.subBase[t][s][p].load(); }
    void setSubParam(int t, int s, int p, float v) { engine.subBase[t][s][p].store(juce::jlimit(dv::kParams[p].lo, dv::kParams[p].hi, v)); }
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
    juce::String poolNames[dv::POOL], poolPaths[dv::POOL];
    juce::String wtNames[dv::WTPOOL], wtPaths[dv::WTPOOL];
    dv::WtPtr readWavetable(const juce::String& key);                       // "fac:<k>", "gen:<path>" or a file path
    void setWt(int slot, const juce::String& key, dv::WtPtr w, const juce::String& name);
    InstSpec insts[8];
    std::map<juce::String, std::weak_ptr<const dv::Sample>> sampleCache;   // undo / reload without hitting the disk again
    dv::SamplePtr readSample(const juce::String& path, juce::StringPairArray* meta = nullptr);
    void setPool(int slot, const juce::String& path, dv::SamplePtr s, const juce::String& name);
    int freeSlot() const;
    bool buildInstrument(int t, const InstSpec& spec);
    juce::AudioFormatManager formats;
    std::vector<dv::Engine::MidiEv> midiScratch;
    std::shared_ptr<bool> alive = std::make_shared<bool>(true);

    std::vector<juce::String> history; int historyPos = -1; juce::uint64 baseline = 0, pendingHash = 0; int steadyTicks = 0; bool userActivity = false;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(DigivertProcessor)
};
