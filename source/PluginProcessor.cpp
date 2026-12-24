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
    addHostParams();
    formats.registerBasicFormats();
    for (auto& p : playStep) p.store(-1);
    starterPattern(uiPat);
    for (int t = 0; t < 8; ++t) useKitSample(t);
    for (int k = 0; k < NUM_FACTORY_WT; ++k) setWt(k + 1, "fac:" + juce::String(k), factoryWavetable(k), kFactoryWtNames[k]);
    midiScratch.resize(1024);
    engine.setSlot(0, liveSlot());
    startTimer(50);
}

DigivertProcessor::~DigivertProcessor() { *alive = false; stopTimer(); }

// ---------------- host automation ----------------
void DigivertProcessor::addHostParams() {
    using dvhost::HostParam;
    for (auto& k : autoKey) k.store(-1);
    for (int t = 0; t < NUM_TRACKS; ++t) for (int p = 0; p < NUM_P; ++p) {
        if (!dvhost::onTrack(t, p)) continue;
        const auto& d = kParams[p];
        auto* h = new HostParam("t" + juce::String(t + 1) + "_" + d.id, dvhost::trackName(t) + " " + dvhost::knobName(p), dvhost::toNorm(p, Engine::defVal(t, p)), d.discrete ? (int)(d.hi - d.lo) + 1 : 0);
        auto* v = &engine.base[t][p];
        h->read = [v, p] { return dvhost::toNorm(p, v->load(std::memory_order_relaxed)); };
        h->write = [v, p](float n) { v->store(dvhost::fromNorm(p, n), std::memory_order_relaxed); };
        h->text = [p](float n) { return dvhost::valueText(p, dvhost::fromNorm(p, n)); }; h->parse = [p](const juce::String& s) { return dvhost::parseText(p, s); };
        trackParam[t][p] = h; addParameter(h);
    }
    for (int t = 0; t < NUM_TRACKS; ++t) {
        auto* h = new HostParam("mute" + juce::String(t + 1), dvhost::trackName(t) + " MUTE", 0.0f, 2); const int bit = 1 << t;
        h->read = [this, bit] { return (engine.globalMute.load() & bit) ? 1.0f : 0.0f; };
        h->write = [this, bit](float n) { if (n >= 0.5f) engine.globalMute.fetch_or(bit); else engine.globalMute.fetch_and(~bit); };
        h->text = [](float n) { return juce::String(n >= 0.5f ? "MUTED" : "ON"); }; h->parse = [](const juce::String& s) { return s.equalsIgnoreCase("MUTED") || s.getFloatValue() >= 0.5f ? 1.0f : 0.0f; };
        muteParam[t] = h; addParameter(h);
    }
    swingParam = new HostParam("swing", "SWING", 0.0f, 31);
    swingParam->read = [this] { const float w = hostSwingUi.load(); return juce::jlimit(0.0f, 1.0f, ((w >= 0 ? w : uiPat.swing) - 50.0f) / 30.0f); };
    swingParam->write = [this](float n) { const float v = 50.0f + std::round(n * 30.0f); hostSwing.store(v); hostSwingUi.store(v); };
    swingParam->text = [](float n) { return juce::String(50 + (int)std::lround(n * 30.0f)) + "%"; }; swingParam->parse = [](const juce::String& s) { return juce::jlimit(0.0f, 1.0f, (s.getFloatValue() - 50.0f) / 30.0f); };
    addParameter(swingParam);
    for (int i = 0; i < NUM_AUTO; ++i) {
        auto* h = new HostParam("sub" + juce::String(i + 1), "SUBTRACK SLOT " + juce::String(i + 1), 0.0f, 0); auto* key = &autoKey[i];
        auto cell = [this](int k) { return &engine.subBase[(k >> 9) / NUM_SUB][(k >> 9) % NUM_SUB][k & 511]; };
        h->read = [key, cell] { const int k = key->load(); return k < 0 ? 0.0f : dvhost::toNorm(k & 511, cell(k)->load(std::memory_order_relaxed)); };
        h->write = [key, cell](float n) { const int k = key->load(); if (k >= 0) cell(k)->store(dvhost::fromNorm(k & 511, n), std::memory_order_relaxed); };
        h->text = [key](float n) { const int k = key->load(); return k < 0 ? juce::String("(free)") : dvhost::valueText(k & 511, dvhost::fromNorm(k & 511, n)); };
        h->parse = [key](const juce::String& s) { const int k = key->load(); return k < 0 ? 0.0f : dvhost::parseText(k & 511, s); };
        h->liveName = [key, i] { const int k = key->load(); return k < 0 ? "SUBTRACK SLOT " + juce::String(i + 1) : dvhost::trackName((k >> 9) / NUM_SUB) + " SUB " + juce::String((k >> 9) % NUM_SUB + 1) + " " + dvhost::knobName(k & 511); };
        autoParam[i] = h; addParameter(h);
    }
}

void DigivertProcessor::hold(juce::AudioProcessorParameter* p) { endEdit(); held = p; if (held) held->beginChangeGesture(); }
void DigivertProcessor::endEdit() { if (auto* p = std::exchange(held, nullptr)) p->endChangeGesture(); }
void DigivertProcessor::tellHost(juce::AudioProcessorParameter* p) {
    if (!p || !juce::MessageManager::existsAndIsCurrentThread()) return;
    if (p != held) p->beginChangeGesture();
    p->sendValueChangedMessageToListeners(p->getValue());
    if (p != held) p->endChangeGesture();
}
int DigivertProcessor::autoSlotOf(int t, int sub, int p) const { const int want = ((t * NUM_SUB + sub) << 9) | p; for (int i = 0; i < NUM_AUTO; ++i) if (autoKey[i].load() == want) return i; return -1; }
int DigivertProcessor::freeAutoSlots() const { int n = 0; for (auto& k : autoKey) n += k.load() < 0; return n; }
int DigivertProcessor::claimAutoSlot(int t, int sub, int p) {
    if (t < 0 || t >= 8 || sub < 0 || sub >= NUM_SUB) return -1;
    const int have = autoSlotOf(t, sub, p); if (have >= 0) return have;
    for (int i = 0; i < NUM_AUTO; ++i) if (autoKey[i].load() < 0) { autoKey[i].store(((t * NUM_SUB + sub) << 9) | p); updateHostDisplay(ChangeDetails().withParameterInfoChanged(true)); return i; }
    return -1;   // all taken: the knob still works, the host just can't see it
}
void DigivertProcessor::releaseAutoSlot(int i) {
    if (i < 0 || i >= NUM_AUTO) return;
    if (held == autoParam[i]) endEdit();
    autoKey[i].store(-1); updateHostDisplay(ChangeDetails().withParameterInfoChanged(true)); }
juce::AudioProcessorParameter* DigivertProcessor::hostParam(int t, int sub, int p) const {
    if (t < 0 || t >= NUM_TRACKS || p < 0 || p >= NUM_P) return nullptr;
    if (sub >= 0) { const int i = autoSlotOf(t, sub, p); return i < 0 ? nullptr : autoParam[i]; }
    if (p == LEVEL) return apvts.getParameter("lev" + juce::String(t + 1));
    return trackParam[t][p];
}
void DigivertProcessor::beginEdit(int t, int sub, int p) { if (sub >= 0) claimAutoSlot(t, sub, p); hold(hostParam(t, sub, p)); }
void DigivertProcessor::setParam(int t, int p, float v) {
    v = juce::jlimit(kParams[p].lo, kParams[p].hi, v);
    const float before = engine.base[t][p].exchange(v);
    if (p == LEVEL) {   // the level lives in the host parameter; the audio thread copies it to the engine every block
        if (auto* lp = apvts.getParameter("lev" + juce::String(t + 1))) { const bool own = lp != held; if (own) lp->beginChangeGesture(); lp->setValueNotifyingHost(lp->convertTo0to1(v)); if (own) lp->endChangeGesture(); }
        return; }
    if (std::fabs(before - v) > 1e-6f) tellHost(trackParam[t][p]);
}
void DigivertProcessor::setSubParam(int t, int s, int p, float v) {
    v = juce::jlimit(kParams[p].lo, kParams[p].hi, v);
    if (std::fabs(engine.subBase[t][s][p].exchange(v) - v) <= 1e-6f) return;
    const int i = juce::MessageManager::existsAndIsCurrentThread() ? claimAutoSlot(t, s, p) : -1;
    if (i >= 0) tellHost(autoParam[i]);
}
void DigivertProcessor::setSwing(float v) { hostSwing.store(-1.0f); hostSwingUi.store(-1.0f); uiPat.swing = juce::jlimit(50.0f, 80.0f, v); patternChanged(); tellHost(swingParam); }
void DigivertProcessor::takeHostSwing() { const float v = hostSwingUi.exchange(-1.0f); if (v < 0) return; const juce::SpinLock::ScopedLockType l(patLock); uiPat.swing = v; activeDirty = true; }
juce::String DigivertProcessor::autoSlotString() const { juce::StringArray a; for (int i = 0; i < NUM_AUTO; ++i) { const int k = autoKey[i].load(); if (k >= 0) a.add(juce::String(i) + ":" + juce::String((k >> 9) / NUM_SUB) + ":" + juce::String((k >> 9) % NUM_SUB) + ":" + kParams[k & 511].id); } return a.joinIntoString(","); }
void DigivertProcessor::autoSlotsFrom(const juce::String& s) {
    int want[NUM_AUTO]; std::fill(want, want + NUM_AUTO, -1);
    for (auto& e : juce::StringArray::fromTokens(s, ",", "")) { const auto f = juce::StringArray::fromTokens(e, ":", ""); if (f.size() != 4) continue;
        const int i = f[0].getIntValue(), t = f[1].getIntValue(), sb = f[2].getIntValue(); int p = -1; for (int k = 0; k < NUM_P; ++k) if (f[3] == kParams[k].id) p = k;
        if (i >= 0 && i < NUM_AUTO && t >= 0 && t < 8 && sb >= 0 && sb < NUM_SUB && p >= 0) want[i] = ((t * NUM_SUB + sb) << 9) | p; }
    bool diff = false; for (int i = 0; i < NUM_AUTO; ++i) diff |= autoKey[i].exchange(want[i]) != want[i];
    if (diff) { auto tell = [this, a = alive] { if (*a) updateHostDisplay(ChangeDetails().withParameterInfoChanged(true)); };
        if (juce::MessageManager::existsAndIsCurrentThread()) tell(); else juce::MessageManager::callAsync(tell); }
}

