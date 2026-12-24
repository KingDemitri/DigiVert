#pragma once
// Every knob as a host parameter (FL Studio's "Last tweaked", automation clips, controllers).
// A HostParam holds no value of its own: it is a view of the engine's atomic, so patterns, presets, undo and the project format are unchanged.
#include <JuceHeader.h>
#include "Engine.h"
#include <functional>

namespace dvhost {
using namespace dv;

inline bool isDiscreteP(int p) { return kParams[p].discrete; }
inline float toNorm(int p, float v) { const auto& d = kParams[p]; return d.hi > d.lo ? juce::jlimit(0.0f, 1.0f, (v - d.lo) / (d.hi - d.lo)) : 0.0f; }
inline float fromNorm(int p, float n) { const auto& d = kParams[p]; const float v = d.lo + juce::jlimit(0.0f, 1.0f, n) * (d.hi - d.lo); return d.discrete ? std::round(v) : v; }

// Does this track have this knob at all? (LEVEL is the older "lev" parameter; S.ROUT and CHOKE belong to subtracks.)
inline bool onTrack(int t, int p) {
    const auto k = kindOf(t);
    const bool xl = p >= XL1SPD && p <= XL2DEP;
    if (p == LEVEL) return false;
    if (k == TK_AUDIO) return p != MOVD && p != SROUT && p != CHOKE;
    if (xl || (p >= NOTE && p <= PROB) || (p >= EUC && p <= TRO) || p == FX1T || (p >= F1A && p < F1A + 8)) return true;
    const bool fx2 = p == FX2T || (p >= F2A && p < F2A + 8);
    if (k == TK_BUS) return fx2 || p == SND1 || p == SND2 || p == SND3 || p == ROUT || p == BR || p == SRR;
    if (k == TK_SEND) return p == ROUT || (p == SND2 && t < 13) || (p == SND3 && t < 14);
    return p == MOVD || fx2;
}

// "FLTR ATK", "LFO 1 SPD": kParams names repeat across pages, the host needs them unique
inline juce::String knobName(int p) {
    const juce::String id(kParams[p].id), nm(kParams[p].name);
    static const std::pair<const char*, const char*> pre[] = { {"xl1", "FX LFO 1"}, {"xl2", "FX LFO 2"}, {"l1", "LFO 1"}, {"l2", "LFO 2"}, {"f1", "FX1"}, {"f2", "FX2"},
        {"o1", "OSC 1"}, {"o2", "OSC 2"}, {"kt", "KEY TRACK"}, {"vm", "VELOCITY MOD"}, {"pb", "BEND"}, {"at", "AFTERTOUCH"}, {"mw", "MOD WHEEL"}, {"bc", "BREATH"} };
    if (p == WT1) return "OSC 1 TABLE"; if (p == WT2) return "OSC 2 TABLE";
    if (p == FX1T) return "FX1 TYPE"; if (p == FX2T) return "FX2 TYPE"; if (p == PBD) return "BEND RANGE";
    if (id == "matk" || id == "mdec" || id == "msus" || id == "mrel" || id == "mrst" || id == "mdst" || id == "mdep") return "MOD ENV " + nm;
    if (p == VIBR || p == VSPD || p == VFAD) return "VIBRATO " + nm;
    if (p >= DENS && p <= GMOD) return "GRAIN " + nm;
    if (p == SMOD) return "WERP MODE"; if (p == WDTN) return "SWARM DTUN"; if (p == WMIX) return "SWARM MIX";
    if (p == MTYP) return "MACHINE FLTR TYPE";
    if (p >= ARPM && p <= AMSK) return "ARP " + (p == ARPM ? juce::String("MODE") : nm);
    if (p >= EUC && p <= TRO) return "EUCLID " + (p == EUC ? juce::String("ON") : nm);
    for (auto& [k, v] : pre) if (id.startsWith(k) && id.length() > 2 && (p >= PBD || kParams[p].page == PG_MOD || kParams[p].page == PG_FX || id[0] == 'o') && id != "over" && id != "oct" && id != "ophs") return juce::String(v) + " " + nm;
    static const char* pg[7] = {"TRIG", "SRC", "FLTR", "AMP", "FX", "MOD", "SETUP"};
    return juce::String(pg[kParams[p].page]) + " " + nm;
}
inline juce::String trackName(int t) { return t < 8 ? "T" + juce::String(t + 1) : t < 12 ? "BUS " + juce::String(t - 7) : t < 15 ? "SEND " + juce::String(t - 11) : juce::String("MIX"); }

inline juce::String valueText(int p, float v) {
    const int i = (int)std::lround(v);
    switch (p) {
        case NOTE: return juce::MidiMessage::getMidiNoteName(i, true, true, 4);
        case FREQ: { const float hz = knobHz(v); return hz >= 1000 ? juce::String(hz / 1000.0f, 2) + " kHz" : juce::String((int)std::lround(hz)) + " Hz"; }
        case PLAY: return kPlayNames[juce::jlimit(0, 3, i)];
        case ROUT: return kRouteNames[juce::jlimit(0, 11, i)];
        case FX1T: case FX2T: return kFx[juce::jlimit(0, FX_COUNT - 1, i)].name;
        case MACH: return kMachNames[juce::jlimit(0, M_COUNT - 1, i)];
        case ARPM: return kArpModes[juce::jlimit(0, 5, i)];
        case PORT: case EUC: case REUSE: case MRST: return i ? "ON" : "OFF";
        case PROB: return juce::String(i) + "%";
        default: return isDiscreteP(p) ? juce::String(i) : juce::String(v, 1);
    }
}

class HostParam : public juce::AudioProcessorParameterWithID {
public:
    HostParam(const juce::String& id, const juce::String& nm, float def, int steps) : juce::AudioProcessorParameterWithID(juce::ParameterID{id, 1}, nm), defN(def), numSteps(steps) {}
    std::function<float()> read;                 // normalised; both run on any thread, so atomics only
    std::function<void(float)> write;
    std::function<juce::String(float)> text;     // of a normalised value
    std::function<juce::String()> liveName;
    std::function<float(const juce::String&)> parse;
    float getValue() const override { return read ? read() : 0.0f; }
    void setValue(float n) override { if (write && std::isfinite(n)) write(juce::jlimit(0.0f, 1.0f, n)); }
    float getDefaultValue() const override { return defN; }
    int getNumSteps() const override { return numSteps > 1 ? numSteps : juce::AudioProcessorParameterWithID::getNumSteps(); }
    bool isDiscrete() const override { return numSteps > 1; }
    juce::String getName(int n) const override { return (liveName ? liveName() : name).substring(0, n); }
    juce::String getText(float n, int len) const override { const auto s = text ? text(n) : juce::String(n, 3); return len > 0 ? s.substring(0, len) : s; }
    float getValueForText(const juce::String& s) const override { return parse ? parse(s) : juce::jlimit(0.0f, 1.0f, s.getFloatValue()); }
private:
    float defN; int numSteps;
};

inline float parseText(int p, const juce::String& s) {
    const auto& d = kParams[p];
    if (d.discrete) for (int i = (int)d.lo; i <= (int)d.hi; ++i) if (valueText(p, (float)i).equalsIgnoreCase(s.trim())) return toNorm(p, (float)i);
    if (p == FREQ) { const float want = s.getFloatValue() * (s.containsIgnoreCase("k") ? 1000.0f : 1.0f); float best = 0, bd = 1e9f; for (float v = d.lo; v <= d.hi; v += 0.25f) { const float e = std::fabs(knobHz(v) - want); if (e < bd) { bd = e; best = v; } } return toNorm(p, best); }
    return toNorm(p, juce::jlimit(d.lo, d.hi, s.getFloatValue()));
}
} // namespace dvhost
