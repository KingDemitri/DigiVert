#include "PluginProcessor.h"
#include "PluginEditor.h"
#include "Kit.h"

using namespace dv;


static juce::AudioProcessorValueTreeState::ParameterLayout makeLayout() {
    juce::AudioProcessorValueTreeState::ParameterLayout l;
    l.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"master", 1}, "Master", 0.0f, 127.0f, 100.0f));
    l.add(std::make_unique<juce::AudioParameterChoice>(juce::ParameterID{"fill", 1}, "Fill", juce::StringArray{"Off", "On"}, 0));
    for (int t = 0; t < NUM_TRACKS; ++t)
        l.add(std::make_unique<juce::AudioParameterFloat>(juce::ParameterID{"lev" + juce::String(t + 1), 1}, "Level " + juce::String(t + 1), 0.0f, 127.0f, 100.0f));
    return l;
}

DigivertProcessor::DigivertProcessor()
    : AudioProcessor(makeBuses()), apvts(*this, nullptr, "PARAMS", makeLayout()) {
    formats.registerBasicFormats();
    for (auto& p : playStep) p.store(-1);
    starterPattern(uiPat);
    for (int t = 0; t < 8; ++t) useKitSample(t);
    midiScratch.resize(1024);
    startTimer(100);
}

DigivertProcessor::~DigivertProcessor() { *alive = false; stopTimer(); }

bool DigivertProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const {
    if (layouts.getMainOutputChannelSet() != juce::AudioChannelSet::stereo()) return false;
    for (int i = 1; i < layouts.outputBuses.size(); ++i) {
        const auto& s = layouts.outputBuses.getReference(i);
        if (!s.isDisabled() && s != juce::AudioChannelSet::stereo()) return false;
    }
    return layouts.inputBuses.isEmpty();
}

void DigivertProcessor::prepareToPlay(double sampleRate, int samplesPerBlock) {
    engine.prepare((float)sampleRate, std::max(samplesPerBlock, 32));
    // kit samples are generated at the current rate
    for (int t = 0; t < 8; ++t) { const juce::ScopedLock l(stateLock); if (samplePaths[t].startsWith("kit:")) engine.setTrackSample(t, makeKitSample(t, sampleRate)); }
}

void DigivertProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) {
    juce::ScopedNoDenormals nd;
    {   const juce::SpinLock::ScopedTryLockType l(patLock);
        if (l.isLocked() && patDirty) { std::memcpy((void*)&engine.pat, (const void*)&uiPat, sizeof(Pattern)); patDirty = false; } }
    // host level params -> engine
    for (int t = 0; t < NUM_TRACKS; ++t) engine.base[t][LEVEL].store(apvts.getRawParameterValue("lev" + juce::String(t + 1))->load());
    engine.fill.store(apvts.getRawParameterValue("fill")->load() > 0.5f);

    Engine::HostInfo hi;
    if (auto* ph = getPlayHead()) if (auto pos = ph->getPosition()) {
        hi.playing = pos->getIsPlaying();
        if (auto b = pos->getBpm()) hi.bpm = *b;
        if (auto q = pos->getPpqPosition()) hi.ppq = *q;
    }
    int nm = 0;
    for (const auto m : midi) {
        if (nm >= (int)midiScratch.size()) break;
        const auto msg = m.getMessage();
        if (msg.isNoteOn()) midiScratch[(size_t)nm++] = {m.samplePosition, 1, msg.getChannel(), msg.getNoteNumber(), msg.getFloatVelocity()};
        else if (msg.isNoteOff()) midiScratch[(size_t)nm++] = {m.samplePosition, 0, msg.getChannel(), msg.getNoteNumber(), 0.0f};
        else if (msg.isAllNotesOff() || msg.isAllSoundOff()) engine.allOff();
    }
    const int n = buffer.getNumSamples();
    float* outs[2 * NUM_OUTS] = {};
    int pairs = 0;
    for (int b = 0; b < getBusCount(false) && b < NUM_OUTS; ++b) {
        auto bus = getBusBuffer(buffer, false, b);
        if (bus.getNumChannels() < 2) break;
        outs[b * 2] = bus.getWritePointer(0); outs[b * 2 + 1] = bus.getWritePointer(1); pairs = b + 1;
    }
    for (int off = 0; off < n; off += engine.maxBlock) {
        const int len = std::min(engine.maxBlock, n - off);
        float* o[2 * NUM_OUTS]; for (int i = 0; i < 2 * pairs; ++i) o[i] = outs[i] ? outs[i] + off : nullptr;
        // shift midi offsets for this sub-block
        int a = 0, cnt = 0; while (a < nm && midiScratch[(size_t)a].off < off) ++a;
        while (a + cnt < nm && midiScratch[(size_t)(a + cnt)].off < off + len) ++cnt;
        for (int i = 0; i < cnt; ++i) midiScratch[(size_t)(a + i)].off -= off;
        Engine::HostInfo h2 = hi; h2.ppq += off * (hi.bpm / 60.0) / engine.sr;
        engine.process(o, pairs, len, h2, midiScratch.data() + a, cnt);
        for (int i = 0; i < cnt; ++i) midiScratch[(size_t)(a + i)].off += off;
    }
    const float master = levelGain(apvts.getRawParameterValue("master")->load());
    for (int c = 0; c < std::min(2, buffer.getNumChannels()); ++c) buffer.applyGain(c, 0, n, master);
    for (int t = 0; t < NUM_TRACKS; ++t) {
        const auto& ts = engine.pat.t[t];
        playStep[t].store(hi.playing ? (int)((long long)std::floor(hi.ppq * 4.0 * kSpeeds[ts.speed]) % std::max<int>(1, ts.length)) : -1);
    }
}