bool DigivertProcessor::isBusesLayoutSupported(const BusesLayout& layouts) const {
    if (layouts.getMainOutputChannelSet() != juce::AudioChannelSet::stereo()) return false;
    for (int i = 1; i < layouts.outputBuses.size(); ++i) {
        const auto& s = layouts.outputBuses.getReference(i);
        if (!s.isDisabled() && s != juce::AudioChannelSet::stereo()) return false;
    }
    for (const auto& in : layouts.inputBuses) if (!in.isDisabled() && in != juce::AudioChannelSet::stereo()) return false;
    return true;
}

void DigivertProcessor::prepareToPlay(double sampleRate, int samplesPerBlock) {
    engine.prepare((float)sampleRate, std::max(samplesPerBlock, 32));
    inScratch.setSize(2, std::max(samplesPerBlock, 32) * 2); tapScratch.setSize(2, std::max(samplesPerBlock, 32) * 2);
    // kit samples are generated at the current rate
    const juce::ScopedLock l(stateLock);
    for (int k = 1; k < POOL; ++k) if (poolPaths[k].startsWith("kit:")) engine.setPoolSample(k, makeKitSample(poolPaths[k].substring(4).getIntValue(), sampleRate));
}

void DigivertProcessor::processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi) {
    juce::ScopedNoDenormals nd;
    {   const juce::SpinLock::ScopedTryLockType l(patLock);
        if (l.isLocked()) {
            const int fs = engine.forceSlot.load(); const int audioSlot = fs >= 0 ? fs : engine.curSlot;
            if (patDirty && uiSlotA.load() == audioSlot) { std::memcpy((void*)&engine.pat, (const void*)&uiPat, sizeof(Pattern)); patDirty = false; }
            if (const float sw = hostSwing.exchange(-1.0f); sw >= 0) engine.pat.swing = sw;
            if (playDirty) { engine.playList = uiPlay; playDirty = false; }
        } }
    // Auto Sampler input: the input bus shares channels with the outputs, so copy it before rendering
    const int nIn = buffer.getNumSamples();
    bool haveIn = false;
    if (getBusCount(true) > 0 && getBus(true, 0)->isEnabled() && inScratch.getNumSamples() >= nIn) {
        auto ib = getBusBuffer(buffer, true, 0);
        if (ib.getNumChannels() >= 1) { haveIn = true; for (int c = 0; c < 2; ++c) inScratch.copyFrom(c, 0, ib, std::min(c, ib.getNumChannels() - 1), 0, nIn); }
    }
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
        else if (msg.isPitchWheel()) midiScratch[(size_t)nm++] = {m.samplePosition, 2, msg.getChannel(), 0, (float)(msg.getPitchWheelValue() - 8192) / 8192.0f};
        else if (msg.isChannelPressure()) midiScratch[(size_t)nm++] = {m.samplePosition, 4, msg.getChannel(), 0, (float)msg.getChannelPressureValue() / 127.0f};
        else if (msg.isController() && (msg.getControllerNumber() == 1 || msg.getControllerNumber() == 2))
            midiScratch[(size_t)nm++] = {m.samplePosition, 3, msg.getChannel(), msg.getControllerNumber(), (float)msg.getControllerValue() / 127.0f};
        else if (msg.isAllNotesOff() || msg.isAllSoundOff()) engine.allOff();
        else if (msg.isProgramChange()) { engine.seqMode.store(0); engine.cue.store(juce::jlimit(0, NUM_SLOTS - 1, msg.getProgramChangeNumber())); }   // PC 0-127 = A01-H16 (Tonverk)
    }
    midi.clear();   // our MIDI out carries only the Auto Sampler's notes
    // Recorder: internal sources come from an engine tap (track or bus output after its effects, or the mix)
    {   const int rs = recState.load();
        const bool tapOn = (rs == RS_ARMED || rs == RS_REC) && rec.src >= 4 && tapScratch.getNumSamples() >= buffer.getNumSamples();
        engine.recTap = !tapOn ? -1 : rec.src == 4 ? 15 : rec.src <= 12 ? rec.src - 5 : 8 + (rec.src - 13);
        engine.recDst[0] = tapScratch.getWritePointer(0); engine.recDst[1] = tapScratch.getWritePointer(1);
        engine.recWrite = 0; engine.recCap = tapOn ? buffer.getNumSamples() : 0;
        if (tapOn) tapScratch.clear(); }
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
        engine.run(o, pairs, len, h2, midiScratch.data() + a, cnt);
        for (int i = 0; i < cnt; ++i) midiScratch[(size_t)(a + i)].off += off;
    }
    const float master = levelGain(apvts.getRawParameterValue("master")->load());
    for (int c = 0; c < std::min(2, buffer.getNumChannels()); ++c) buffer.applyGain(c, 0, n, master);
    const double mEnd = hi.ppq * 4.0;
    for (int t = 0; t < NUM_TRACKS; ++t) {
        const auto& ts = engine.pat.t[t];
        const double k = (mEnd - engine.seqBase) * kSpeeds[ts.speed];
        playStep[t].store(hi.playing && !engine.seqSilent && k >= 0 ? (int)((long long)std::floor(k) % std::max<int>(1, ts.length)) : -1);
    }
    // ---- Recorder
    {   const int rs = recState.load();
        if (rs == RS_ARMED || rs == RS_REC) {
            const bool internal = rec.src >= 4;
            auto smp = [&](int i, float& l, float& r) {
                if (internal) { l = tapScratch.getSample(0, i); r = tapScratch.getSample(1, i); return; }
                const float a = haveIn ? inScratch.getSample(0, i) : 0.0f, b = haveIn ? inScratch.getSample(1, i) : 0.0f;
                switch (rec.src) { case 1: l = r = a; break; case 2: l = r = b; break; case 3: l = r = 0.5f * (a + b); break; default: l = a; r = b; } };
            float pk = 0; for (int i = 0; i < nIn; ++i) { float l, r; smp(i, l, r); pk = std::max(pk, std::max(std::fabs(l), std::fabs(r))); }
            recMeter.store(pk > 1e-6f ? 20.0f * std::log10(pk) : -120.0f);   // the meter and the trigger use the same samples
            int from = -1;
            if (rs == RS_REC) from = 0;
            else if (rec.start == 1) { const float thr = std::pow(10.0f, rec.thrDb / 20.0f); for (int i = 0; i < nIn && from < 0; ++i) { float l, r; smp(i, l, r); if (std::max(std::fabs(l), std::fabs(r)) >= thr) from = i; } }
            else if (rec.start == 2 && hi.playing && !recWasPlaying) from = 0;
            if (from >= 0) {
                if (rs == RS_ARMED) recState.store(RS_REC);
                for (int i = from; i < nIn && recLen < recCapS; ++i) { float l, r; smp(i, l, r); recL[(size_t)recLen] = l; recR[(size_t)recLen] = r; ++recLen; }
                recProgress.store(recCapS > 0 ? (float)recLen / (float)recCapS : 1.0f);
                if (recLen >= recCapS) recState.store(RS_DONE);
            }
        } else recMeter.store(-120.0f);
        recWasPlaying = hi.playing; }
    // ---- Auto Sampler: send its notes, record what comes back
    const int st = asState.load();
    if (st == AS_TEST || st == AS_RUN) {
        const int ch = juce::jlimit(1, 16, as.ch);
        for (int i = 0; i < nIn; ++i) {
            const juce::int64 p = asPos + i;
            while (asNextOn < (int)asTakes.size() && asTakes[(size_t)asNextOn].start == p) { const auto& tk = asTakes[(size_t)asNextOn++]; midi.addEvent(juce::MidiMessage::noteOn(ch, tk.note, (juce::uint8)tk.vel), i); }
            while (asNextOff < (int)asTakes.size() && asTakes[(size_t)asNextOff].start + asTakes[(size_t)asNextOff].on == p) { const auto& tk = asTakes[(size_t)asNextOff++]; midi.addEvent(juce::MidiMessage::noteOff(ch, tk.note), i); }
            if (p < asLen) { asRecL[(size_t)p] = haveIn ? inScratch.getSample(0, i) : 0.0f; asRecR[(size_t)p] = haveIn ? inScratch.getSample(1, i) : 0.0f; }
        }
        asPos += nIn; asProgress.store(asLen > 0 ? (float)std::min<juce::int64>(asPos, asLen) / (float)asLen : 1.0f);
        if (asPos >= asLen) { for (int nn = 0; nn < 128; ++nn) midi.addEvent(juce::MidiMessage::noteOff(ch, nn), std::max(0, nIn - 1)); asState.store(AS_DONE); }
    }
}

