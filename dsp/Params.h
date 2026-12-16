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
    // stage 2: machines (appended; ids are saved by name)
    MACH, SLOT, BARS, SEG, SMOD, SLICE, SLEN, GRID, VIBR, VSPD, VFAD, ALGO, SYNC, STRC, SROUT, CHOKE,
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

    {"mach","MACHINE",0,8,0,PG_SRC,true,"Source machine: how this track plays its sample (Single Player, Multi Player, Subtracks, Repitch, Werp, Stretch, Stretcher, Slice, Grid)."},
    {"slot","SAMPLE",0,127,1,PG_SRC,true,"Which sample from the project's sample pool this track plays. Lock it on a step to play a different sample on that step (a sample lock). 0 = off."},
    {"bars","BARS",0,13,4,PG_SRC,true,"How long the sample (start to end) lasts, in bars at the current tempo. The machine speeds it up or slows it down to fit."},
    {"seg","SEG",0,127,64,PG_SRC,false,"Werp segment size: the sample is cut into segments of this size. Higher = bigger, fewer segments (smoother); lower = smaller, buzzier."},
    {"smod","MODE",0,3,0,PG_SRC,true,"Werp segment mode: how each segment plays until the next one starts. FWD once, REV once, FWD LOOP or REV LOOP (loops fill any gap when the sample is slowed down)."},
    {"slice","SLICE",0,64,1,PG_SRC,true,"Which slice plays. NOTE = the played note picks the slice: slice 1 is C1 (MIDI 24, FL calls it C2) and upwards, wrapping after the last slice."},
    {"slen","S.LEN",1,64,1,PG_SRC,true,"How many slices play one after another, starting at SLICE. SLICE 2 with S.LEN 3 plays from the start of slice 2 to the end of slice 4."},
    {"grid","GRID",2,64,16,PG_SRC,true,"Grid machine: how many equal slices the whole sample is cut into. Each cut is moved to the nearest zero crossing so it doesn't click."},
    {"vibr","VIBR",0,127,0,PG_SRC,false,"Vibrato depth (up to one semitone either way)."},
    {"vspd","SPD",0,127,64,PG_SRC,false,"Vibrato speed (about 0.5 to 12 per second)."},
    {"vfad","FADE",-64,63,0,PG_SRC,false,"Vibrato fade: negative fades the vibrato in after the note starts, positive fades it out."},
    {"algo","ALGO",0,2,1,PG_SRC,true,"Stretcher algorithm. RPTCH: changes speed and pitch together (no artefacts, TUNE ignored). BEAT: for drum loops, keeps hits sharp. TONAL: for notes and chords, keeps pitch smooth."},
    {"sync","SYNC",0,256,16,PG_SRC,true,"Stretcher: fit start to end into this many sequencer steps at the current tempo (16 = one bar). OFF = stretch freely with STRC."},
    {"strc","STRC",0,127,106,PG_SRC,false,"Stretcher speed. SYNC OFF: free speed from 1/32x to 2x. SYNC on: steps through x1/8, x1/4, x1/2, x1 and x2 of the synced length."},
    {"srout","S.ROUT",0,3,0,PG_FX,true,"Subtrack routing into the track's insert effects: FX 1+2, FX 2 only, NO FX, or OFF (only what goes to the sends is heard)."},
    {"choke","CHOKE",0,2,0,PG_SETUP,true,"Subtrack choke group A or B: playing one subtrack in a group cuts off the others in that group (like an open and closed hi-hat)."},
};