// ---------------- samples ----------------
bool DigivertProcessor::loadSample(int track, const juce::File& f) {
    std::unique_ptr<juce::AudioFormatReader> r(formats.createReaderFor(f));
    if (!r || r->lengthInSamples < 8) return false;
    const int len = (int)std::min<juce::int64>(r->lengthInSamples, (juce::int64)(r->sampleRate * 60 * 45));
    juce::AudioBuffer<float> b((int)std::min<unsigned>(2, r->numChannels), len);
    r->read(&b, 0, len, 0, true, true);
    auto s = std::make_shared<Sample>(); s->sr = r->sampleRate;
    s->L.assign(b.getReadPointer(0), b.getReadPointer(0) + len);
    if (b.getNumChannels() > 1) s->R.assign(b.getReadPointer(1), b.getReadPointer(1) + len);
    { const juce::ScopedLock l(stateLock); graveyard.push_back(std::atomic_load(&engine.sample[track])); samplePaths[track] = f.getFullPathName(); sampleNames[track] = f.getFileNameWithoutExtension(); }
    engine.setTrackSample(track, s);
    return true;
}

void DigivertProcessor::useKitSample(int t) {
    { const juce::ScopedLock l(stateLock); graveyard.push_back(std::atomic_load(&engine.sample[t])); samplePaths[t] = "kit:" + juce::String(t); sampleNames[t] = kKitNames[t]; }
    engine.setTrackSample(t, makeKitSample(t, engine.sr));
}