// ---------------- samples ----------------
SamplePtr DigivertProcessor::readSample(const juce::String& path, juce::StringPairArray* meta) {
    const juce::ScopedLock l(stateLock);   // the cache is shared with host threads (setStateInformation)
    if (!meta) { auto it = sampleCache.find(path); if (it != sampleCache.end()) if (auto sp = it->second.lock()) return sp; }
    const juce::File f(path);
    std::unique_ptr<juce::AudioFormatReader> r(formats.createReaderFor(f));
    if (!r || r->lengthInSamples < 8) return nullptr;
    if (meta) *meta = r->metadataValues;
    const int len = (int)std::min<juce::int64>(r->lengthInSamples, (juce::int64)(r->sampleRate * 60 * 20));
    juce::AudioBuffer<float> b((int)std::min<unsigned>(2, r->numChannels), len);
    r->read(&b, 0, len, 0, true, true);
    auto s = std::make_shared<Sample>(); s->sr = r->sampleRate;
    s->L.assign(b.getReadPointer(0), b.getReadPointer(0) + len);
    if (b.getNumChannels() > 1) s->R.assign(b.getReadPointer(1), b.getReadPointer(1) + len);
    analyseSample(*s);
    SamplePtr sp = s; sampleCache[path] = sp;
    if (sampleCache.size() > 4096) for (auto it = sampleCache.begin(); it != sampleCache.end();) it = it->second.expired() ? sampleCache.erase(it) : std::next(it);
    return sp;
}

void DigivertProcessor::setPool(int slot, const juce::String& path, SamplePtr s, const juce::String& name) {
    if (slot <= 0 || slot >= POOL) return;
    poolPaths[slot] = path; poolNames[slot] = name;
    engine.setPoolSample(slot, std::move(s));
}

int DigivertProcessor::freeSlot() const { for (int k = 9; k < POOL; ++k) if (poolPaths[k].isEmpty()) return k; return 0; }

int DigivertProcessor::loadSample(int track, const juce::File& f, int lockStep) {
    if (track < 0 || track >= 8) return 0;
    auto s = readSample(f.getFullPathName()); if (!s) return 0;
    int slot = 0;
    {   const juce::ScopedLock l(stateLock);
        for (int k = 1; k < POOL; ++k) if (poolPaths[k] == f.getFullPathName()) { slot = k; break; }      // already in the pool
        if (!slot) slot = freeSlot();
        if (!slot) { slot = juce::jlimit(1, POOL - 1, (int)std::round(engine.base[track][SLOT].load())); }  // pool full: replace this track's slot
        if (poolPaths[slot] != f.getFullPathName()) setPool(slot, f.getFullPathName(), s, f.getFileNameWithoutExtension()); }
    if (lockStep >= 0) { auto& st = uiPat.t[track].steps[lockStep]; if (st.empty()) st.kind = 2; st.setLock(SLOT, (float)slot); patternChanged(); }
    else engine.base[track][SLOT].store((float)slot);
    return slot;
}

void DigivertProcessor::useKitSample(int t) {
    if (t < 0 || t >= 8) return;
    { const juce::ScopedLock l(stateLock); if (poolPaths[t + 1] != "kit:" + juce::String(t)) setPool(t + 1, "kit:" + juce::String(t), makeKitSample(t, engine.sr), kKitNames[t]); }
    engine.base[t][SLOT].store((float)(t + 1));
}

juce::String DigivertProcessor::sampleName(int t) const {
    if (t < 0 || t >= 8) return {};
    const int m = engine.machineOf(t);
    const juce::ScopedLock l(stateLock);
    if (m == M_MULTI || m == M_SUB) return insts[t].empty() ? juce::String("(no instrument)") : insts[t].name;
    if (isWtMachine(m)) { const int w = (int)std::round(engine.base[t][WT1].load()); return w > 0 && w < WTPOOL && wtNames[w].isNotEmpty() ? wtNames[w] : juce::String("(no table)"); }
    const int slot = (int)std::round(engine.base[t][SLOT].load());
    return slot > 0 && slot < POOL ? (poolNames[slot].isEmpty() ? juce::String("(empty slot)") : poolNames[slot]) : juce::String("OFF");
}

// ---------------- wavetables ----------------
WtPtr DigivertProcessor::readWavetable(const juce::String& key) {
    if (key.startsWith("fac:")) return factoryWavetable(juce::jlimit(0, NUM_FACTORY_WT - 1, key.substring(4).getIntValue()));
    const bool gen = key.startsWith("gen:"); const juce::File f(gen ? key.substring(4) : key);
    std::unique_ptr<juce::AudioFormatReader> r(formats.createReaderFor(f));
    if (!r || r->lengthInSamples < 4) return nullptr;
    const int len = (int)std::min<juce::int64>(r->lengthInSamples, (juce::int64)(r->sampleRate * 60));
    juce::AudioBuffer<float> b((int)std::max(1u, std::min<unsigned>(2, r->numChannels)), len);
    r->read(&b, 0, len, 0, true, true);
    std::vector<float> mono((size_t)len);
    for (int i = 0; i < len; ++i) { float x = 0; for (int c = 0; c < b.getNumChannels(); ++c) x += b.getSample(c, i); mono[(size_t)i] = x / (float)b.getNumChannels(); }
    const std::string name = f.getFileNameWithoutExtension().toStdString();
    if (gen) return generateWavetable(mono, r->sampleRate, name);
    int N; bool raw; wtNameInfo(name, N, raw);
    return wavetableFromAudio(mono, N, raw, name);
}

void DigivertProcessor::setWt(int slot, const juce::String& key, WtPtr w, const juce::String& name) {
    if (slot <= 0 || slot >= WTPOOL) return;
    wtPaths[slot] = key; wtNames[slot] = name; engine.setWavetable(slot, std::move(w));
}

int DigivertProcessor::loadWavetable(int track, const juce::File& f, int osc, int lockStep, bool generate) {
    if (track < 0 || track >= 8 || !f.existsAsFile()) return 0;
    const juce::String key = (generate ? "gen:" : "") + f.getFullPathName();
    int slot = 0;
    { const juce::ScopedLock l(stateLock); for (int k = 1; k < WTPOOL; ++k) if (wtPaths[k] == key) { slot = k; break; } }
    if (!slot) {
        auto w = readWavetable(key); if (!w) return 0;
        const juce::ScopedLock l(stateLock);
        for (int k = NUM_FACTORY_WT + 1; k < WTPOOL && !slot; ++k) if (wtPaths[k].isEmpty()) slot = k;
        if (!slot) slot = juce::jlimit(1, WTPOOL - 1, (int)std::round(engine.base[track][osc ? WT2 : WT1].load()));   // pool full: replace this oscillator's table
        setWt(slot, key, w, (generate ? "~" : "") + f.getFileNameWithoutExtension());
    }
    const int prm = osc ? WT2 : WT1;
    if (lockStep >= 0) { auto& st = uiPat.t[track].steps[lockStep]; if (st.empty()) st.kind = 2; st.setLock(prm, (float)slot); patternChanged(); }
    else engine.base[track][prm].store((float)slot);
    return slot;
}

