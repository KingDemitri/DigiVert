#pragma once
#include <JuceHeader.h>
#include "Engine.h"
#include "HostParams.h"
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
    bool producesMidi() const override { return true; }    // Auto Sampler plays the instrument it samples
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
    void setParam(int t, int p, float v);                                 // also tells the host, so FL can automate it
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
    struct RegSpec { juce::String path; int root = 60; double st = 0, en = -1, ls = -1, le = -1; bool loop = false; float xf = 0; float lorand = -1, hirand = -1;
                     float gainDb = 0, tune = 0; };   // per-sample level (dB) and tune (semitones, decimals = cents)
    struct LayerSpec { int lo = 0, hi = 127, rr = 0; std::vector<RegSpec> regs; };
    struct ZoneSpec { int root = 60; std::vector<LayerSpec> layers; };
    struct InstSpec { juce::String name; bool subtracks = false; bool loopRel = false; std::vector<ZoneSpec> zones; bool empty() const { return zones.empty(); } };
    static void writeInstXml(juce::XmlElement& parent, int t, const InstSpec&);
    static InstSpec readInstXml(const juce::XmlElement& ie);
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
    void setSubParam(int t, int s, int p, float v);
    // ---- host automation (see HostParams.h). Track knobs have a fixed parameter each; a subtrack knob takes one of
    //      NUM_AUTO shared slots the first time it is turned (saved with the project).
    static constexpr int NUM_AUTO = 128;
    juce::AudioProcessorParameter* hostParam(int t, int sub, int p) const;   // sub = -1: the track's own knob; nullptr = none (yet)
    void beginEdit(int t, int sub, int p);                                   // around a drag, so the host sees one gesture
    void endEdit();
    void setSwing(float v); void beginSwing() { hold(swingParam); }
    int autoSlotOf(int t, int sub, int p) const;                             // -1 = none
    int freeAutoSlots() const;
    void releaseAutoSlot(int slot);
    std::atomic<int> playStep[dv::NUM_TRACKS];       // for the UI playhead (-1 = stopped)

    // ---- stage 5: banks of patterns (each = kit + sequence), chains, songs, mutes
    enum Mode { MODE_PATTERN, MODE_CHAIN, MODE_SONG };
    int activeSlot() const { return uiSlot; }
    int cuedSlot() const { return engine.cue.load(); }
    bool slotUsed(int s) const { const juce::ScopedLock l(stateLock); return s == uiSlot || (s >= 0 && s < dv::NUM_SLOTS && engine.slotOwn[s] != nullptr); }
    void selectPattern(int s);                       // cue (playing) or switch (stopped), using the TRANSITION mode; leaves chain/song mode
    void copyPattern(int s); void pastePattern(int s); void clearPattern(int s, bool wholeKit); bool hasClipboard() const { return clipboard != nullptr; }
    void memorizePattern(); void recallPattern(); void recallPage(int track, int page);   /* page = PG_TRIG..PG_SETUP */
    juce::String asEstimate() const;                 /* "about 2 min 10 s, 38 MB" */ bool hasMemo() const { return memo[uiSlot] != nullptr; }
    static juce::String patName(int s) { return juce::String::charToString((juce::juce_wchar)('A' + s / 16)) + juce::String(s % 16 + 1).paddedLeft('0', 2); }
    int mode() const { return uiMode; }
    void setMode(int m);
    std::vector<int> chain;                          // up to 64 patterns
    void setChain(const std::vector<int>& c) { { const juce::ScopedLock l(stateLock); chain = c; if (chain.size() > (size_t)dv::MAX_CHAIN) chain.resize(dv::MAX_CHAIN); } pushPlaylist(); }
    juce::CriticalSection& getStateLock() const { return stateLock; }   // the editor takes it while it resizes song rows
    struct SongData { std::vector<dv::SongRow> rows; bool loop = true; };
    SongData songs[dv::NUM_SONGS]; int curSong = 0;
    void songChanged() { pushPlaylist(); noteUserActivity(); }
    void songFromChain();
    int songRow() const { return engine.songRow.load(); }
    int rowSteps(const dv::SongRow& r) const;        // the row's length (its own, or the pattern's CHANGE)
    int muteMode = 0;                                // 0 GLOBAL, 1 PATTERN (what the M buttons change)
    void toggleMute(int t);
    bool isMuted(int t) const;
    void setTransition(int m) { engine.transMode.store(juce::jlimit(0, 3, m)); }
    // ---- presets (one track's sound: its knobs, machine, sample/instrument/wavetables, arpeggiator)
    static juce::File presetRoot();
    struct FactoryPreset { const char* cat; const char* name; };
    static const std::vector<FactoryPreset>& factoryPresets();
    void loadFactoryPreset(int track, int idx);
    bool savePreset(int track, const juce::File& f);
    bool loadPreset(int track, const juce::File& f);
    juce::String trackPresetName[8];
    // ---- Auto Sampler: plays notes to another instrument over MIDI out and records them back through the plugin's input
    struct AutoSampler { int ch = 1, lo = 36, hi = 84, every = 3, vels = 1; float lenSec = 2.0f, relSec = 1.0f, latMs = 0.0f; juce::String name = "Sampled";
                         bool normalize = true, autoLoop = false; };
    AutoSampler as;
    enum AsState { AS_IDLE, AS_TEST, AS_RUN, AS_DONE, AS_FAIL };
    std::atomic<int> asState{AS_IDLE}; std::atomic<float> asProgress{0};
    juce::String asStatus;
    bool asStart(bool test, int track);              // false = could not start (no input, too long)
    void asCancel();
    bool hasSamplerInput() const;
    // ---- after stage 5.1: instrument editor (Subtracks kits and Multi Player instruments)
    bool editInstrument(int track, const InstSpec& spec);               // rebuilds and stores (an empty kit is allowed)
    void newEmptyKit(int track);                                         // Subtracks with 8 empty subtracks
    bool specFromFile(const juce::File& f, InstSpec& out) const;         // .sfz, a folder or one audio file -> an instrument (not loaded)
    bool loadIntoSubtrack(int track, int sub, const juce::Array<juce::File>& files, bool asLayers);   // one SFZ/folder, or files as round robin / velocity layers
    dv::SamplePtr sampleFor(const juce::String& path);                   // cached sample for the editor's waveform and the loop finder
    static bool findLoop(const dv::Sample& s, double st, double en, double& ls, double& le, float& xfSec);   // auto loop: best-matching loop near the end
    static double nearestZero(const dv::Sample& s, double pos, int window);
    bool exportSfz(int track, const juce::File& f);
    // ---- Recorder (Tonverk / Digitakt II sampling): input L/R/stereo/mono sum, the mix, a track or a bus
    struct Recorder { int src = 0, lenSteps = 16, start = 1; float thrDb = -40.0f; bool normalize = false; juce::String name = "Rec"; };
    Recorder rec;
    enum RecState { RS_IDLE, RS_ARMED, RS_REC, RS_DONE };
    std::atomic<int> recState{RS_IDLE}; std::atomic<float> recMeter{-100.0f}, recProgress{0};
    static juce::String recSourceName(int src);
    bool recArm();                                    // allocate and wait for the start condition
    void recStop();                                   // stop early (keeps what was recorded)
    void recDiscard();
    int recLength() const { return (int)recLen; }
    const std::vector<float>& recData(int ch) const { return ch ? recR : recL; }
    bool recIsMono() const { return rec.src >= 1 && rec.src <= 3; }
    double recSampleRate() const { return getSampleRate() > 0 ? getSampleRate() : 48000.0; }
    enum RecDest { RD_TRACK, RD_SUBTRACK, RD_WAVETABLE, RD_POOL };
    bool recSave(int track, int dest, int sub, int trimA, int trimB);   // writes Documents/Digivert/Recordings/<name>.wav and loads it
    // ---- tracks: copy / paste / swap (Digitakt II OS 1.10 track swap)
    void copyTrack(int t); bool pasteTrack(int t); bool hasTrackClip() const { return trackClip != nullptr; }
    bool swapTracks(int a, int b);                    // sound, sequence, mutes and instrument, in every pattern
    juce::String lastAutoSamplerWarning;
    float uiScale = 1.0f;

    // undo / redo (Tailform pattern)
    void undo(); void redo(); bool canUndo() const { return historyPos > 0; } bool canRedo() const { return historyPos + 1 < (int)history.size(); }
    void noteUserActivity() { userActivity = true; }

    juce::AudioProcessorValueTreeState apvts;