// ---------------- state ----------------
static juce::String encodeTrack(const TrackSeq& ts) {
    juce::String s;
    for (int i = 0; i < MAX_STEPS; ++i) {
        const Step& st = ts.steps[i]; if (st.empty()) continue;
        s << i << ',' << (int)st.kind; for (auto n : st.notes) s << ',' << (int)n;
        s << ',' << (int)st.vel << ',' << (int)st.len << ',' << (int)st.prob << ',' << (int)st.cond << ',' << (int)st.micro
          << ',' << (int)st.rtrg << ',' << (int)st.rtim << ',' << (int)st.rvel;
        for (int k = 0; k < st.nLocks; ++k) s << ',' << kParams[st.lockId[k]].id << '=' << st.lockVal[k];
        s << '|';
    }
    return s;
}
static int paramIndex(const juce::String& id) { for (int p = 0; p < NUM_P; ++p) if (id == kParams[p].id) return p; return -1; }
static void decodeTrack(TrackSeq& ts, const juce::String& s) {
    for (auto& st : ts.steps) st = Step();
    for (auto& item : juce::StringArray::fromTokens(s, "|", "")) {
        auto f = juce::StringArray::fromTokens(item, ",", ""); if (f.size() < 14) continue;
        const int i = f[0].getIntValue(); if (i < 0 || i >= MAX_STEPS) continue;
        Step& st = ts.steps[i]; st.kind = (uint8_t)f[1].getIntValue();
        for (int k = 0; k < 4; ++k) st.notes[k] = (uint8_t)f[2 + k].getIntValue();
        st.vel = (uint8_t)f[6].getIntValue(); st.len = (uint8_t)f[7].getIntValue(); st.prob = (uint8_t)f[8].getIntValue();
        st.cond = (uint8_t)f[9].getIntValue(); st.micro = (int8_t)f[10].getIntValue(); st.rtrg = (uint8_t)f[11].getIntValue();
        st.rtim = (uint8_t)juce::jlimit(0, 16, f[12].getIntValue()); st.rvel = (uint8_t)f[13].getIntValue();
        for (int k = 14; k < f.size(); ++k) { const int p = paramIndex(f[k].upToFirstOccurrenceOf("=", false, false)); if (p >= 0) st.setLock(p, f[k].fromFirstOccurrenceOf("=", false, false).getFloatValue()); }
    }
}

juce::String DigivertProcessor::stateString() {
    juce::XmlElement x("DIGIVERT"); x.setAttribute("version", 1);
    auto* ps = x.createNewChildElement("PARAMS");
    for (int t = 0; t < NUM_TRACKS; ++t) {
        juce::String s;
        for (int p = 0; p < NUM_P; ++p) { if (p == LEVEL) continue; const float v = engine.base[t][p].load(); if (std::fabs(v - Engine::defVal(t, p)) > 1e-6f) s << kParams[p].id << '=' << v << ';'; }
        ps->setAttribute("t" + juce::String(t), s);
    }
    auto* pt = x.createNewChildElement("PATTERN");
    { const juce::SpinLock::ScopedLockType l(patLock);
      pt->setAttribute("swing", uiPat.swing);
      for (int t = 0; t < NUM_TRACKS; ++t) { auto* e = pt->createNewChildElement("T"); e->setAttribute("len", uiPat.t[t].length); e->setAttribute("spd", uiPat.t[t].speed); e->setAttribute("steps", encodeTrack(uiPat.t[t])); } }
    auto* sm = x.createNewChildElement("SAMPLES");
    { const juce::ScopedLock l(stateLock); for (int t = 0; t < 8; ++t) sm->setAttribute("s" + juce::String(t), samplePaths[t]); }
    return x.toString(juce::XmlElement::TextFormat().singleLine());
}

void DigivertProcessor::applyStateString(const juce::String& str, bool includeUi) {
    auto x = juce::parseXML(str); if (!x || !x->hasTagName("DIGIVERT")) return;
    (void)includeUi;
    if (auto* ps = x->getChildByName("PARAMS"))
        for (int t = 0; t < NUM_TRACKS; ++t) {
            for (int p = 0; p < NUM_P; ++p) if (p != LEVEL) engine.base[t][p].store(Engine::defVal(t, p));
            for (auto& kv : juce::StringArray::fromTokens(ps->getStringAttribute("t" + juce::String(t)), ";", "")) {
                const int p = paramIndex(kv.upToFirstOccurrenceOf("=", false, false)); if (p >= 0 && p != LEVEL) engine.base[t][p].store(kv.fromFirstOccurrenceOf("=", false, false).getFloatValue());
            }
        }
    if (auto* pt = x->getChildByName("PATTERN")) {
        const juce::SpinLock::ScopedLockType l(patLock);
        uiPat.swing = (float)pt->getDoubleAttribute("swing", 50);
        int t = 0;
        for (auto* e : pt->getChildIterator()) { if (t >= NUM_TRACKS) break;
            uiPat.t[t].length = (uint16_t)juce::jlimit(1, MAX_STEPS, e->getIntAttribute("len", 16)); uiPat.t[t].speed = (uint8_t)juce::jlimit(0, 6, e->getIntAttribute("spd", 4));
            decodeTrack(uiPat.t[t], e->getStringAttribute("steps")); ++t; }
        patDirty = true;
    }
    if (auto* sm = x->getChildByName("SAMPLES"))
        for (int t = 0; t < 8; ++t) {
            const auto path = sm->getStringAttribute("s" + juce::String(t));
            { const juce::ScopedLock l(stateLock); if (path == samplePaths[t]) continue; }
            if (path.startsWith("kit:") || path.isEmpty()) useKitSample(t);
            else if (!loadSample(t, juce::File(path))) { const juce::ScopedLock l(stateLock); samplePaths[t] = path; sampleNames[t] = "MISSING: " + juce::File(path).getFileName(); }
        }
}