// ---------------- instruments ----------------
int DigivertProcessor::noteFromName(const juce::String& fileName) {
    // last note name in the name (C4 = MIDI 60, as in SFZ and on Elektron boxes), or a trailing MIDI number
    const juce::String n = fileName.toUpperCase();
    static const int base[7] = {9, 11, 0, 2, 4, 5, 7};   // A B C D E F G
    int found = -1;
    for (int i = 0; i < n.length(); ++i) {
        const juce::juce_wchar c = n[i]; if (c < 'A' || c > 'G') continue;
        if (i > 0 && juce::CharacterFunctions::isLetter(n[i - 1])) continue;
        int j = i + 1, semi = base[c - 'A'];
        if (j < n.length() && (n[j] == '#' || n[j] == 'S')) { ++semi; ++j; } else if (j < n.length() && fileName[j] == 'b') { --semi; ++j; }
        bool neg = false; if (j < n.length() && n[j] == '-') { neg = true; ++j; }
        if (j >= n.length() || !juce::CharacterFunctions::isDigit(n[j])) continue;
        const int oct = (n[j] - '0') * (neg ? -1 : 1); ++j;
        if (j < n.length() && juce::CharacterFunctions::isLetterOrDigit(n[j])) continue;
        found = juce::jlimit(0, 127, (oct + 1) * 12 + semi);
    }
    if (found < 0) { auto digits = n.retainCharacters("0123456789"); int k = n.length() - 1; juce::String tail;
        while (k >= 0 && juce::CharacterFunctions::isDigit(n[k])) tail = juce::String::charToString(n[k--]) + tail;
        if (tail.isNotEmpty() && tail.length() <= 3 && tail.getIntValue() <= 127 && (k < 0 || !juce::CharacterFunctions::isLetter(n[k]))) found = tail.getIntValue(); (void)digits; }
    return found;
}

static int sfzNote(const juce::String& v) {
    if (v.containsOnly("0123456789-")) return juce::jlimit(0, 127, v.getIntValue());
    return DigivertProcessor::noteFromName(v);
}

bool DigivertProcessor::parseSfz(const juce::File& f, InstSpec& out, juce::String& err) {
    juce::String txt = f.loadFileAsString();
    // strip comments
    juce::String clean; bool inBlock = false;
    for (int i = 0; i < txt.length(); ++i) {
        if (inBlock) { if (txt[i] == '*' && i + 1 < txt.length() && txt[i + 1] == '/') { inBlock = false; ++i; } continue; }
        if (txt[i] == '/' && i + 1 < txt.length() && txt[i + 1] == '/') { while (i < txt.length() && txt[i] != '\n') ++i; clean << '\n'; continue; }
        if (txt[i] == '/' && i + 1 < txt.length() && txt[i + 1] == '*') { inBlock = true; ++i; continue; }
        clean << juce::String::charToString(txt[i]);
    }
    using KV = std::map<juce::String, juce::String>;
    KV control, global, master, group, region; int scope = 0; // 1 control 2 global 3 master 4 group 5 region
    struct Reg { KV kv; }; std::vector<Reg> regs;
    auto flushRegion = [&] { if (scope == 5) { KV m = global; for (auto& kv : master) m[kv.first] = kv.second; for (auto& kv : group) m[kv.first] = kv.second; for (auto& kv : region) m[kv.first] = kv.second; regs.push_back({m}); region.clear(); } };
    auto lines = juce::StringArray::fromLines(clean);
    for (auto line : lines) {
        line = line.trim(); int i = 0;
        while (i < line.length()) {
            if (line[i] == '<') { const int e = line.indexOfChar(i, '>'); if (e < 0) break; const auto h = line.substring(i + 1, e).trim();
                flushRegion();
                if (h == "control") scope = 1; else if (h == "global") { scope = 2; global.clear(); } else if (h == "master") { scope = 3; master.clear(); group.clear(); }
                else if (h == "group") { scope = 4; group.clear(); } else if (h == "region") { scope = 5; region.clear(); }
                else if (h == "curve") scope = 0;
                else { err = "unsupported header <" + h + ">"; return false; }
                i = e + 1; continue; }
            if (juce::CharacterFunctions::isWhitespace(line[i])) { ++i; continue; }
            const int eq = line.indexOfChar(i, '='); if (eq < 0) break;
            const auto key = line.substring(i, eq).trim();
            // the value runs to the next "word=" or "<" (sample names may contain spaces)
            int j = eq + 1, end = line.length();
            for (int k = j; k < line.length(); ++k) {
                if (line[k] == '<') { end = k; break; }
                if (juce::CharacterFunctions::isWhitespace(line[k])) { int w = k + 1; while (w < line.length() && (juce::CharacterFunctions::isLetterOrDigit(line[w]) || line[w] == '_')) ++w; if (w < line.length() && w > k + 1 && line[w] == '=') { end = k; break; } }
            }
            const auto val = line.substring(j, end).trim();
            KV* tgt = scope == 1 ? &control : scope == 2 ? &global : scope == 3 ? &master : scope == 4 ? &group : scope == 5 ? &region : nullptr;
            if (tgt) (*tgt)[key] = val;
            i = end;
        }
    }
    flushRegion();
    const juce::File dir = f.getParentDirectory().getChildFile(control.count("default_path") ? control["default_path"].replace("\\", "/") : juce::String());
    const int noteOff = (control.count("note_offset") ? control["note_offset"].getIntValue() : 0) + 12 * (control.count("octave_offset") ? control["octave_offset"].getIntValue() : 0);
    struct Flat { RegSpec r; int lo, hi, seq; bool rand; };
    std::vector<Flat> flat; bool contLoop = false;
    for (auto& rg : regs) {
        auto& kv = rg.kv; if (!kv.count("sample")) continue;
        int root = -1; if (kv.count("pitch_keycenter") && kv["pitch_keycenter"] != "sample") root = sfzNote(kv["pitch_keycenter"]); else if (kv.count("key")) root = sfzNote(kv["key"]);
        if (root < 0) continue;
        Flat fl; fl.r.path = dir.getChildFile(kv["sample"].replace("\\", "/")).getFullPathName(); fl.r.root = juce::jlimit(0, 127, root + noteOff);
        fl.lo = kv.count("lovel") ? kv["lovel"].getIntValue() : 0; fl.hi = kv.count("hivel") ? kv["hivel"].getIntValue() : 127;
        fl.seq = kv.count("seq_position") ? kv["seq_position"].getIntValue() : 0;
        fl.rand = kv.count("lorand") > 0; if (fl.rand) { fl.r.lorand = kv["lorand"].getFloatValue(); fl.r.hirand = kv.count("hirand") ? kv["hirand"].getFloatValue() : 1.0f; }
        if (kv.count("offset")) fl.r.st = kv["offset"].getDoubleValue();
        if (kv.count("end")) fl.r.en = kv["end"].getDoubleValue();
        auto pick = [&](const char* a, const char* b) -> juce::String { return kv.count(a) ? kv[a] : kv.count(b) ? kv[b] : juce::String(); };
        const auto lsS = pick("loop_start", "loopstart"), leS = pick("loop_end", "loopend"), lm = pick("loop_mode", "loopmode");
        if (lsS.isNotEmpty()) fl.r.ls = lsS.getDoubleValue(); if (leS.isNotEmpty()) fl.r.le = leS.getDoubleValue();
        fl.r.loop = (lsS.isNotEmpty() || leS.isNotEmpty() || lm == "loop_sustain" || lm == "loop_continuous") && lm != "no_loop" && lm != "one_shot";
        if (lm.isEmpty() && lsS.isEmpty()) fl.r.loop = false;   // WAV smpl loops are picked up when the file is read
        if (kv.count("loop_crossfade")) fl.r.xf = kv["loop_crossfade"].getFloatValue();
        if (kv.count("volume")) fl.r.gainDb = kv["volume"].getFloatValue();
        fl.r.tune = (kv.count("transpose") ? kv["transpose"].getFloatValue() : 0.0f) + (kv.count("tune") ? kv["tune"].getFloatValue() / 100.0f : 0.0f);
        if (lm == "loop_continuous") contLoop = true;
        flat.push_back(fl);
    }
    if (flat.empty()) { err = "no playable regions"; return false; }
    std::sort(flat.begin(), flat.end(), [](const Flat& a, const Flat& b) { return a.r.root != b.r.root ? a.r.root < b.r.root : a.lo != b.lo ? a.lo < b.lo : a.seq < b.seq; });
    out = InstSpec(); out.name = f.getFileNameWithoutExtension(); out.loopRel = contLoop;
    for (auto& fl : flat) {
        if (out.zones.empty() || out.zones.back().root != fl.r.root) { ZoneSpec z; z.root = fl.r.root; out.zones.push_back(z); }
        auto& z = out.zones.back();
        if (z.layers.empty() || z.layers.back().lo != fl.lo || z.layers.back().hi != fl.hi) { LayerSpec L; L.lo = fl.lo; L.hi = fl.hi; L.rr = fl.rand ? 3 : 0; z.layers.push_back(L); }
        z.layers.back().regs.push_back(fl.r);
    }
    if (out.zones.size() > 128) out.zones.resize(128);
    return true;
}

