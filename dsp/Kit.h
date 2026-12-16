// Digivert — tiny built-in synthesized kit so the plugin makes sound on load (the user loads their own samples).
#pragma once
#include "Engine.h"

namespace dv {

inline SamplePtr makeKitSample(int which, double sr = 48000) {
    auto s = std::make_shared<Sample>(); s->sr = sr; Rng r; r.s = 1234u + (uint32_t)which * 77u;
    const int n = (int)(sr * (which == 7 ? 2.5 : which == 3 ? 0.6 : 0.5));
    s->L.resize((size_t)n); s->R.resize((size_t)n);
    double ph = 0; OnePole hp, lp; float bp1 = 0, bp2 = 0;
    for (int i = 0; i < n; ++i) {
        const double t = i / sr; float x = 0;
        switch (which) {
            case 0: { const double f = 45 + 110 * std::exp(-t * 30); ph += f / sr; x = (float)(std::sin(2 * M_PI * ph) * std::exp(-t * 7)); x = std::tanh(x * 1.8f) * 0.8f; break; } // kick
            case 1: { const double f = 185 + 60 * std::exp(-t * 40); ph += f / sr; hp.setHz(1200, (float)sr);
                      x = (float)(std::sin(2 * M_PI * ph) * std::exp(-t * 25) * 0.5 + hp.hp(r.bi()) * std::exp(-t * 14) * 0.6); break; } // snare
            case 2: { hp.setHz(7000, (float)sr); x = hp.hp(r.bi()) * (float)std::exp(-t * 60) * 0.7f; break; } // closed hat
            case 3: { hp.setHz(6500, (float)sr); x = hp.hp(r.bi()) * (float)std::exp(-t * 8) * 0.5f; break; } // open hat
            case 4: { hp.setHz(900, (float)sr); const double env = (std::fmod(t, 0.011) < 0.011 && t < 0.034 ? std::exp(-std::fmod(t, 0.011) * 300) : 0) + (t > 0.03 ? std::exp(-(t - 0.03) * 18) : 0);
                      lp.setHz(3000, (float)sr); x = lp.lp(hp.hp(r.bi())) * (float)env * 0.9f; break; } // clap
            case 5: { const double f = 110 + 50 * std::exp(-t * 20); ph += f / sr; x = (float)(std::sin(2 * M_PI * ph) * std::exp(-t * 9) * 0.8); break; } // tom
            case 6: { ph += 1700 / sr; bp1 += 0.3f * (r.bi() - bp1); x = (float)((std::sin(2 * M_PI * ph) * 0.6 + bp1) * std::exp(-t * 70)); break; } // rim/perc
            default: { // chord pad (C minor 7, saws) for melodic tests
                const double fr[4] = {130.81, 155.56, 196.0, 233.08}; float a = 0;
                for (double f : fr) { const double p = std::fmod(t * f * 1.003, 1.0), q = std::fmod(t * f * 0.997, 1.0); a += (float)(1 - 2 * p + 1 - 2 * q) * 0.08f; }
                lp.setHz(2500, (float)sr); bp2 = lp.lp(a); x = bp2 * (float)std::min(1.0, t * 20) * (float)std::min(1.0, (2.5 - t) * 4); break; }
        }
        s->L[(size_t)i] = x; s->R[(size_t)i] = x;
    }
    analyseSample(*s);
    return s;
}
inline const char* kKitNames[8] = {"Kick", "Snare", "Closed hat", "Open hat", "Clap", "Tom", "Perc", "Chord"};

// A simple starter groove so pressing play does something.
inline void starterPattern(Pattern& p) {
    // reset in place: a Pattern is ~2 MB, so never build a temporary one on the stack
    for (auto& ts : p.t) { ts.length = 16; ts.speed = 4; for (auto& st : ts.steps) st = Step(); }
    for (auto& tr : p.sub) for (auto& lane : tr) for (auto& st : lane) st = Step();
    for (auto& ss : p.slices) ss = SliceSet();
    p.swing = 50;
    for (int s = 0; s < 16; s += 4) p.t[0].steps[s].kind = 1;
    p.t[1].steps[4].kind = 1; p.t[1].steps[12].kind = 1;
    for (int s = 2; s < 16; s += 4) p.t[2].steps[s].kind = 1;
    p.t[2].steps[15].kind = 1; p.t[2].steps[15].rtrg = 1; p.t[2].steps[15].rtim = 12;
}

} // namespace dv