// UI pages: each subpage = 8 knobs A..H (-1 = empty)
struct SubPage { const char* title; int knob[8]; };
inline const SubPage kPages[][3] = {
    /*TRIG*/ {{"TRIG", {NOTE, VEL, LEN, PROB, PORT, PTIM, -1, -1}}, {nullptr,{}}, {nullptr,{}}},
    /*SRC*/  {{"SRC", {TUNE, PLAY, XFAD, SLOT, STRT, LSTR, LEND, ENDP}}, {"WAVE", {-1, -1, -1, -1, -1, -1, -1, -1}}, {nullptr,{}}},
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

// ---- source machines (stage 2)
enum Machine { M_SINGLE, M_MULTI, M_SUB, M_REPITCH, M_WERP, M_STRETCH, M_STRETCHER, M_SLICE, M_GRID, M_COUNT };
inline const char* kMachNames[M_COUNT] = {"SINGLE PLAYER","MULTI PLAYER","SUBTRACKS","REPITCH","WERP","STRETCH","STRETCHER","SLICE","GRID"};
inline const char* kMachHelp[M_COUNT] = {
    "Single Player: plays one sample forward, reversed or looped, up to 8 voices.",
    "Multi Player: plays a multisampled instrument (key zones, velocity layers, round robin). Load an SFZ file or a folder of samples named by note (for example Piano_C3.wav).",
    "Subtracks: 8 samples on one track, each with its own sequencer lane and its own SRC, FILTER, AMP and MOD settings. SUPER is the lane for the shared effects.",
    "Repitch (Digitakt): fits the sample into BARS by changing its speed, so the pitch follows the tempo. Good for drum loops.",
    "Werp (Digitakt): cuts the sample into segments and plays them at normal speed, spaced out to fit BARS. Slowed down, the gaps or loops give a stuttering, gated stretch.",
    "Stretch (Digitakt): time-stretches the sample to BARS with tiny overlapping grains, so TUNE and tempo are independent.",
    "Stretcher (Tonverk): mono time-stretch with three algorithms (RPTCH, BEAT, TONAL), synced to steps or free.",
    "Slice (Digitakt): plays slices you set yourself (WAVE page: make a grid, with optional transient detection, then drag the markers).",
    "Grid (Digitakt): cuts the sample into GRID equal slices and plays the one SLICE picks (or the played note).",
};
inline const float kBars[14] = {1.0f/16, 1.0f/8, 0.25f, 0.5f, 1, 2, 3, 4, 6, 8, 12, 16, 24, 32};
inline const char* kBarsNames[14] = {"1/16","1/8","1/4","1/2","1","2","3","4","6","8","12","16","24","32"};
inline const char* kSmodNames[4] = {"FWD","REV","FWD LOOP","REV LOOP"};
inline const char* kAlgoNames[3] = {"RPTCH","BEAT","TONAL"};
inline const char* kSroutNames[4] = {"FX 1+2","FX 2","NO FX","OFF"};
inline const char* kChokeNames[3] = {"NONE","A","B"};
inline const char* kRrNames[5] = {"FWD","PING-PONG","REV","RANDOM","RND NO REP"};
constexpr int POOL = 128, NUM_SUB = 8, MAX_SLICES = 64;
// subtrack notes over MIDI (Tonverk): C D E F G A B C from middle C
inline const int kSubNotes[8] = {60, 62, 64, 65, 67, 69, 71, 72};
// Parameters each subtrack keeps for itself (the rest are shared by the whole track = the supertrack)
inline bool perSub(int p) {
    if (p == SND1 || p == SND2 || p == SND3 || p == SROUT || p == CHOKE || p == EMODE) return true;
    if (p == MACH || p == SLOT) return false;
    const int pg = kParams[p].page;
    return pg == PG_TRIG || pg == PG_SRC || pg == PG_FLTR || pg == PG_AMP || pg == PG_MOD;
}
// The 8 SRC-page knobs for each machine (-1 = empty)
inline const int* srcKnobs(int m) {
    static const int k[M_COUNT][8] = {
        /*SINGLE*/   {TUNE, PLAY, XFAD, SLOT, STRT, LSTR, LEND, ENDP},
        /*MULTI*/    {TUNE, -1, -1, SLEV, VIBR, VSPD, VFAD, -1},
        /*SUB*/      {TUNE, PLAY, XFAD, SLEV, STRT, LSTR, LEND, ENDP},
        /*REPITCH*/  {-1, PLAY, -1, SLOT, STRT, ENDP, BARS, SLEV},
        /*WERP*/     {TUNE, PLAY, -1, SLOT, SEG, SMOD, BARS, SLEV},
        /*STRETCH*/  {TUNE, PLAY, -1, SLOT, STRT, ENDP, BARS, SLEV},
        /*STRETCHER*/{TUNE, PLAY, ALGO, SLOT, STRT, ENDP, SYNC, STRC},
        /*SLICE*/    {TUNE, PLAY, XFAD, SLOT, SLICE, SLEN, -1, SLEV},
        /*GRID*/     {TUNE, PLAY, XFAD, SLOT, SLICE, SLEN, GRID, SLEV},
    };
    return k[m < 0 || m >= M_COUNT ? 0 : m];
}

// Track kinds
enum TrackKind { TK_AUDIO, TK_BUS, TK_SEND, TK_MIX };
inline TrackKind kindOf(int t) { return t < 8 ? TK_AUDIO : t < 12 ? TK_BUS : t < 15 ? TK_SEND : TK_MIX; }
constexpr int NUM_TRACKS = 16, NUM_OUTS = 8, MAX_VOICES = 8, MAX_STEPS = 256, MAX_LOCKS = 12;

} // namespace dv