bool DigivertProcessor::buildInstrument(int t, const InstSpec& spec) {
    auto in = std::make_shared<Instrument>(); in->name = spec.name.toStdString(); in->subtracks = spec.subtracks; in->loopRel = spec.loopRel;
    int loaded = 0;
    for (auto& zs : spec.zones) {
        Zone z; z.root = zs.root;
        for (auto& ls : zs.layers) {
            Layer L; L.lo = ls.lo; L.hi = ls.hi; L.rr = ls.rr;
            for (auto& rs : ls.regs) {
                juce::StringPairArray meta; Region r;
                auto it = sampleCache.find(rs.path); SamplePtr sp = it != sampleCache.end() ? it->second.lock() : nullptr;
                if (!sp) sp = readSample(rs.path, &meta);
                if (!sp) continue;
                r.own = sp; r.s = sp.get(); r.root = rs.root; r.st = rs.st; r.en = rs.en; r.ls = rs.ls; r.le = rs.le; r.loop = rs.loop; r.xfadeSec = rs.xf; r.lorand = rs.lorand; r.hirand = rs.hirand;
                r.gain = juce::Decibels::decibelsToGain(juce::jlimit(-60.0f, 24.0f, rs.gainDb)); r.tune = juce::jlimit(-48.0f, 48.0f, rs.tune);
                if (!r.loop && rs.ls < 0 && meta.getValue("NumSampleLoops", "0").getIntValue() > 0) {    // loop points stored in the WAV file
                    r.ls = meta.getValue("Loop0Start", "-1").getDoubleValue(); r.le = meta.getValue("Loop0End", "-1").getDoubleValue(); r.loop = r.le > r.ls && r.ls >= 0; }
                L.regs.push_back(r); ++loaded;
            }
            z.layers.push_back(L);
        }
        in->zones.push_back(z);
    }
    { const juce::ScopedLock l(stateLock); engine.setInstrument(t, in); }
    return loaded > 0;
}

bool DigivertProcessor::loadInstrument(int t, const juce::File& f) {
    if (t < 0 || t >= 8) return false;
    const bool sub = engine.machineOf(t) == M_SUB;
    InstSpec spec; spec.subtracks = sub; juce::String err;
    auto audioFiles = [&](const juce::File& dir) { auto fs = dir.findChildFiles(juce::File::findFiles, false, "*.wav;*.aif;*.aiff;*.flac");
        std::sort(fs.begin(), fs.end(), [](const juce::File& a, const juce::File& b) { return a.getFileName().compareNatural(b.getFileName()) < 0; }); return fs; };
    if (f.hasFileExtension("sfz")) {
        if (!parseSfz(f, spec, err)) return false;
        spec.subtracks = sub;
        if (sub) { // regions in key order become subtracks 1-8
            InstSpec s8; s8.name = spec.name; s8.subtracks = true;
            for (auto& z : spec.zones) if (s8.zones.size() < 8) s8.zones.push_back(z);
            spec = s8;
        }
    } else if (f.isDirectory()) {
        auto fs = audioFiles(f); if (fs.isEmpty()) return false;
        spec.name = f.getFileName();
        if (sub) { for (auto& af : fs) { if (spec.zones.size() >= 8) break; ZoneSpec z; LayerSpec L; RegSpec r; r.path = af.getFullPathName(); L.regs.push_back(r); z.layers.push_back(L); spec.zones.push_back(z); } }
        else {
            std::map<int, ZoneSpec> byRoot;
            for (auto& af : fs) { const int n = noteFromName(af.getFileNameWithoutExtension()); if (n < 0) continue;
                auto& z = byRoot[n]; z.root = n; if (z.layers.empty()) z.layers.emplace_back(); RegSpec r; r.path = af.getFullPathName(); r.root = n; z.layers[0].regs.push_back(r); }   // same note twice = round robin
            if (byRoot.empty()) return false;
            for (auto& kv : byRoot) spec.zones.push_back(kv.second);
        }
    } else if (f.existsAsFile()) {
        spec.name = f.getFileNameWithoutExtension(); ZoneSpec z; LayerSpec L; RegSpec r; r.path = f.getFullPathName();
        const int n = noteFromName(spec.name); r.root = n < 0 ? 60 : n; z.root = r.root; L.regs.push_back(r); z.layers.push_back(L); spec.zones.push_back(z);
    } else return false;
    if (!buildInstrument(t, spec)) return false;
    const juce::ScopedLock l(stateLock); insts[t] = spec; return true;
}

bool DigivertProcessor::setSubtrackSample(int t, int sub, const juce::File& f) {
    if (t < 0 || t >= 8 || sub < 0 || sub >= NUM_SUB || !readSample(f.getFullPathName())) return false;
    InstSpec spec = instSpec(t); spec.subtracks = true; if (spec.name.isEmpty()) spec.name = "My subtracks";
    while ((int)spec.zones.size() <= sub) spec.zones.emplace_back();
    ZoneSpec z; LayerSpec L; RegSpec r; r.path = f.getFullPathName(); L.regs.push_back(r); z.layers.push_back(L); spec.zones[(size_t)sub] = z;
    if (!buildInstrument(t, spec)) return false;
    const juce::ScopedLock l(stateLock); insts[t] = spec; return true;
}

void DigivertProcessor::setRoundRobin(int t, int mode) {
    InstSpec spec = instSpec(t); if (spec.empty()) return;
    for (auto& z : spec.zones) for (auto& L : z.layers) L.rr = juce::jlimit(0, 4, mode);
    if (buildInstrument(t, spec)) { const juce::ScopedLock l(stateLock); insts[t] = spec; }
}

// ---------------- state ----------------
static juce::String encodeSteps(const Step* steps) {
    juce::String s;
    for (int i = 0; i < MAX_STEPS; ++i) {
        const Step& st = steps[i]; if (st.empty()) continue;
        s << i << ',' << (int)st.kind; for (auto n : st.notes) s << ',' << (int)n;
        s << ',' << (int)st.vel << ',' << (int)st.len << ',' << (int)st.prob << ',' << (int)st.cond << ',' << (int)st.micro
          << ',' << (int)st.rtrg << ',' << (int)st.rtim << ',' << (int)st.rvel;
        for (int k = 0; k < st.nLocks; ++k) s << ',' << kParams[st.lockId[k]].id << '=' << st.lockVal[k];
        s << '|';
    }
    return s;
}
static int paramIndex(const juce::String& id) { for (int p = 0; p < NUM_P; ++p) if (id == kParams[p].id) return p; return -1; }
static void decodeSteps(Step* steps, const juce::String& s) {
    for (int i = 0; i < MAX_STEPS; ++i) steps[i] = Step();
    for (auto& item : juce::StringArray::fromTokens(s, "|", "")) {
        auto f = juce::StringArray::fromTokens(item, ",", ""); if (f.size() < 14) continue;
        const int i = f[0].getIntValue(); if (i < 0 || i >= MAX_STEPS) continue;
        Step& st = steps[i]; st.kind = (uint8_t)juce::jlimit(0, 2, f[1].getIntValue());
        for (int k = 0; k < 4; ++k) st.notes[k] = (uint8_t)f[2 + k].getIntValue();
        st.vel = (uint8_t)f[6].getIntValue(); st.len = (uint8_t)f[7].getIntValue(); st.prob = (uint8_t)f[8].getIntValue();
        st.cond = (uint8_t)juce::jlimit(0, conds().count - 1, f[9].getIntValue()); st.micro = (int8_t)juce::jlimit(-23, 23, f[10].getIntValue()); st.rtrg = (uint8_t)f[11].getIntValue();
        st.rtim = (uint8_t)juce::jlimit(0, 16, f[12].getIntValue()); st.rvel = (uint8_t)f[13].getIntValue();
        for (int k = 14; k < f.size(); ++k) { const int p = paramIndex(f[k].upToFirstOccurrenceOf("=", false, false)); if (p >= 0) st.setLock(p, f[k].fromFirstOccurrenceOf("=", false, false).getFloatValue()); }
    }
}
static juce::String encodeSlices(const SliceSet& ss) { juce::String s; for (int i = 0; i < ss.n; ++i) s << ss.st[i] << ':' << ss.en[i] << ':' << ss.lp[i] << ';'; return s; }
static void decodeSlices(SliceSet& ss, const juce::String& s) {
    ss = SliceSet();
    for (auto& it : juce::StringArray::fromTokens(s, ";", "")) { auto f = juce::StringArray::fromTokens(it, ":", ""); if (f.size() < 3 || ss.n >= MAX_SLICES) continue;
        ss.st[ss.n] = juce::jlimit(0.0f, 1.0f, f[0].getFloatValue()); ss.en[ss.n] = juce::jlimit(0.0f, 1.0f, f[1].getFloatValue()); ss.lp[ss.n] = juce::jlimit(0.0f, 1.0f, f[2].getFloatValue()); ++ss.n; }
}

