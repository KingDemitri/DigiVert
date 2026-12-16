// Digivert — per-track parameter table (one place: ranges, defaults, pages, help).
// Values are kept in "Elektron units" (mostly 0..127, bipolar -64..63) so the UI reads like the hardware.
#pragma once
#include <cstdint>

namespace dv {

enum P : int {
    // TRIG page defaults (saved with the pattern on the hardware; here with the track)
    NOTE, VEL, LEN, PROB, PORT, PTIM,
    // SRC (Single Player / Oneshot)
    TUNE, PLAY, XFAD, SLEV, STRT, LSTR, LEND, ENDP,
    // FLTR 1 + 2
    FATK, FDEC, FSUS, FREL, FREQ, RESO, FTYP, FENV, FDEL, KEYT, BASE, WDTH,
    // AMP
    AATK, AHLD, ADEC, ASUS, AREL, OVER, PAN, VOL,
    // FX routing + Digitakt extras
    SND1, SND2, SND3, ROUT, BR, SRR, FX1T, FX2T,
    F1A, F1B, F1C, F1D, F1E, F1F, F1G, F1H,
    F2A, F2B, F2C, F2D, F2E, F2F, F2G, F2H,
    // MOD: voice LFO 1, voice LFO 2, mod envelope
    L1SPD, L1MUL, L1FAD, L1DST, L1WAV, L1SPH, L1MOD, L1DEP,
    L2SPD, L2MUL, L2FAD, L2DST, L2WAV, L2SPH, L2MOD, L2DEP,
    MATK, MDEC, MSUS, MREL, MRST, MDST, MDEP,
    // SETUP
    POLY, PMODE, REUSE, OCT, CHAIN, EMODE, LEVEL, VCURV,
    NUM_P
};

enum Page : uint8_t { PG_TRIG, PG_SRC, PG_FLTR, PG_AMP, PG_FX, PG_MOD, PG_SETUP };

struct ParamDef {
    const char* id; const char* name; float lo, hi, def; uint8_t page; bool discrete; const char* help;
};

// Order MUST match enum P. Append only (saved state stores ids by name, so names must never change).
inline const ParamDef kParams[NUM_P] = {
    {"note","NOTE",0,127,60,PG_TRIG,true,"Default note pitch for trigs on this track. Steps can lock their own note."},
    {"vel","VEL",1,127,100,PG_TRIG,true,"Default velocity for trigs on this track."},
    {"len","LEN",1,128,8,PG_TRIG,true,"Default trig length in eighths of a step (8 = one step). 128 = infinite."},
    {"prob","PROB",0,100,100,PG_TRIG,true,"Chance (percent) that a trig plays. Rolled again every time."},
    {"port","PORT",0,1,0,PG_TRIG,true,"Portamento on/off (only in MONO or MONO LEG play mode)."},
    {"ptim","PTIM",0,127,40,PG_TRIG,false,"Portamento time."},

    {"tune","TUNE",-60,60,0,PG_SRC,false,"Sample pitch in semitones (plus/minus 5 octaves)."},
    {"play","PLAY",0,3,0,PG_SRC,true,"Play mode: forward, reverse, forward loop, reverse loop."},
    {"xfad","XFAD",0,127,0,PG_SRC,false,"Loop crossfade: smooths the jump at the loop point."},
    {"slev","SLEV",0,127,100,PG_SRC,false,"Sample level."},
    {"strt","STRT",0,127,0,PG_SRC,false,"Where the sample starts playing."},
    {"lstr","LSTR",0,127,0,PG_SRC,false,"Loop start: where playback jumps back to in loop modes."},
    {"lend","LEND",0,127,127,PG_SRC,false,"Loop end: where the loop jumps back from."},
    {"endp","END",0,127,127,PG_SRC,false,"Where the sample stops playing."},

    {"fatk","ATK",0,127,0,PG_FLTR,false,"Filter envelope attack."},
    {"fdec","DEC",0,127,64,PG_FLTR,false,"Filter envelope decay."},
    {"fsus","SUS",0,127,127,PG_FLTR,false,"Filter envelope sustain."},
    {"frel","REL",0,127,64,PG_FLTR,false,"Filter envelope release."},
    {"freq","FREQ",0,127,127,PG_FLTR,false,"Filter cutoff."},
    {"reso","RESO",0,127,0,PG_FLTR,false,"Filter resonance: a peak at the cutoff."},
    {"ftyp","TYPE",0,127,0,PG_FLTR,false,"Filter type: morphs low-pass (left) to band-pass (middle) to high-pass (right)."},
    {"fenv","ENV",-64,63,0,PG_FLTR,false,"How much the filter envelope moves the cutoff (negative closes it)."},
    {"fdel","DEL",0,127,0,PG_FLTR,false,"Delay before the filter envelope starts."},
    {"keyt","KEY.T",0,127,0,PG_FLTR,false,"Key tracking: higher notes open the filter more."},
    {"base","BASE",0,127,0,PG_FLTR,false,"Base-width filter: high-pass frequency (0 = off)."},
    {"wdth","WDTH",0,127,127,PG_FLTR,false,"Base-width filter: width above BASE before the low-pass (127 = open)."},

    {"aatk","ATK",0,127,0,PG_AMP,false,"Amp envelope attack."},
    {"ahld","HOLD",0,127,127,PG_AMP,false,"AHD hold time. 127 = NOTE: hold while the trig or key is held."},
    {"adec","DEC",0,127,64,PG_AMP,false,"Amp decay. In AHD mode this is the release after HOLD."},
    {"asus","SUS",0,127,127,PG_AMP,false,"Amp sustain (ADSR mode)."},
    {"arel","REL",0,127,30,PG_AMP,false,"Amp release (ADSR mode)."},
    {"over","OVER",0,127,0,PG_AMP,false,"Overdrive and clipping."},
    {"pan","PAN",-64,63,0,PG_AMP,false,"Stereo position."},
    {"vol","VOL",0,127,100,PG_AMP,false,"Volume. Can be locked per step (unlike track LEVEL)."},

    {"snd1","SND1",0,127,0,PG_FX,false,"Send to send FX 1 (track 13)."},
    {"snd2","SND2",0,127,0,PG_FX,false,"Send to send FX 2 (track 14)."},
    {"snd3","SND3",0,127,0,PG_FX,false,"Send to send FX 3 (track 15)."},
    {"rout","ROUT",0,11,0,PG_FX,true,"Where this track goes: MIX, BUS 1-4, or a separate plugin output (OUT 2-8) for its own FL mixer insert. Can be locked per step."},
    {"br","BR",0,127,0,PG_FX,false,"Bit reduction (Digitakt): 16 bits down to 1."},
    {"srr","SRR",0,127,0,PG_FX,false,"Sample rate reduction (Digitakt)."},
    {"fx1t","FX1",0,7,0,PG_FX,true,"Insert effect 1."},
    {"fx2t","FX2",0,7,0,PG_FX,true,"Insert effect 2."},
    {"f1a","A",0,127,64,PG_FX,false,""},{"f1b","B",0,127,64,PG_FX,false,""},{"f1c","C",0,127,64,PG_FX,false,""},{"f1d","D",0,127,64,PG_FX,false,""},
    {"f1e","E",0,127,64,PG_FX,false,""},{"f1f","F",0,127,64,PG_FX,false,""},{"f1g","G",0,127,64,PG_FX,false,""},{"f1h","H",0,127,64,PG_FX,false,""},
    {"f2a","A",0,127,64,PG_FX,false,""},{"f2b","B",0,127,64,PG_FX,false,""},{"f2c","C",0,127,64,PG_FX,false,""},{"f2d","D",0,127,64,PG_FX,false,""},
    {"f2e","E",0,127,64,PG_FX,false,""},{"f2f","F",0,127,64,PG_FX,false,""},{"f2g","G",0,127,64,PG_FX,false,""},{"f2h","H",0,127,64,PG_FX,false,""},

    {"l1spd","SPD",-64,63,16,PG_MOD,false,"LFO speed. 16 x MULT 8 = one bar. Negative runs backwards."},
    {"l1mul","MULT",0,11,3,PG_MOD,true,"LFO speed multiplier (1 to 2K), synced to tempo."},
    {"l1fad","FADE",-64,63,0,PG_MOD,false,"Negative fades the LFO in, positive fades it out."},
    {"l1dst","DEST",0,NUM_P,0,PG_MOD,true,"What the LFO moves."},
    {"l1wav","WAVE",0,6,0,PG_MOD,true,"Waveform: triangle, sine, square, saw, exponential, ramp, random."},
    {"l1sph","SPH",0,127,0,PG_MOD,false,"Start phase (or slew for the random wave)."},
    {"l1mod","MODE",0,4,1,PG_MOD,true,"FREE runs on, TRIG restarts per note, HOLD freezes on each note, ONE plays one cycle, HALF plays half."},
    {"l1dep","DEP",-64,63,0,PG_MOD,false,"LFO depth and direction."},
    {"l2spd","SPD",-64,63,16,PG_MOD,false,"LFO 2 speed."},
    {"l2mul","MULT",0,11,3,PG_MOD,true,"LFO 2 multiplier."},
    {"l2fad","FADE",-64,63,0,PG_MOD,false,"LFO 2 fade."},
    {"l2dst","DEST",0,NUM_P,0,PG_MOD,true,"What LFO 2 moves (it can move LFO 1)."},
    {"l2wav","WAVE",0,6,0,PG_MOD,true,"LFO 2 waveform."},
    {"l2sph","SPH",0,127,0,PG_MOD,false,"LFO 2 start phase."},
    {"l2mod","MODE",0,4,1,PG_MOD,true,"LFO 2 trig mode."},
    {"l2dep","DEP",-64,63,0,PG_MOD,false,"LFO 2 depth."},
    {"matk","ATK",0,127,0,PG_MOD,false,"Mod envelope attack."},
    {"mdec","DEC",0,127,64,PG_MOD,false,"Mod envelope decay."},
    {"msus","SUS",0,127,0,PG_MOD,false,"Mod envelope sustain."},
    {"mrel","REL",0,127,40,PG_MOD,false,"Mod envelope release."},
    {"mrst","RSET",0,1,0,PG_MOD,true,"Restart the mod envelope from zero on each note."},
    {"mdst","DEST",0,NUM_P,0,PG_MOD,true,"What the mod envelope moves (it can move the LFOs)."},
    {"mdep","DEP",-64,63,0,PG_MOD,false,"Mod envelope depth."},

    {"poly","VOICES",1,8,8,PG_SETUP,true,"Polyphony: 1 behaves like a Digitakt track, 8 like a Tonverk track."},
    {"pmode","PLAY",0,3,0,PG_SETUP,true,"POLY, POLY with one shared LFO, MONO, or MONO LEG (no retrigger while held)."},
    {"reuse","REUSE",0,1,1,PG_SETUP,true,"Same note reuses its voice (cuts it). Off lets repeats stack like a piano."},
    {"oct","OCT",-5,5,0,PG_SETUP,true,"Base octave of the track."},
    {"chain","ORDER",0,5,0,PG_SETUP,true,"Order of overdrive, base-width filter and filter."},
    {"emode","ENV",0,1,1,PG_SETUP,true,"Amp envelope type: AHD or ADSR."},
    {"level","LEVEL",0,127,100,PG_SETUP,false,"Track level (mixer fader)."},
    {"vcurv","VEL>VOL",0,4,2,PG_SETUP,true,"How velocity sets volume: off, log, linear, exponential, exp 2."},
};

// UI pages: each subpage = 8 knobs A..H (-1 = empty)
struct SubPage { const char* title; int knob[8]; };
inline const SubPage kPages[][3] = {
    /*TRIG*/ {{"TRIG", {NOTE, VEL, LEN, PROB, PORT, PTIM, -1, -1}}, {nullptr,{}}, {nullptr,{}}},
    /*SRC*/  {{"SRC 1", {TUNE, PLAY, XFAD, SLEV, STRT, LSTR, LEND, ENDP}}, {nullptr,{}}, {nullptr,{}}},
    /*FLTR*/ {{"FLTR 1", {FATK, FDEC, FSUS, FREL, FREQ, RESO, FTYP, FENV}}, {"FLTR 2", {FDEL, KEYT, BASE, WDTH, -1, -1, -1, -1}}, {nullptr,{}}},
    /*AMP*/  {{"AMP", {AATK, AHLD, ADEC, ASUS, AREL, OVER, PAN, VOL}}, {nullptr,{}}, {nullptr,{}}},
    /*FX*/   {{"FX 1", {F1A, F1B, F1C, F1D, F1E, F1F, F1G, F1H}}, {"FX 2", {F2A, F2B, F2C, F2D, F2E, F2F, F2G, F2H}},
              {"ROUTING", {SND1, SND2, SND3, ROUT, BR, SRR, FX1T, FX2T}}},
    /*MOD*/  {{"LFO 1", {L1SPD, L1MUL, L1FAD, L1DST, L1WAV, L1SPH, L1MOD, L1DEP}}, {"LFO 2", {L2SPD, L2MUL, L2FAD, L2DST, L2WAV, L2SPH, L2MOD, L2DEP}},
              {"MOD ENV", {MATK, MDEC, MSUS, MREL, MRST, MDST, MDEP, -1}}},
    /*SETUP*/{{"SETUP", {POLY, PMODE, REUSE, OCT, CHAIN, EMODE, LEVEL, VCURV}}, {nullptr,{}}, {nullptr,{}}},
};

// ---- insert / send FX machines (stage 1 set; the full Tonverk library lands in stage 4)
enum FxType { FX_BYPASS, FX_CHORUS, FX_DELAY, FX_REVERB, FX_LPF, FX_DEGRADE, FX_COMP, FX_COMB, FX_COUNT };
struct FxDef { const char* name; const char* knob[8]; const char* help; };
inline const FxDef kFx[FX_COUNT] = {
    {"BYPASS", {"","","","","","","",""}, "No effect."},
    {"PANORAMIC CHORUS", {"DEP","SPD","HPF","WDTH","","","","MIX"}, "Widens and moves the sound. DEP depth, SPD speed, HPF keeps lows out, WDTH stereo width."},
    {"SATURATOR DELAY", {"TIME","X","WID","FDBK","HPF","LPF","","MIX"}, "Tempo delay. TIME in 128ths (32 = quarter), X ping-pong (right half = on), WID stereo, FDBK repeats (high = swelling)."},
    {"SUPERVOID REVERB", {"PRE","DEC","FREQ","GAIN","HPF","LPF","","MIX"}, "Reverb. PRE pre-delay, DEC length (127 = infinite), FREQ+GAIN darken the tail, HPF/LPF filter what goes in."},
    {"LOW-PASS FILTER", {"SPD","DEP","SPH","LAG","FREQ","RESO","SPRD",""}, "24 dB low-pass with its own tempo LFO. SPD in steps, LAG offsets left/right, SPRD splits the cutoff."},
    {"DEGRADER", {"BR","OVER","SRR","DROP","RATE","DEP","FREZ","F.TIM"}, "Lo-fi: bits, overdrive, rate reduction, random dropouts, ring mod (RATE/DEP), random stutters (FREZ, length F.TIM)."},
    {"COMPRESSOR", {"THR","ATK","REL","MUP","RAT","","SCF","MIX"}, "Compressor. RAT steps through 1.5 to 20. SCF filters what it listens to (left low-pass = pumping, right high-pass = less pumping). MIX = parallel."},
    {"COMB +/- FILTER", {"SPD","DEP","SPH","DTUN","FREQ","FDBK","LPF","MIX"}, "Tuned metallic resonance. FDBK right = string-like, left = hollow. Can get loud."},
};

inline const char* kRouteNames[12] = {"MIX","BUS 1","BUS 2","BUS 3","BUS 4","OUT 2","OUT 3","OUT 4","OUT 5","OUT 6","OUT 7","OUT 8"};
inline const char* kPlayNames[4] = {"FWD","REV","FWD LOOP","REV LOOP"};
inline const char* kWaveNames[7] = {"TRI","SINE","SQR","SAW","EXP","RAMP","RND"};
inline const char* kLfoModeNames[5] = {"FREE","TRIG","HOLD","ONE","HALF"};
inline const char* kPModeNames[4] = {"POLY","POLY M.LFO","MONO","MONO LEG"};
inline const char* kChainNames[6] = {"OD>BW>FLT","OD>FLT>BW","BW>OD>FLT","BW>FLT>OD","FLT>OD>BW","FLT>BW>OD"};
inline const int kMult[12] = {1,2,4,8,16,32,64,128,256,512,1024,2048};
inline const char* kVcurveNames[5] = {"OFF","LOG","LIN","EXP","EXP 2"};

// Track kinds
enum TrackKind { TK_AUDIO, TK_BUS, TK_SEND, TK_MIX };
inline TrackKind kindOf(int t) { return t < 8 ? TK_AUDIO : t < 12 ? TK_BUS : t < 15 ? TK_SEND : TK_MIX; }
constexpr int NUM_TRACKS = 16, NUM_OUTS = 8, MAX_VOICES = 8, MAX_STEPS = 256, MAX_LOCKS = 12;

} // namespace dv