private:
    dvhost::HostParam* trackParam[dv::NUM_TRACKS][dv::NUM_P] = {}; dvhost::HostParam* autoParam[NUM_AUTO] = {}; dvhost::HostParam* muteParam[dv::NUM_TRACKS] = {}; dvhost::HostParam* swingParam = nullptr;
    std::atomic<int> autoKey[NUM_AUTO];                                      // ((t * NUM_SUB + sub) << 9) | p, -1 = free
    std::atomic<float> hostSwing{-1.0f}, hostSwingUi{-1.0f};                 // from the host: for the audio thread and for uiPat
    juce::AudioProcessorParameter* held = nullptr;
    void addHostParams(); void hold(juce::AudioProcessorParameter*); void tellHost(juce::AudioProcessorParameter*); int claimAutoSlot(int t, int sub, int p);
    juce::String autoSlotString() const; void autoSlotsFrom(const juce::String&); void takeHostSwing();
    static BusesProperties makeBuses() {
        auto b = BusesProperties().withOutput("Main", juce::AudioChannelSet::stereo(), true)
                                  .withInput("Sampler In", juce::AudioChannelSet::stereo(), false);   // Auto Sampler input (off unless the host turns it on)
        for (int i = 2; i <= dv::NUM_OUTS; ++i) b = b.withOutput("Out " + juce::String(i), juce::AudioChannelSet::stereo(), false);
        return b;
    }
    void timerCallback() override;
    juce::String stateString();
    void applyStateString(const juce::String&, bool includeUi);
    juce::uint64 stateHash();
    void captureIfChanged(bool force);

    juce::SpinLock patLock; bool patDirty = true;
    // stage 5 internals
    int uiSlot = 0; std::atomic<int> uiSlotA{0}; bool activeDirty = true; int uiMode = MODE_PATTERN; int tick = 0;
    std::unique_ptr<dv::KitData> liveKit = std::make_unique<dv::KitData>(), tmpKit = std::make_unique<dv::KitData>();
    std::unique_ptr<dv::Pattern> tmpPat = std::make_unique<dv::Pattern>();
    std::shared_ptr<const dv::PatSlot> clipboard, memo[dv::NUM_SLOTS];
    dv::PlayList uiPlay; bool playDirty = true;
    void syncFromAudio();
    void readLiveKit(dv::KitData&) const; void writeLiveKit(const dv::KitData&);
    std::shared_ptr<const dv::PatSlot> makeSlot(const dv::KitData&, const dv::Pattern&) const;
    std::shared_ptr<const dv::PatSlot> liveSlot();
    void applySlotLive(const dv::PatSlot*, bool keepKitIfNull);
    void pushPlaylist();
    void writeKitPattern(juce::XmlElement& parent, const dv::KitData&, const dv::Pattern&) const;
    void readKitPattern(const juce::XmlElement& parent, dv::KitData&, dv::Pattern&) const;
    void defaultKit(dv::KitData&) const;
    juce::String presetXml(int track);
    bool applyPresetXml(int track, const juce::XmlElement&);
    // auto sampler (audio thread reads these while running)
    struct Take { int note, vel; juce::int64 start, on, total; };
    std::vector<Take> asTakes; std::vector<float> asRecL, asRecR; juce::int64 asPos = 0, asLen = 0; bool asTest = false; int asTrack = 0, asNextOn = 0, asNextOff = 0;
    juce::AudioBuffer<float> inScratch, tapScratch;
    std::vector<float> recL, recR; juce::int64 recLen = 0, recCapS = 0; bool recWasPlaying = false;
    struct TrackClip { float base[dv::NUM_P]; float sub[dv::NUM_SUB][dv::NUM_P]; dv::TrackSeq seq; dv::Step subs[dv::NUM_SUB][dv::MAX_STEPS]; dv::SliceSet slices; InstSpec inst; bool hasInst = false; juce::String preset; int kind = 0; };
    std::unique_ptr<TrackClip> trackClip;
    void asFinish();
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

    std::vector<juce::MemoryBlock> history; int historyPos = -1; juce::uint64 baseline = 0, pendingHash = 0; int steadyTicks = 0; bool userActivity = false;
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(DigivertProcessor)
};