void DigivertProcessor::writeKitPattern(juce::XmlElement& x, const KitData& kit, const Pattern& pat) const {
    auto* ps = x.createNewChildElement("PARAMS");
    for (int t = 0; t < NUM_TRACKS; ++t) {
        juce::String s;
        for (int p = 0; p < NUM_P; ++p) { if (p == LEVEL) continue; const float v = kit.base[t][p]; if (std::fabs(v - Engine::defVal(t, p)) > 1e-6f) s << kParams[p].id << '=' << v << ';'; }
        ps->setAttribute("t" + juce::String(t), s);
    }
    for (int t = 0; t < 8; ++t) for (int sb = 0; sb < NUM_SUB; ++sb) {
        juce::String s;
        for (int p = 0; p < NUM_P; ++p) { if (!perSub(p)) continue; const float v = kit.sub[t][sb][p]; if (std::fabs(v - kParams[p].def) > 1e-6f) s << kParams[p].id << '=' << v << ';'; }
        if (s.isNotEmpty()) ps->setAttribute("t" + juce::String(t) + "s" + juce::String(sb), s);
    }
    auto* pt = x.createNewChildElement("PATTERN");
    pt->setAttribute("swing", pat.swing);
    const auto& h = pat.hdr;
    pt->setAttribute("chg", h.change); pt->setAttribute("rst", h.reset); pt->setAttribute("mute", h.mute);
    pt->setAttribute("chord", h.chordOn); pt->setAttribute("guide", h.guide); pt->setAttribute("root", h.root); pt->setAttribute("scale", h.scale); pt->setAttribute("shape", h.shape);
    for (int t = 0; t < NUM_TRACKS; ++t) {
        auto* e = pt->createNewChildElement("T"); e->setAttribute("len", pat.t[t].length); e->setAttribute("spd", pat.t[t].speed); e->setAttribute("steps", encodeSteps(pat.t[t].steps));
        { juce::String pg; for (int sl = 0; sl < 2; ++sl) for (int i = 0; i < 16; ++i) pg += juce::String::toHexString((int)pat.t[t].pulse[sl][i]).paddedLeft('0', 2); e->setAttribute("pg", pg); }
        if (t < 8) { for (int sb = 0; sb < NUM_SUB; ++sb) { const auto enc = encodeSteps(pat.sub[t][sb]); if (enc.isNotEmpty()) e->setAttribute("sub" + juce::String(sb), enc); }
                     if (pat.slices[t].n > 0) e->setAttribute("slices", encodeSlices(pat.slices[t])); }
    }
}

void DigivertProcessor::defaultKit(KitData& kit) const {
    for (int t = 0; t < NUM_TRACKS; ++t) for (int p = 0; p < NUM_P; ++p) kit.base[t][p] = Engine::defVal(t, p);
    for (auto& tt : kit.sub) for (auto& ss : tt) for (int p = 0; p < NUM_P; ++p) ss[p] = kParams[p].def;
}

void DigivertProcessor::readKitPattern(const juce::XmlElement& x, KitData& kit, Pattern& pat) const {
    defaultKit(kit);
    if (auto* ps = x.getChildByName("PARAMS")) {
        for (int t = 0; t < NUM_TRACKS; ++t)
            for (auto& kv : juce::StringArray::fromTokens(ps->getStringAttribute("t" + juce::String(t)), ";", "")) {
                const int p = paramIndex(kv.upToFirstOccurrenceOf("=", false, false)); if (p >= 0 && p != LEVEL) kit.base[t][p] = juce::jlimit(kParams[p].lo, kParams[p].hi, kv.fromFirstOccurrenceOf("=", false, false).getFloatValue()); }
        for (int t = 0; t < 8; ++t) for (int sb = 0; sb < NUM_SUB; ++sb)
            for (auto& kv : juce::StringArray::fromTokens(ps->getStringAttribute("t" + juce::String(t) + "s" + juce::String(sb)), ";", "")) {
                const int p = paramIndex(kv.upToFirstOccurrenceOf("=", false, false)); if (p >= 0) kit.sub[t][sb][p] = juce::jlimit(kParams[p].lo, kParams[p].hi, kv.fromFirstOccurrenceOf("=", false, false).getFloatValue()); }
    }
    std::memcpy((void*)&pat, (const void*)engine.blank.get(), sizeof(Pattern));
    if (auto* pt = x.getChildByName("PATTERN")) {
        pat.swing = juce::jlimit(50.0f, 80.0f, (float)pt->getDoubleAttribute("swing", 50));
        auto& h = pat.hdr;
        h.change = (uint16_t)juce::jlimit(0, 8192, pt->getIntAttribute("chg", 0)); h.reset = (uint16_t)juce::jlimit(0, 8192, pt->getIntAttribute("rst", 0));
        h.mute = (uint16_t)(pt->getIntAttribute("mute", 0) & 0xFFFF);
        h.chordOn = (uint8_t)juce::jlimit(0, 1, pt->getIntAttribute("chord", 0)); h.guide = (uint8_t)juce::jlimit(0, 3, pt->getIntAttribute("guide", 0));
        h.root = (uint8_t)juce::jlimit(0, 11, pt->getIntAttribute("root", 0)); h.scale = (uint8_t)juce::jlimit(0, 35, pt->getIntAttribute("scale", 0));
        h.shape = (uint8_t)juce::jlimit(0, numShapes(h.scale) - 1, pt->getIntAttribute("shape", 0));
        int t = 0;
        for (auto* e : pt->getChildIterator()) { if (t >= NUM_TRACKS) break;
            pat.t[t].length = (uint16_t)juce::jlimit(1, MAX_STEPS, e->getIntAttribute("len", 16)); pat.t[t].speed = (uint8_t)juce::jlimit(0, 6, e->getIntAttribute("spd", 4));
            decodeSteps(pat.t[t].steps, e->getStringAttribute("steps"));
            { const auto pg = e->getStringAttribute("pg"); for (int sl = 0; sl < 2; ++sl) for (int i = 0; i < 16; ++i)
                  pat.t[t].pulse[sl][i] = pg.length() >= 64 ? (uint8_t)juce::jlimit(0, 127, pg.substring((sl * 16 + i) * 2, (sl * 16 + i) * 2 + 2).getHexValue32()) : (uint8_t)(i % 2 == 0 ? 127 : 0); }
            if (t < 8) { for (int sb = 0; sb < NUM_SUB; ++sb) decodeSteps(pat.sub[t][sb], e->getStringAttribute("sub" + juce::String(sb)));
                         decodeSlices(pat.slices[t], e->getStringAttribute("slices")); }
            ++t; }
    }
}

juce::String DigivertProcessor::stateString() {
    syncFromAudio();
    juce::XmlElement x("DIGIVERT"); x.setAttribute("version", 4);
    x.setAttribute("active", uiSlot); x.setAttribute("mode", uiMode); x.setAttribute("song", curSong); x.setAttribute("trans", engine.transMode.load());
    x.setAttribute("gmute", engine.globalMute.load()); x.setAttribute("mutemode", muteMode);
    // the active pattern (live) at the top level, as in version 3 projects
    readLiveKit(*tmpKit);
    { const juce::SpinLock::ScopedLockType l(patLock); writeKitPattern(x, *tmpKit, uiPat); }
    // the other patterns
    for (int sl = 0; sl < NUM_SLOTS; ++sl) {
        if (sl == uiSlot || !engine.slotOwn[sl]) continue;
        const auto sp = engine.slotOwn[sl];
        unpackPattern(*sp, *tmpPat, *engine.blank);
        auto* e = x.createNewChildElement("SLOT"); e->setAttribute("i", sl);
        writeKitPattern(*e, sp->kit, *tmpPat);
    }
    auto* so = x.createNewChildElement("SONGS");
    for (int i = 0; i < NUM_SONGS; ++i) {
        const auto& sg = songs[i]; if (sg.rows.empty() && sg.loop) continue;
        auto* e = so->createNewChildElement("SONG"); e->setAttribute("i", i); e->setAttribute("loop", sg.loop ? 1 : 0);
        juce::String r; for (const auto& row : sg.rows) r << (int)row.pat << ',' << (int)row.label << ',' << (int)row.reps << ',' << (int)row.len << ',' << (int)row.mute << ',' << (int)row.muteSet << ';';
        e->setAttribute("rows", r);
    }
    { juce::String c; for (int v : chain) c << v << ','; x.createNewChildElement("CHAIN")->setAttribute("list", c); }
    // MEMORIZE snapshots stay with the project (Tonverk keeps them across restarts)
    for (int sl = 0; sl < NUM_SLOTS; ++sl) if (const auto m = memo[sl]) {
        unpackPattern(*m, *tmpPat, *engine.blank);
        auto* e = x.createNewChildElement("MEMO"); e->setAttribute("i", sl); writeKitPattern(*e, m->kit, *tmpPat); }
    auto* pool = x.createNewChildElement("POOL");
    const juce::ScopedLock l(stateLock);
    for (int k = 1; k < POOL; ++k) if (poolPaths[k].isNotEmpty()) pool->setAttribute("p" + juce::String(k), poolPaths[k]);
    auto* wtp = x.createNewChildElement("WTPOOL");
    for (int k = 1; k < WTPOOL; ++k) if (wtPaths[k].isNotEmpty()) wtp->setAttribute("p" + juce::String(k), wtPaths[k]);
    for (int t = 0; t < 8; ++t) {
        const auto& sp = insts[t]; if (sp.empty()) continue;
        writeInstXml(x, t, sp);
    }
    return x.toString(juce::XmlElement::TextFormat().singleLine());
}