void DigivertProcessor::getStateInformation(juce::MemoryBlock& dest) {
    const juce::ScopedLock l(stateLock);
    juce::ValueTree root("DIGIVERT_STATE");
    root.setProperty("engine", stateString(), nullptr);
    root.setProperty("scale", uiScale, nullptr);
    root.appendChild(apvts.copyState(), nullptr);
    juce::MemoryOutputStream mo(dest, false); root.writeToStream(mo);
}

void DigivertProcessor::setStateInformation(const void* data, int size) {
    const juce::ScopedLock l(stateLock);
    auto root = juce::ValueTree::readFromData(data, (size_t)size);
    if (!root.isValid() || !root.hasType("DIGIVERT_STATE")) return;
    uiScale = (float)(double)root.getProperty("scale", 1.0);
    auto p = root.getChildWithName(apvts.state.getType()); if (p.isValid()) apvts.replaceState(p);
    applyStateString(root["engine"].toString(), true);
    history.clear(); historyPos = -1; baseline = 0;
}

// ---------------- undo / redo ----------------
juce::uint64 DigivertProcessor::stateHash() {
    juce::uint64 h = 1469598103934665603ull;
    auto mix = [&](const void* d, size_t n) { auto* b = (const unsigned char*)d; for (size_t i = 0; i < n; ++i) { h ^= b[i]; h *= 1099511628211ull; } };
    for (int t = 0; t < NUM_TRACKS; ++t) for (int p = 0; p < NUM_P; ++p) { if (p == LEVEL) continue; const float v = engine.base[t][p].load(); mix(&v, sizeof v); }
    { const juce::SpinLock::ScopedLockType l(patLock); mix(&uiPat, sizeof(Pattern)); }
    { const juce::ScopedLock l(stateLock); for (auto& s : samplePaths) mix(s.toRawUTF8(), s.getNumBytesAsUTF8()); }
    return h;
}

void DigivertProcessor::captureIfChanged(bool force) {
    const juce::ScopedTryLock l(stateLock); if (!l.isLocked()) return;
    const auto h = stateHash();
    if (historyPos < 0) { history.assign(1, stateString()); historyPos = 0; baseline = h; return; }
    if (h == baseline) { steadyTicks = 0; return; }
    if (h != pendingHash) { pendingHash = h; steadyTicks = 0; if (!force) return; }
    if (!force && (++steadyTicks < 2 || juce::ModifierKeys::currentModifiers.isAnyMouseButtonDown())) return;
    if (!userActivity && !force) { history[(size_t)historyPos] = stateString(); baseline = h; return; }   // host automation: update the current step only
    history.resize((size_t)historyPos + 1); history.push_back(stateString());
    if (history.size() > 500) history.erase(history.begin());
    historyPos = (int)history.size() - 1; baseline = h; userActivity = false; steadyTicks = 0;
}

void DigivertProcessor::undo() { captureIfChanged(true); if (historyPos <= 0) return; --historyPos; applyStateString(history[(size_t)historyPos], false); baseline = stateHash(); }
void DigivertProcessor::redo() { captureIfChanged(true); if (historyPos + 1 >= (int)history.size()) return; ++historyPos; applyStateString(history[(size_t)historyPos], false); baseline = stateHash(); }

void DigivertProcessor::timerCallback() {
    captureIfChanged(false);
    { const juce::ScopedTryLock l(stateLock); if (l.isLocked() && graveyard.size() > 16) graveyard.erase(graveyard.begin(), graveyard.begin() + 8); }
}

juce::AudioProcessorEditor* DigivertProcessor::createEditor() { return new DigivertEditor(*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new DigivertProcessor(); }