void DigivertProcessor::applyStateString(const juce::String& str, bool includeUi) {
    auto x = juce::parseXML(str); if (!x || !x->hasTagName("DIGIVERT")) return;
    (void)includeUi;
    // active pattern (top level) -> the live state
    {   readKitPattern(*x, *tmpKit, *tmpPat);
        writeLiveKit(*tmpKit);
        const juce::SpinLock::ScopedLockType l(patLock);
        std::memcpy((void*)&uiPat, (const void*)tmpPat.get(), sizeof(Pattern)); patDirty = true; activeDirty = true; }
    uiSlot = juce::jlimit(0, NUM_SLOTS - 1, x->getIntAttribute("active", 0)); uiSlotA.store(uiSlot);
    for (int sl = 0; sl < NUM_SLOTS; ++sl) engine.setSlot(sl, nullptr);
    for (auto* e : x->getChildWithTagNameIterator("SLOT")) {
        const int sl = e->getIntAttribute("i", -1); if (sl < 0 || sl >= NUM_SLOTS || sl == uiSlot) continue;
        readKitPattern(*e, *tmpKit, *tmpPat); engine.setSlot(sl, makeSlot(*tmpKit, *tmpPat));
    }
    engine.setSlot(uiSlot, liveSlot());
    engine.cue.store(-1); engine.playingSlot.store(uiSlot); engine.forceSlot.store(uiSlot);
    for (auto& sg : songs) sg = SongData();
    if (auto* so = x->getChildByName("SONGS")) for (auto* e : so->getChildWithTagNameIterator("SONG")) {
        const int i = e->getIntAttribute("i", -1); if (i < 0 || i >= NUM_SONGS) continue;
        songs[i].loop = e->getIntAttribute("loop", 1) != 0;
        for (auto& r : juce::StringArray::fromTokens(e->getStringAttribute("rows"), ";", "")) { if (r.isEmpty()) continue;
            auto v = juce::StringArray::fromTokens(r, ",", ""); if (v.size() < 6) continue; SongRow row;
            row.pat = (uint8_t)juce::jlimit(0, NUM_SLOTS - 1, v[0].getIntValue()); row.label = (uint8_t)juce::jlimit(0, 15, v[1].getIntValue());
            row.reps = (uint16_t)juce::jlimit(1, 99, v[2].getIntValue()); row.len = (uint16_t)juce::jlimit(0, 8192, v[3].getIntValue());
            row.mute = (uint16_t)v[4].getIntValue(); row.muteSet = (uint8_t)(v[5].getIntValue() != 0);
            if ((int)songs[i].rows.size() < MAX_ROWS) songs[i].rows.push_back(row); }
    }
    for (auto& m : memo) m.reset();
    for (auto* e : x->getChildWithTagNameIterator("MEMO")) {
        const int sl = e->getIntAttribute("i", -1); if (sl < 0 || sl >= NUM_SLOTS) continue;
        readKitPattern(*e, *tmpKit, *tmpPat); memo[sl] = makeSlot(*tmpKit, *tmpPat); }
    chain.clear();
    if (auto* c = x->getChildByName("CHAIN")) for (auto& v : juce::StringArray::fromTokens(c->getStringAttribute("list"), ",", "")) if (v.isNotEmpty() && chain.size() < (size_t)MAX_CHAIN) chain.push_back(juce::jlimit(0, NUM_SLOTS - 1, v.getIntValue()));
    curSong = juce::jlimit(0, NUM_SONGS - 1, x->getIntAttribute("song", 0));
    engine.transMode.store(juce::jlimit(0, 3, x->getIntAttribute("trans", 0)));
    engine.globalMute.store(x->getIntAttribute("gmute", 0) & 0xFFFF); muteMode = juce::jlimit(0, 1, x->getIntAttribute("mutemode", 0));
    uiMode = juce::jlimit(0, 2, x->getIntAttribute("mode", 0));
    pushPlaylist();
    // sample pool (version 1 projects stored one sample per track: they go to slot track+1, which SAMPLE points at by default)
    juce::String want[POOL];
    if (auto* pool = x->getChildByName("POOL")) for (int k = 1; k < POOL; ++k) want[k] = pool->getStringAttribute("p" + juce::String(k));
    else if (auto* sm = x->getChildByName("SAMPLES")) for (int t = 0; t < 8; ++t) want[t + 1] = sm->getStringAttribute("s" + juce::String(t));
    else for (int t = 0; t < 8; ++t) want[t + 1] = "kit:" + juce::String(t);
    for (int k = 1; k < POOL; ++k) {
        const auto& path = want[k];
        { const juce::ScopedLock l(stateLock); if (path == poolPaths[k]) continue; }
        if (path.isEmpty()) { const juce::ScopedLock l(stateLock); setPool(k, {}, nullptr, {}); }
        else if (path.startsWith("kit:")) { const int w = path.substring(4).getIntValue(); const juce::ScopedLock l(stateLock); setPool(k, path, makeKitSample(juce::jlimit(0, 7, w), engine.sr), kKitNames[juce::jlimit(0, 7, w)]); }
        else if (auto s = readSample(path)) { const juce::ScopedLock l(stateLock); setPool(k, path, s, juce::File(path).getFileNameWithoutExtension()); }
        else { const juce::ScopedLock l(stateLock); setPool(k, path, nullptr, "MISSING: " + juce::File(path).getFileName()); }
    }
    // wavetable pool (projects from before stage 3 get the built-in tables in slots 1-8)
    juce::String wantWt[WTPOOL];
    if (auto* wp = x->getChildByName("WTPOOL")) for (int k = 1; k < WTPOOL; ++k) wantWt[k] = wp->getStringAttribute("p" + juce::String(k));
    else for (int k = 0; k < NUM_FACTORY_WT; ++k) wantWt[k + 1] = "fac:" + juce::String(k);
    for (int k = 1; k < WTPOOL; ++k) {
        const auto& key = wantWt[k];
        { const juce::ScopedLock l(stateLock); if (key == wtPaths[k]) continue; }
        if (key.isEmpty()) { const juce::ScopedLock l(stateLock); setWt(k, {}, nullptr, {}); continue; }
        auto w = readWavetable(key);
        juce::String nm = key.startsWith("fac:") ? juce::String(kFactoryWtNames[juce::jlimit(0, NUM_FACTORY_WT - 1, key.substring(4).getIntValue())])
                        : (key.startsWith("gen:") ? "~" : "") + juce::File(key.startsWith("gen:") ? key.substring(4) : key).getFileNameWithoutExtension();
        if (!w) nm = "MISSING: " + nm;
        const juce::ScopedLock l(stateLock); setWt(k, key, w, nm);
    }
    // instruments
    InstSpec specs[8];
    for (auto* ie : x->getChildWithTagNameIterator("INST")) {
        const int t = ie->getIntAttribute("t", -1); if (t < 0 || t >= 8) continue;
        specs[t] = readInstXml(*ie);
    }
    for (int t = 0; t < 8; ++t) {
        bool same; { const juce::ScopedLock l(stateLock); same = specString(insts[t]) == specString(specs[t]); }
        if (same) continue;
        if (specs[t].empty()) { const juce::ScopedLock l(stateLock); engine.setInstrument(t, nullptr); insts[t] = InstSpec(); }
        else { buildInstrument(t, specs[t]); const juce::ScopedLock l(stateLock); insts[t] = specs[t]; }
    }
}

void DigivertProcessor::writeInstXml(juce::XmlElement& x, int t, const InstSpec& sp) {
    auto* ie = x.createNewChildElement("INST"); ie->setAttribute("t", t); ie->setAttribute("name", sp.name); ie->setAttribute("sub", sp.subtracks ? 1 : 0);
    if (sp.loopRel) ie->setAttribute("lrel", 1);
    for (auto& z : sp.zones) { auto* ze = ie->createNewChildElement("Z"); ze->setAttribute("root", z.root);
        for (auto& L : z.layers) { auto* le = ze->createNewChildElement("L"); le->setAttribute("lo", L.lo); le->setAttribute("hi", L.hi); le->setAttribute("rr", L.rr);
            for (auto& r : L.regs) { auto* re = le->createNewChildElement("R"); re->setAttribute("path", r.path); re->setAttribute("root", r.root);
                re->setAttribute("st", r.st); re->setAttribute("en", r.en); re->setAttribute("ls", r.ls); re->setAttribute("le", r.le); re->setAttribute("loop", r.loop ? 1 : 0);
                re->setAttribute("xf", r.xf); re->setAttribute("lr", r.lorand); re->setAttribute("hr", r.hirand);
                if (std::fabs(r.gainDb) > 1e-4f) re->setAttribute("g", r.gainDb); if (std::fabs(r.tune) > 1e-4f) re->setAttribute("tn", r.tune); } } }
}
DigivertProcessor::InstSpec DigivertProcessor::readInstXml(const juce::XmlElement& ie) {
    InstSpec sp; sp.name = ie.getStringAttribute("name"); sp.subtracks = ie.getIntAttribute("sub") != 0; sp.loopRel = ie.getIntAttribute("lrel") != 0;
    for (auto* ze : ie.getChildWithTagNameIterator("Z")) { ZoneSpec z; z.root = ze->getIntAttribute("root", 60);
        for (auto* le : ze->getChildWithTagNameIterator("L")) { LayerSpec L; L.lo = le->getIntAttribute("lo", 0); L.hi = le->getIntAttribute("hi", 127); L.rr = juce::jlimit(0, 4, le->getIntAttribute("rr", 0));
            for (auto* re : le->getChildWithTagNameIterator("R")) { RegSpec r; r.path = re->getStringAttribute("path"); r.root = re->getIntAttribute("root", 60);
                r.st = re->getDoubleAttribute("st", 0); r.en = re->getDoubleAttribute("en", -1); r.ls = re->getDoubleAttribute("ls", -1); r.le = re->getDoubleAttribute("le", -1);
                r.loop = re->getIntAttribute("loop") != 0; r.xf = (float)re->getDoubleAttribute("xf", 0); r.lorand = (float)re->getDoubleAttribute("lr", -1); r.hirand = (float)re->getDoubleAttribute("hr", -1);
                r.gainDb = (float)re->getDoubleAttribute("g", 0); r.tune = (float)re->getDoubleAttribute("tn", 0);
                L.regs.push_back(r); }
            z.layers.push_back(L); }
        sp.zones.push_back(z); }
    return sp;
}

juce::String DigivertProcessor::specString(const InstSpec& sp) {
    juce::String s; s << sp.name << '|' << (int)sp.subtracks << (int)sp.loopRel;
    for (auto& z : sp.zones) { s << "Z" << z.root; for (auto& L : z.layers) { s << "L" << L.lo << ',' << L.hi << ',' << L.rr;
        for (auto& r : L.regs) s << "R" << r.path << ',' << r.root << ',' << r.st << ',' << r.en << ',' << r.ls << ',' << r.le << ',' << (int)r.loop << ',' << r.xf << ',' << r.lorand << ',' << r.hirand << ',' << r.gainDb << ',' << r.tune; } }
    return s;
}

void DigivertProcessor::getStateInformation(juce::MemoryBlock& dest) {
    const juce::ScopedLock l(stateLock);
    takeHostSwing();
    juce::ValueTree root("DIGIVERT_STATE");
    root.setProperty("engine", stateString(), nullptr);
    root.setProperty("scale", uiScale, nullptr);
    if (const auto as1 = autoSlotString(); as1.isNotEmpty()) root.setProperty("autoSlots", as1, nullptr);
    root.appendChild(apvts.copyState(), nullptr);
    juce::MemoryOutputStream mo(dest, false); root.writeToStream(mo);
}

void DigivertProcessor::setStateInformation(const void* data, int size) {
    const juce::ScopedLock l(stateLock);
    auto root = juce::ValueTree::readFromData(data, (size_t)size);
    if (!root.isValid() || !root.hasType("DIGIVERT_STATE")) return;
    uiScale = (float)(double)root.getProperty("scale", 1.0);
    auto p = root.getChildWithName(apvts.state.getType()); if (p.isValid()) apvts.replaceState(p);
    hostSwing.store(-1.0f); hostSwingUi.store(-1.0f);
    applyStateString(root["engine"].toString(), true);
    autoSlotsFrom(root["autoSlots"].toString());
    history.clear(); historyPos = -1; baseline = 0;
}

// ---------------- undo / redo ----------------
juce::uint64 DigivertProcessor::stateHash() {
    juce::uint64 h = 1469598103934665603ull;
    auto mix = [&](const void* d, size_t n) { auto* b = (const unsigned char*)d; for (size_t i = 0; i < n; ++i) { h ^= b[i]; h *= 1099511628211ull; } };
    for (int t = 0; t < NUM_TRACKS; ++t) for (int p = 0; p < NUM_P; ++p) { if (p == LEVEL) continue; const float v = engine.base[t][p].load(); mix(&v, sizeof v); }
    for (auto& tt : engine.subBase) for (auto& ss : tt) for (auto& a : ss) { const float v = a.load(); mix(&v, sizeof v); }
    {   // the pattern is ~2 MB: hash it a word at a time
        const juce::SpinLock::ScopedLockType l(patLock);
        const auto* w = reinterpret_cast<const juce::uint64*>(&uiPat); const size_t nw = sizeof(Pattern) / 8;
        for (size_t i = 0; i < nw; ++i) { h ^= w[i] + 0x9E3779B97F4A7C15ull + (h << 6) + (h >> 2); } }
    { const juce::ScopedLock l(stateLock); for (auto& s : poolPaths) mix(s.toRawUTF8(), s.getNumBytesAsUTF8());
      for (auto& s : wtPaths) mix(s.toRawUTF8(), s.getNumBytesAsUTF8());
      for (auto& sp : insts) { const auto ss = specString(sp); mix(ss.toRawUTF8(), ss.getNumBytesAsUTF8()); }
      for (int sl = 0; sl < NUM_SLOTS; ++sl) if (sl != uiSlot) { const void* pp = engine.slotOwn[sl].get(); mix(&pp, sizeof pp); }
      for (auto& sg : songs) { mix(&sg.loop, 1); for (auto& r : sg.rows) mix(&r, sizeof r); }
      for (int v : chain) mix(&v, sizeof v);
      const int extra[4] = {uiSlot, engine.globalMute.load(), uiMode, curSong}; mix(extra, sizeof extra); }
    return h;
}

static juce::MemoryBlock zipState(const juce::String& s) {
    juce::MemoryBlock mb; { juce::MemoryOutputStream mo(mb, false); juce::GZIPCompressorOutputStream gz(mo, 6); gz.writeString(s); } return mb; }
static juce::String unzipState(const juce::MemoryBlock& mb) {
    juce::MemoryInputStream mi(mb, false); juce::GZIPDecompressorInputStream gz(mi); return gz.readString(); }

void DigivertProcessor::captureIfChanged(bool force) {
    const juce::ScopedTryLock l(stateLock); if (!l.isLocked()) return;
    const auto h = stateHash();
    if (historyPos < 0) { history.clear(); history.push_back(zipState(stateString())); historyPos = 0; baseline = h; return; }
    if (h == baseline) { steadyTicks = 0; return; }
    if (h != pendingHash) { pendingHash = h; steadyTicks = 0; if (!force) return; }
    if (!force && (++steadyTicks < 2 || juce::ModifierKeys::currentModifiers.isAnyMouseButtonDown())) return;
    if (!userActivity && !force) { history[(size_t)historyPos] = zipState(stateString()); baseline = h; return; }   // host automation / playback: update the current step only
    history.resize((size_t)historyPos + 1); history.push_back(zipState(stateString()));
    if (history.size() > 500) history.erase(history.begin());
    historyPos = (int)history.size() - 1; baseline = h; userActivity = false; steadyTicks = 0;
}

void DigivertProcessor::undo() { const juce::ScopedLock l(stateLock); captureIfChanged(true); if (historyPos <= 0) return; --historyPos; applyStateString(unzipState(history[(size_t)historyPos]), false); baseline = stateHash(); }
void DigivertProcessor::redo() { const juce::ScopedLock l(stateLock); captureIfChanged(true); if (historyPos + 1 >= (int)history.size()) return; ++historyPos; applyStateString(unzipState(history[(size_t)historyPos]), false); baseline = stateHash(); }

void DigivertProcessor::timerCallback() {
    {   const juce::ScopedTryLock l(stateLock);
        if (l.isLocked()) {
            takeHostSwing();
            syncFromAudio();
            if (engine.seqMode.load() == 0 && uiMode != MODE_PATTERN) uiMode = MODE_PATTERN;   // a program change left chain/song mode
            const int st = asState.load(); if (st == AS_DONE) asFinish();
        } }
    if (++tick % 2 == 0) captureIfChanged(false);
    { const juce::ScopedTryLock l(stateLock); if (l.isLocked()) engine.collectGarbage(); }
}

juce::AudioProcessorEditor* DigivertProcessor::createEditor() { return new DigivertEditor(*this); }
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter() { return new DigivertProcessor(); }
