// Digivert — per-track parameter table (one place: ranges, defaults, pages, help).
// Values are kept in "Elektron units" (mostly 0..127, bipolar -64..63) so the UI reads like the hardware.
#pragma once
#include <algorithm>
#include <cmath>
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
    // stage 3: synth machines (appended)
    DENS, GSIZ, GPOS, SCAN, GSPR, GPAN, GAMT, GDIR, GFAD, GSHP, GMOD,          // Grainer
    LOG, LOF, HIF, HIG, MTYP, FSPR,                                          // machine filter (Grainer, Stretcher) + frequency spread
    O1LV, O1PS, WT1, O1SP, O1AL, O1AP, O1AN,                                 // wavetable osc 1 (Wavefinder) / main osc (Waveswarmer)
    O2DT, O2LV, O2PS, WT2, O2SP, O2AL, O2AP, O2AN,                           // Wavefinder osc 2
    WMIX, WDTN, MOCT, WRTG, AMIX, ADTN, NLEV, NCOL, PHAS, NMOD,              // Waveswarmer
    UNI, UDTN, USPR, OPHS,                                                   // unison + osc phase (TRACK SETUP)
    // stage 4 (appended)
    MOVD,                                                                    // master overdrive (mix track, Digitakt II)
    XL1SPD, XL1MUL, XL1FAD, XL1DST, XL1WAV, XL1SPH, XL1MOD, XL1DEP,          // FX LFO 1 (audio: MOD > FX LFO 1; bus/send/mix: MOD > LFO 1)
    XL2SPD, XL2MUL, XL2FAD, XL2DST, XL2WAV, XL2SPH, XL2MOD, XL2DEP,          // FX LFO 2
    // stage 5 (appended): arpeggiator (Tonverk: part of the preset) and Euclidean sequencer (Digitakt II)
    ARPM, ASPD, ARNG, ANLN, ALEN,
    AO1, AO2, AO3, AO4, AO5, AO6, AO7, AO8, AO9, AO10, AO11, AO12, AO13, AO14, AO15, AO16, AMSK,
    EUC, PL1, PL2, EOP, RO1, RO2, TRO,
    // after stage 5 (appended): Digitakt II filter machines; Tonverk track setup modulation (11.1.12-11.1.18)
    FMACH, PBD,
    KT1D, KT2D, KT3D, KT4D, KT1A, KT2A, KT3A, KT4A,
    VM1D, VM2D, VM3D, VM4D, VM1A, VM2A, VM3A, VM4A,
    PB1D, PB2D, PB3D, PB4D, PB1A, PB2A, PB3A, PB4A,
    AT1D, AT2D, AT3D, AT4D, AT1A, AT2A, AT3A, AT4A,
    MW1D, MW2D, MW3D, MW4D, MW1A, MW2A, MW3A, MW4A,
    BC1D, BC2D, BC3D, BC4D, BC1A, BC2A, BC3A, BC4A,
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
    {"fx1t","FX1",0,23,0,PG_FX,true,"Insert effect 1."},
    {"fx2t","FX2",0,23,0,PG_FX,true,"Insert effect 2."},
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

    {"mach","MACHINE",0,11,0,PG_SRC,true,"Source machine: how this track plays its sample (Single Player, Multi Player, Subtracks, Repitch, Werp, Stretch, Stretcher, Slice, Grid)."},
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
    {"srout","S.ROUT",0,4,0,PG_FX,true,"Subtrack routing into the track's insert effects: FX 1+2, FX 2 only, NO FX, OFF (only what goes to the sends is heard), or FX 1 only (Digivert runs a second copy of FX 1 for it, so it costs a little more CPU)."},
    {"choke","CHOKE",0,2,0,PG_SETUP,true,"Subtrack choke group A or B: playing one subtrack in a group cuts off the others in that group (like an open and closed hi-hat)."},

    {"dens","DENS",0,127,64,PG_SRC,false,"Grain density. RAND mode: the chance that each grain plays. SYNC mode: works with SIZE to set how often grains start, as a note value at the project tempo (more density = faster; hold Ctrl or Alt while dragging to snap to steps of 16). OSC mode: how much grains overlap (0 = all together, 64 = about half, 127 = one after another)."},
    {"gsiz","SIZE",0,127,80,PG_SRC,false,"Grain size: how much of the sample each grain plays, from 10 ms (buzzy, tonal) to 2 seconds (whole phrases). In SYNC mode it also sets the rhythm with DENS: a bigger size makes the grains repeat more slowly."},
    {"gpos","POS",0,127,0,PG_SRC,false,"Where in the sample the grains start (0 = the beginning, 127 = the end)."},
    {"scan","SCAN",-64,63,32,PG_SRC,false,"How fast the grain start point moves through the sample, and which way. 32 = normal speed, 8 = a quarter (stretches the sound out), 0 = frozen, negative = backwards. It wraps around at the ends."},
    {"gspr","SPRD",0,127,0,PG_SRC,false,"Position spread: each grain starts somewhere random around POS. 0 = all at POS, 127 = anywhere in the sample."},
    {"gpan","PAN",0,127,0,PG_SRC,false,"Pan spread: places each grain at a random point in the stereo field. 0 = all centred."},
    {"gamt","AMNT",1,8,8,PG_SRC,true,"Grain amount: how many grains each voice can play at once (1 to 8)."},
    {"gdir","DIR",0,100,100,PG_SRC,true,"Direction: the share of grains that play forwards. 100 = all forwards, 0 = all reversed, 50 = half and half at random."},
    {"gfad","FADE",0,127,127,PG_SRC,false,"Window fade: how much of each grain fades in and out. 0 = no fades (clicky, gritty), 127 = the whole grain is faded (smooth). Works with SHAP."},
    {"gshp","SHAP",0,127,64,PG_SRC,false,"Window shape: 0 = quick fade-in and long fade-out (plucky), 64 = even (triangle), 127 = slow fade-in and quick fade-out (sounds reversed)."},
    {"gmod","MODE",0,2,2,PG_SRC,true,"Grain play mode. RAND: grains pop up at random around POS (pads, textures). SYNC: grains start on a tempo grid (rhythmic stutters). OSC: grains overlap evenly for a smooth, continuous sound (stretched vocals, drones)."},
    {"log","LO.G",-64,63,0,PG_FLTR,false,"Low shelf gain: turns up (right) or down (left) everything below LO.F."},
    {"lof","LO.F",0,127,40,PG_FLTR,false,"Low shelf frequency."},
    {"hif","HI.F",0,127,100,PG_FLTR,false,"High shelf frequency."},
    {"hig","HI.G",-64,63,0,PG_FLTR,false,"High shelf gain: turns up (right) or down (left) everything above HI.F."},
    {"mtyp","TYPE",0,7,0,PG_FLTR,true,"Filter type: low-pass 4-pole (steep), low-pass 2-pole, band-pass, high-pass, low-pass with a notch above it, notch, double notch, or off."},
    {"fspr","SPRD",-64,63,0,PG_FLTR,false,"Frequency spread: moves the filter cutoff down in the left channel and up in the right (or the other way when negative), for a wider sound."},
    {"o1lv","LEV",0,127,100,PG_SRC,false,"Level of oscillator 1."},
    {"o1ps","POS",0,127,0,PG_SRC,false,"Wavetable position: which wave of the table plays. Moving it blends smoothly from one wave into the next."},
    {"wt1","TABLE",0,127,1,PG_SRC,true,"Which wavetable from the project's wavetable pool this oscillator plays (0 = off). Lock it on a step to change the table on that step. Slots 1-8 hold the built-in tables; load your own on the WAVE page."},
    {"o1sp","SPD",0,127,64,PG_SRC,false,"Speed of this oscillator's animation (ANIM). One-shot shapes: higher = shorter. Looping shapes, RANDOM and S&H: higher = faster, snapped to beat divisions of the tempo."},
    {"o1al","A.LEV",-64,63,0,PG_SRC,false,"How much the animation moves this oscillator's level (negative turns it down instead of up)."},
    {"o1ap","A.POS",-64,63,0,PG_SRC,false,"How much the animation moves the wavetable position. 0 = only POS plays; positive adds the movement to POS, negative subtracts it."},
    {"o1an","ANIM",0,11,0,PG_SRC,true,"Animation shape: the built-in modulator that moves position and level. Five one-shots that restart on every note (exp down, ramp down, triangle, ramp up, exp up), four tempo-synced loops (ramp down, triangle, square, ramp up), smooth random, sample and hold, or the waveform of the other oscillator's table played slowly as a loop."},
    {"o2dt","DTUN",-24,24,0,PG_SRC,false,"Detune of oscillator 2 against oscillator 1, in semitones (e.g. +7 = a fifth, +19 = a fifth an octave up, 0.15 = 15 cents for beating) (fine values in between are allowed: drag with Shift)."},
    {"o2lv","LEV",0,127,0,PG_SRC,false,"Level of oscillator 2 (0 = off)."},
    {"o2ps","POS",0,127,0,PG_SRC,false,"Wavetable position of oscillator 2."},
    {"wt2","TABLE",0,127,2,PG_SRC,true,"Which wavetable oscillator 2 plays (0 = off). Can be locked per step."},
    {"o2sp","SPD",0,127,64,PG_SRC,false,"Speed of oscillator 2's animation."},
    {"o2al","A.LEV",-64,63,0,PG_SRC,false,"How much the animation moves oscillator 2's level."},
    {"o2ap","A.POS",-64,63,0,PG_SRC,false,"How much the animation moves oscillator 2's wavetable position."},
    {"o2an","ANIM",0,11,0,PG_SRC,true,"Animation shape for oscillator 2 (the last shape uses oscillator 1's table as the loop)."},
    {"wmix","MIX",0,127,64,PG_SRC,false,"Balance between the main oscillator and the six detuned swarm copies. 0 = main only, 127 = about equal."},
    {"wdtn","DTUN",0,127,40,PG_SRC,false,"How far apart the swarm copies are detuned, on the classic supersaw curve: gentle beating for most of the range, then it opens up fast in the last tenth (outer copies about 2 semitones away at 127)."},
    {"moct","M.OCT",-2,0,0,PG_SRC,true,"Drops the main oscillator one or two octaves under the swarm, for weight. The swarm stays where it is."},
    {"wrtg","RTRG",0,3,0,PG_SRC,true,"Which oscillators restart their waveform on each note: OFF (none: every note sounds slightly different), MAIN, SWARM, or ON (all: punchy and identical every time)."},
    {"amix","A.MIX",-64,63,0,PG_SRC,false,"How much the animation moves MIX."},
    {"adtn","A.DTN",-64,63,0,PG_SRC,false,"How much the animation moves DTUN."},
    {"nlev","NLEV",0,127,0,PG_SRC,false,"Noise level: white noise added to the sound."},
    {"ncol","NCOL",-64,63,0,PG_SRC,false,"Noise colour: left darkens the noise with a low-pass, right thins it with a high-pass."},
    {"phas","PHAS",0,127,0,PG_SRC,false,"Slow, smooth phase movement of each swarm copy, so the swarm keeps shifting even with little detune."},
    {"nmod","NMOD",0,127,0,PG_SRC,false,"Noise modulation: noise makes the swarm copies drift slightly in pitch, for a looser, more unsteady swarm."},
    {"uni","UNISON",1,8,1,PG_SETUP,true,"Unison: how many voices play each note (1 = off). Works on Single Player, Multi Player, Wavefinder and Waveswarmer. Uses more CPU."},
    {"udtn","U.DTUN",0,127,20,PG_SETUP,false,"How much the unison voices are detuned from each other (up to half a semitone either way)."},
    {"uspr","U.SPRD",0,127,64,PG_SETUP,false,"How far the unison voices are spread across the stereo field."},
    {"ophs","OSC PH",0,1,0,PG_SETUP,true,"Wavefinder oscillator phase. RESET: the waveform starts from the same point on every note (consistent attack). RAND: it starts at a random point, so repeated notes vary slightly."},
    {"movd","MOVD",0,127,0,PG_FX,false,"Master overdrive (Digitakt II): drives the whole mix after the mix track's effect. 0 = off. Low values add warmth, high values crunch."},
    {"xl1spd","SPD",-64,63,16,PG_MOD,false,"FX LFO speed. 16 x MULT 8 = one bar. Negative runs backwards."},
    {"xl1mul","MULT",0,11,3,PG_MOD,true,"FX LFO speed multiplier (1 to 2K), synced to tempo."},
    {"xl1fad","FADE",-64,63,0,PG_MOD,false,"Negative fades the FX LFO in, positive fades it out (from each note)."},
    {"xl1dst","DEST",0,19,0,PG_MOD,true,"What this FX LFO moves: a knob of FX 1 or FX 2, or a send level."},
    {"xl1wav","WAVE",0,6,0,PG_MOD,true,"Waveform: triangle, sine, square, saw, exponential, ramp, random."},
    {"xl1sph","SPH",0,127,0,PG_MOD,false,"Start phase (or slew for the random wave)."},
    {"xl1mod","MODE",0,4,1,PG_MOD,true,"FREE runs on, TRIG restarts per note, HOLD freezes on each note, ONE plays one cycle, HALF plays half."},
    {"xl1dep","DEP",-64,63,0,PG_MOD,false,"FX LFO depth and direction (63 sweeps the whole knob range)."},
    {"xl2spd","SPD",-64,63,16,PG_MOD,false,"FX LFO 2 speed."},
    {"xl2mul","MULT",0,11,3,PG_MOD,true,"FX LFO 2 multiplier."},
    {"xl2fad","FADE",-64,63,0,PG_MOD,false,"FX LFO 2 fade."},
    {"xl2dst","DEST",0,21,0,PG_MOD,true,"What FX LFO 2 moves: an FX knob, a send level, or FX LFO 1's speed or depth."},
    {"xl2wav","WAVE",0,6,0,PG_MOD,true,"FX LFO 2 waveform."},
    {"xl2sph","SPH",0,127,0,PG_MOD,false,"FX LFO 2 start phase."},
    {"xl2mod","MODE",0,4,1,PG_MOD,true,"FX LFO 2 trig mode."},
    {"xl2dep","DEP",-64,63,0,PG_MOD,false,"FX LFO 2 depth."},
    {"arpm","ARP",0,5,0,PG_TRIG,true,"Arpeggiator: OFF, TRUE (notes in the order you play them), UP, DOWN, CYCLE (up then down) or RAND. Held notes and chords from FL's piano roll and from the sequencer are arpeggiated."},
    {"aspd","SPD",0,9,3,PG_TRIG,true,"Arpeggiator speed, synced to the tempo and the track speed: 1/64 to 1 bar."},
    {"arng","RANGE",1,4,1,PG_TRIG,true,"Octave range: after each pass through the notes the arpeggio moves up an octave, until it has covered this many octaves, then starts again."},
    {"anln","N.LEN",1,128,6,PG_TRIG,true,"Length of each arpeggiated note, in eighths of a step (8 = one step). 128 = holds until the next note."},
    {"alen","A.LEN",1,16,16,PG_TRIG,true,"Arpeggio length: how many arpeggiator steps (with their own offset and on/off) before the step pattern starts again. The editor below sets each step."},
    {"ao1","OFS1",-24,24,0,PG_TRIG,true,"Arpeggiator step 1: transposes the note this step plays, in semitones."},
    {"ao2","OFS2",-24,24,0,PG_TRIG,true,"Arpeggiator step 2: transposes the note this step plays, in semitones."},
    {"ao3","OFS3",-24,24,0,PG_TRIG,true,"Arpeggiator step 3: transposes the note this step plays, in semitones."},
    {"ao4","OFS4",-24,24,0,PG_TRIG,true,"Arpeggiator step 4: transposes the note this step plays, in semitones."},
    {"ao5","OFS5",-24,24,0,PG_TRIG,true,"Arpeggiator step 5: transposes the note this step plays, in semitones."},
    {"ao6","OFS6",-24,24,0,PG_TRIG,true,"Arpeggiator step 6: transposes the note this step plays, in semitones."},
    {"ao7","OFS7",-24,24,0,PG_TRIG,true,"Arpeggiator step 7: transposes the note this step plays, in semitones."},
    {"ao8","OFS8",-24,24,0,PG_TRIG,true,"Arpeggiator step 8: transposes the note this step plays, in semitones."},
    {"ao9","OFS9",-24,24,0,PG_TRIG,true,"Arpeggiator step 9: transposes the note this step plays, in semitones."},
    {"ao10","OFS10",-24,24,0,PG_TRIG,true,"Arpeggiator step 10: transposes the note this step plays, in semitones."},
    {"ao11","OFS11",-24,24,0,PG_TRIG,true,"Arpeggiator step 11: transposes the note this step plays, in semitones."},
    {"ao12","OFS12",-24,24,0,PG_TRIG,true,"Arpeggiator step 12: transposes the note this step plays, in semitones."},
    {"ao13","OFS13",-24,24,0,PG_TRIG,true,"Arpeggiator step 13: transposes the note this step plays, in semitones."},
    {"ao14","OFS14",-24,24,0,PG_TRIG,true,"Arpeggiator step 14: transposes the note this step plays, in semitones."},
    {"ao15","OFS15",-24,24,0,PG_TRIG,true,"Arpeggiator step 15: transposes the note this step plays, in semitones."},
    {"ao16","OFS16",-24,24,0,PG_TRIG,true,"Arpeggiator step 16: transposes the note this step plays, in semitones."},
    {"amsk","MUTES",0,65535,0,PG_TRIG,true,"Which arpeggiator steps are muted (set in the step editor under the knobs)."},
    {"euc","EUC",0,1,0,PG_TRIG,true,"Euclidean mode (Digitakt II): two pulse generators spread trigs as evenly as possible over the track length. Your own trigs are hidden while it is on and come back when you turn it off. You can still lock settings on the generated trigs."},
    {"pl1","PL1",0,64,4,PG_TRIG,true,"Pulse generator 1: how many trigs it spreads over the track."},
    {"pl2","PL2",0,64,0,PG_TRIG,true,"Pulse generator 2: how many trigs it spreads over the track."},
    {"eop","OP",0,3,0,PG_TRIG,true,"How the two generators combine: OR (all trigs of both), XOR (both, except where they land on the same step), AND (only where both land), SUB (generator 1 minus generator 2)."},
    {"ro1","RO1",-64,63,0,PG_TRIG,true,"Rotates generator 1's trigs later (positive) or earlier (negative)."},
    {"ro2","RO2",-64,63,0,PG_TRIG,true,"Rotates generator 2's trigs."},
    {"tro","TRO",-64,63,0,PG_TRIG,true,"Track rotation: rotates the combined trigs of both generators."},
    {"fmach","FILTER",0,5,0,PG_FLTR,true,"Filter machine (Digitakt II): MULTI-MODE (low-pass to band-pass to high-pass), LOWPASS 4 (24 dB), EQ (a bell: RESO becomes GAIN, TYPE becomes Q), COMB- (hollow, tube-like), COMB+ (string-like; RESO becomes FDBK, TYPE becomes LPF in the feedback; can get loud), LEGACY (Digitakt I style: TYPE picks low-pass or high-pass)."},
    {"pbd","PB.DEP",0,24,2,PG_SETUP,true,"Pitch bend depth: how many semitones FL's pitch bend moves the pitch either way."},
    {"kt1d","DEST1",0,NUM_P,0,PG_SETUP,true,"KEY TRACKING: parameter 1 it moves (OFF = none). Key tracking: moves the chosen parameter with the note played, centred on middle C (C5 in FL). Positive = up for higher notes, down for lower. Not on Subtracks."},
    {"kt2d","DEST2",0,NUM_P,0,PG_SETUP,true,"KEY TRACKING: parameter 2 it moves (OFF = none). Key tracking: moves the chosen parameter with the note played, centred on middle C (C5 in FL). Positive = up for higher notes, down for lower. Not on Subtracks."},
    {"kt3d","DEST3",0,NUM_P,0,PG_SETUP,true,"KEY TRACKING: parameter 3 it moves (OFF = none). Key tracking: moves the chosen parameter with the note played, centred on middle C (C5 in FL). Positive = up for higher notes, down for lower. Not on Subtracks."},
    {"kt4d","DEST4",0,NUM_P,0,PG_SETUP,true,"KEY TRACKING: parameter 4 it moves (OFF = none). Key tracking: moves the chosen parameter with the note played, centred on middle C (C5 in FL). Positive = up for higher notes, down for lower. Not on Subtracks."},
    {"kt1a","DEP1",-64,63,0,PG_SETUP,false,"KEY TRACKING: how far parameter 1 moves, either way. Key tracking: moves the chosen parameter with the note played, centred on middle C (C5 in FL). Positive = up for higher notes, down for lower. Not on Subtracks."},
    {"kt2a","DEP2",-64,63,0,PG_SETUP,false,"KEY TRACKING: how far parameter 2 moves, either way. Key tracking: moves the chosen parameter with the note played, centred on middle C (C5 in FL). Positive = up for higher notes, down for lower. Not on Subtracks."},
    {"kt3a","DEP3",-64,63,0,PG_SETUP,false,"KEY TRACKING: how far parameter 3 moves, either way. Key tracking: moves the chosen parameter with the note played, centred on middle C (C5 in FL). Positive = up for higher notes, down for lower. Not on Subtracks."},
    {"kt4a","DEP4",-64,63,0,PG_SETUP,false,"KEY TRACKING: how far parameter 4 moves, either way. Key tracking: moves the chosen parameter with the note played, centred on middle C (C5 in FL). Positive = up for higher notes, down for lower. Not on Subtracks."},
    {"vm1d","DEST1",0,NUM_P,0,PG_SETUP,true,"VELOCITY: parameter 1 it moves (OFF = none). Velocity modulation: moves the chosen parameter with how hard the note is played (the trig's VEL, or the velocity from FL). On Subtracks each subtrack has its own."},
    {"vm2d","DEST2",0,NUM_P,0,PG_SETUP,true,"VELOCITY: parameter 2 it moves (OFF = none). Velocity modulation: moves the chosen parameter with how hard the note is played (the trig's VEL, or the velocity from FL). On Subtracks each subtrack has its own."},
    {"vm3d","DEST3",0,NUM_P,0,PG_SETUP,true,"VELOCITY: parameter 3 it moves (OFF = none). Velocity modulation: moves the chosen parameter with how hard the note is played (the trig's VEL, or the velocity from FL). On Subtracks each subtrack has its own."},
    {"vm4d","DEST4",0,NUM_P,0,PG_SETUP,true,"VELOCITY: parameter 4 it moves (OFF = none). Velocity modulation: moves the chosen parameter with how hard the note is played (the trig's VEL, or the velocity from FL). On Subtracks each subtrack has its own."},
    {"vm1a","DEP1",-64,63,0,PG_SETUP,false,"VELOCITY: how far parameter 1 moves, either way. Velocity modulation: moves the chosen parameter with how hard the note is played (the trig's VEL, or the velocity from FL). On Subtracks each subtrack has its own."},
    {"vm2a","DEP2",-64,63,0,PG_SETUP,false,"VELOCITY: how far parameter 2 moves, either way. Velocity modulation: moves the chosen parameter with how hard the note is played (the trig's VEL, or the velocity from FL). On Subtracks each subtrack has its own."},
    {"vm3a","DEP3",-64,63,0,PG_SETUP,false,"VELOCITY: how far parameter 3 moves, either way. Velocity modulation: moves the chosen parameter with how hard the note is played (the trig's VEL, or the velocity from FL). On Subtracks each subtrack has its own."},
    {"vm4a","DEP4",-64,63,0,PG_SETUP,false,"VELOCITY: how far parameter 4 moves, either way. Velocity modulation: moves the chosen parameter with how hard the note is played (the trig's VEL, or the velocity from FL). On Subtracks each subtrack has its own."},
    {"pb1d","DEST1",0,NUM_P,0,PG_SETUP,true,"PITCH BEND: parameter 1 it moves (OFF = none). Pitch bend: moves the chosen parameter with FL's pitch bend (up and down)."},
    {"pb2d","DEST2",0,NUM_P,0,PG_SETUP,true,"PITCH BEND: parameter 2 it moves (OFF = none). Pitch bend: moves the chosen parameter with FL's pitch bend (up and down)."},
    {"pb3d","DEST3",0,NUM_P,0,PG_SETUP,true,"PITCH BEND: parameter 3 it moves (OFF = none). Pitch bend: moves the chosen parameter with FL's pitch bend (up and down)."},
    {"pb4d","DEST4",0,NUM_P,0,PG_SETUP,true,"PITCH BEND: parameter 4 it moves (OFF = none). Pitch bend: moves the chosen parameter with FL's pitch bend (up and down)."},
    {"pb1a","DEP1",-64,63,0,PG_SETUP,false,"PITCH BEND: how far parameter 1 moves, either way. Pitch bend: moves the chosen parameter with FL's pitch bend (up and down)."},
    {"pb2a","DEP2",-64,63,0,PG_SETUP,false,"PITCH BEND: how far parameter 2 moves, either way. Pitch bend: moves the chosen parameter with FL's pitch bend (up and down)."},
    {"pb3a","DEP3",-64,63,0,PG_SETUP,false,"PITCH BEND: how far parameter 3 moves, either way. Pitch bend: moves the chosen parameter with FL's pitch bend (up and down)."},
    {"pb4a","DEP4",-64,63,0,PG_SETUP,false,"PITCH BEND: how far parameter 4 moves, either way. Pitch bend: moves the chosen parameter with FL's pitch bend (up and down)."},
    {"at1d","DEST1",0,NUM_P,0,PG_SETUP,true,"AFTERTOUCH: parameter 1 it moves (OFF = none). Aftertouch (channel pressure) from FL moves the chosen parameter."},
    {"at2d","DEST2",0,NUM_P,0,PG_SETUP,true,"AFTERTOUCH: parameter 2 it moves (OFF = none). Aftertouch (channel pressure) from FL moves the chosen parameter."},
    {"at3d","DEST3",0,NUM_P,0,PG_SETUP,true,"AFTERTOUCH: parameter 3 it moves (OFF = none). Aftertouch (channel pressure) from FL moves the chosen parameter."},
    {"at4d","DEST4",0,NUM_P,0,PG_SETUP,true,"AFTERTOUCH: parameter 4 it moves (OFF = none). Aftertouch (channel pressure) from FL moves the chosen parameter."},
    {"at1a","DEP1",-64,63,0,PG_SETUP,false,"AFTERTOUCH: how far parameter 1 moves, either way. Aftertouch (channel pressure) from FL moves the chosen parameter."},
    {"at2a","DEP2",-64,63,0,PG_SETUP,false,"AFTERTOUCH: how far parameter 2 moves, either way. Aftertouch (channel pressure) from FL moves the chosen parameter."},
    {"at3a","DEP3",-64,63,0,PG_SETUP,false,"AFTERTOUCH: how far parameter 3 moves, either way. Aftertouch (channel pressure) from FL moves the chosen parameter."},
    {"at4a","DEP4",-64,63,0,PG_SETUP,false,"AFTERTOUCH: how far parameter 4 moves, either way. Aftertouch (channel pressure) from FL moves the chosen parameter."},
    {"mw1d","DEST1",0,NUM_P,0,PG_SETUP,true,"MOD WHEEL: parameter 1 it moves (OFF = none). Mod wheel (CC 1) from FL moves the chosen parameter."},
    {"mw2d","DEST2",0,NUM_P,0,PG_SETUP,true,"MOD WHEEL: parameter 2 it moves (OFF = none). Mod wheel (CC 1) from FL moves the chosen parameter."},
    {"mw3d","DEST3",0,NUM_P,0,PG_SETUP,true,"MOD WHEEL: parameter 3 it moves (OFF = none). Mod wheel (CC 1) from FL moves the chosen parameter."},
    {"mw4d","DEST4",0,NUM_P,0,PG_SETUP,true,"MOD WHEEL: parameter 4 it moves (OFF = none). Mod wheel (CC 1) from FL moves the chosen parameter."},
    {"mw1a","DEP1",-64,63,0,PG_SETUP,false,"MOD WHEEL: how far parameter 1 moves, either way. Mod wheel (CC 1) from FL moves the chosen parameter."},
    {"mw2a","DEP2",-64,63,0,PG_SETUP,false,"MOD WHEEL: how far parameter 2 moves, either way. Mod wheel (CC 1) from FL moves the chosen parameter."},
    {"mw3a","DEP3",-64,63,0,PG_SETUP,false,"MOD WHEEL: how far parameter 3 moves, either way. Mod wheel (CC 1) from FL moves the chosen parameter."},
    {"mw4a","DEP4",-64,63,0,PG_SETUP,false,"MOD WHEEL: how far parameter 4 moves, either way. Mod wheel (CC 1) from FL moves the chosen parameter."},
    {"bc1d","DEST1",0,NUM_P,0,PG_SETUP,true,"BREATH: parameter 1 it moves (OFF = none). Breath controller (CC 2) from FL moves the chosen parameter."},
    {"bc2d","DEST2",0,NUM_P,0,PG_SETUP,true,"BREATH: parameter 2 it moves (OFF = none). Breath controller (CC 2) from FL moves the chosen parameter."},
    {"bc3d","DEST3",0,NUM_P,0,PG_SETUP,true,"BREATH: parameter 3 it moves (OFF = none). Breath controller (CC 2) from FL moves the chosen parameter."},
    {"bc4d","DEST4",0,NUM_P,0,PG_SETUP,true,"BREATH: parameter 4 it moves (OFF = none). Breath controller (CC 2) from FL moves the chosen parameter."},
    {"bc1a","DEP1",-64,63,0,PG_SETUP,false,"BREATH: how far parameter 1 moves, either way. Breath controller (CC 2) from FL moves the chosen parameter."},
    {"bc2a","DEP2",-64,63,0,PG_SETUP,false,"BREATH: how far parameter 2 moves, either way. Breath controller (CC 2) from FL moves the chosen parameter."},
    {"bc3a","DEP3",-64,63,0,PG_SETUP,false,"BREATH: how far parameter 3 moves, either way. Breath controller (CC 2) from FL moves the chosen parameter."},
    {"bc4a","DEP4",-64,63,0,PG_SETUP,false,"BREATH: how far parameter 4 moves, either way. Breath controller (CC 2) from FL moves the chosen parameter."},
};

// UI pages: each subpage = 8 knobs A..H (-1 = empty)
struct SubPage { const char* title; int knob[8]; };
inline const SubPage kPages[][5] = {
    /*TRIG*/ {{"TRIG", {NOTE, VEL, LEN, PROB, PORT, PTIM, -1, -1}}, {"ARP", {ARPM, ASPD, ARNG, ANLN, ALEN, -1, -1, -1}}, {"EUCLID", {EUC, PL1, PL2, EOP, RO1, RO2, TRO, -1}}},
    /*SRC*/  {{"SRC", {TUNE, PLAY, XFAD, SLOT, STRT, LSTR, LEND, ENDP}}, {"WAVE", {-1, -1, -1, -1, -1, -1, -1, -1}}, {nullptr,{}}},
    /*FLTR*/ {{"FLTR 1", {FATK, FDEC, FSUS, FREL, FREQ, RESO, FTYP, FENV}}, {"FLTR 2", {FDEL, FSPR, KEYT, BASE, WDTH, FMACH, -1, -1}}, {nullptr,{}}},
    /*AMP*/  {{"AMP", {AATK, AHLD, ADEC, ASUS, AREL, OVER, PAN, VOL}}, {nullptr,{}}, {nullptr,{}}},
    /*FX*/   {{"FX 1", {F1A, F1B, F1C, F1D, F1E, F1F, F1G, F1H}}, {"FX 2", {F2A, F2B, F2C, F2D, F2E, F2F, F2G, F2H}},
              {"ROUTING", {SND1, SND2, SND3, ROUT, BR, SRR, FX1T, FX2T}}},
    /*MOD*/  {{"LFO 1", {L1SPD, L1MUL, L1FAD, L1DST, L1WAV, L1SPH, L1MOD, L1DEP}}, {"LFO 2", {L2SPD, L2MUL, L2FAD, L2DST, L2WAV, L2SPH, L2MOD, L2DEP}},
              {"MOD ENV", {MATK, MDEC, MSUS, MREL, MRST, MDST, MDEP, -1}},
              {"FX LFO 1", {XL1SPD, XL1MUL, XL1FAD, XL1DST, XL1WAV, XL1SPH, XL1MOD, XL1DEP}}, {"FX LFO 2", {XL2SPD, XL2MUL, XL2FAD, XL2DST, XL2WAV, XL2SPH, XL2MOD, XL2DEP}}},
    /*SETUP*/{{"SETUP", {POLY, PMODE, REUSE, OCT, CHAIN, EMODE, LEVEL, VCURV}}, {"SETUP 2", {UNI, UDTN, USPR, OPHS, PBD, -1, -1, -1}}, {"CONTROLS", {KT1D, KT2D, KT3D, KT4D, KT1A, KT2A, KT3A, KT4A}}},
};

// ---- insert / send FX machines (stage 1 set; the full Tonverk library lands in stage 4)
// Append only: saved projects store the index.
enum FxType { FX_BYPASS, FX_CHORUS, FX_DELAY, FX_REVERB, FX_LPF, FX_DEGRADE, FX_COMP, FX_COMB,
              FX_CHEQ, FX_CHRONO, FX_DAISY, FX_DIRT, FX_FOLDER, FX_FBANK, FX_WARPER, FX_FLANGER, FX_MMF, FX_PEQ, FX_PHASE98,
              FX_PULSE, FX_RUMSK, FX_STEEL, FX_TRANS, FX_WARBLE, FX_COUNT };
struct FxDef { const char* name; const char* knob[8]; const char* help; float def[8]; };
// Where each effect can go (Tonverk manual, appendix A.3): bit 0 audio-track insert, 1 bus insert, 2 send, 3 mix.
enum { FXL_TRACK = 1, FXL_BUS = 2, FXL_SEND = 4, FXL_MIX = 8 };
inline const int kFxWhere[FX_COUNT] = {
    15, 15, 1|2|4|8, 2|4|8, 1|2|8, 1|2|8, 15, 1|2|8,
    1|2|8, 1|2|8, 15, 1|2|8, 15, 1|2|8, 1|2|8, 1|2|8, 8, 1|2|8, 1|2|8,
    15, 4, 2|4|8, 15, 2|8 };
// Menu order (alphabetical, as on the hardware); the stored value stays the enum index.
inline const int kFxMenu[FX_COUNT] = { FX_BYPASS, FX_CHEQ, FX_CHRONO, FX_COMB, FX_COMP, FX_DAISY, FX_DEGRADE, FX_DIRT, FX_FOLDER, FX_FBANK,
    FX_WARPER, FX_FLANGER, FX_LPF, FX_MMF, FX_CHORUS, FX_PEQ, FX_PHASE98, FX_PULSE, FX_RUMSK, FX_DELAY, FX_STEEL, FX_REVERB, FX_TRANS, FX_WARBLE };
inline const char* kXlDestNames[22] = {"NONE","FX1:A","FX1:B","FX1:C","FX1:D","FX1:E","FX1:F","FX1:G","FX1:H","FX2:A","FX2:B","FX2:C","FX2:D","FX2:E","FX2:F","FX2:G","FX2:H","SEND 1","SEND 2","SEND 3","FXLFO1:SPD","FXLFO1:DEP"};
inline const char* kScsNames[13] = {"SELF","TRK1","TRK2","TRK3","TRK4","TRK5","TRK6","TRK7","TRK8","BUS1","BUS2","BUS3","BUS4"};
inline const char* kPulsePatNames[13] = {"EDIT","1/4","1/8","OFFBEAT","3-3-2","GALLOP","SYNCO","DOTTED","2+1","TRANCE 1","TRANCE 2","BROKEN","RANDOM"};
inline const uint16_t kPulsePats[11] = {0x1111, 0x5555, 0x4444, 0x2492, 0x3333, 0x5A5A, 0x9249, 0x6DB6, 0xEEEE, 0xDBDB, 0xB5AD};
inline const FxDef kFx[FX_COUNT] = {
    {"BYPASS", {"","","","","","","",""}, "No effect.", {0,0,0,0,0,0,0,0}},
    {"PANORAMIC CHORUS", {"DEP","SPD","HPF","WDTH","","","","MIX"}, "Widens and moves the sound. DEP depth, SPD speed, HPF keeps lows out, WDTH stereo width.", {70,30,20,100,0,0,0,64}},
    {"SATURATOR DELAY", {"TIME","X","WID","FDBK","HPF","LPF","","MIX"}, "Tempo delay. TIME in 128ths (32 = quarter), X ping-pong (right half = on), WID stereo, FDBK repeats (high = swelling).", {16,0,64,50,20,110,0,64}},
    {"SUPERVOID REVERB", {"PRE","DEC","FREQ","GAIN","HPF","LPF","","MIX"}, "Reverb. PRE pre-delay, DEC length (127 = infinite), FREQ+GAIN darken the tail, HPF/LPF filter what goes in.", {10,80,90,90,20,110,0,64}},
    {"LOW-PASS FILTER", {"SPD","DEP","SPH","LAG","FREQ","RESO","SPRD",""}, "24 dB low-pass with its own tempo LFO. SPD in steps, LAG offsets left/right, SPRD splits the cutoff.", {64,64,0,0,90,30,64,0}},
    {"DEGRADER", {"BR","OVER","SRR","DROP","RATE","DEP","FREZ","F.TIM"}, "Lo-fi: bits, overdrive, rate reduction, random dropouts, ring mod (RATE/DEP), random stutters (FREZ, length F.TIM).", {0,0,0,0,40,0,0,32}},
    {"COMPRESSOR", {"THR","ATK","REL","MUP","RAT","SCS","SCF","MIX"}, "Compressor. RAT steps through 1.5 to 20. SCS (bus and mix tracks): what it listens to, its own input or another track or bus, for ducking and pumping. SCF filters what it listens to (left low-pass = pumping, right high-pass = less pumping). MIX = parallel.", {90,20,60,0,48,0,64,127}},
    {"COMB +/- FILTER", {"SPD","DEP","SPH","DTUN","FREQ","FDBK","LPF","MIX"}, "Tuned metallic resonance. FDBK right = string-like, left = hollow. Can get loud.", {64,0,0,64,64,90,100,64}},
    {"CHANNEL EQ", {"GAIN1","GAIN2","GAIN3","HPF","FRQ1","FRQ2","FRQ3","LPF"}, "EQ in the order high-pass > low shelf > mid band > high shelf > low-pass. GAIN1-3 boost or cut (centre = flat) at FRQ1-3.", {64,64,64,0,40,70,100,127}},
    {"CHRONO PITCH", {"TUNE","WIN","FDBK","DEP","HPF","LPF","SPD","MIX"}, "Grain pitch shifter. TUNE in semitones (plus/minus 2 octaves, centre = none), WIN grain size (small = grainy), FDBK feeds the shifted sound back in (rising or falling cascades), DEP and SPD add LFO wobble, HPF/LPF filter the wet sound.", {64,64,0,0,0,127,32,64}},
    {"DAISY DELAY", {"DRV","TIME","FDBK","WDTH","MOD","SKEW","FILT","MIX"}, "Stereo delay that evolves. DRV saturates the input, TIME in 128ths (32 = quarter), WDTH spreads input and repeats across the stereo field, MOD wobbles the time, SKEW makes left and right repeat at different rhythms, FILT darkens (left) or thins (right) the repeats.", {0,24,60,90,10,64,64,64}},
    {"DIRTSHAPER", {"DRV","RECT","HPF","LPF","NOIS","N.FRQ","N.RES","MIX"}, "Distortion and grit. RECT blends in a rectified (octave-up, buzzy) version. HPF: left cuts lows before the drive, right after. NOIS ring-modulates noise with the distortion (N.FRQ/N.RES filter that noise).", {40,0,64,127,0,64,0,127}},
    {"FILTER FOLDER", {"IN","HP","FOLD","OUT","FREQ","RESO","TYPE","DIST"}, "Input > high-pass > wavefolder > multimode filter > distortion > output. FOLD adds overtones by folding the wave back on itself. TYPE: LP4, LP2, BP2, HP2, LP-notch, notch 1, notch 2, off.", {64,0,20,64,127,0,0,0}},
    {"FILTERBANK", {"A","B","C","D","E","F","G","H"}, "Eight fixed bands: A low-pass 90 Hz, B-G band-pass 122 Hz to 2.7 kHz, H high-pass 4 kHz. Each knob is that band's level (64 = about flat).", {64,64,64,64,64,64,64,64}},
    {"FREQUENCY WARPER", {"SPD","DEP","SPH","LAG","SHFT","SPRD","SBND","MIX"}, "Frequency shifter (inharmonic, metallic, barber-pole). SHFT how far (centre = none), SPRD offsets left/right, SBND blends to the opposite sideband, SPD/DEP/SPH/LAG drive a built-in LFO.", {32,0,0,0,70,64,0,127}},
    {"INFINITE FLANGER", {"SPD","DEP","TUNE","FDBK","LPF","","",""}, "Flanger that seems to rise (SPD right) or fall (SPD left) forever. DEP intensity, TUNE lowers the delay from flanging to comb to audible echo, FDBK and LPF shape the feedback.", {80,90,0,64,100,0,0,0}},
    {"MULTIMODE FILTER", {"ATK","DEC","SUS","REL","FREQ","RESO","TYPE","ENV"}, "Filter that morphs low-pass > band-pass > high-pass (TYPE), with its own envelope (ATK DEC SUS REL, amount ENV, centre = none) triggered by the track's notes.", {0,64,0,40,80,20,0,64}},
    {"PARAMETRIC EQ", {"GAIN1","GAIN2","GAIN3","Q3","FRQ1","FRQ2","FRQ3","Q2"}, "Low shelf (GAIN1/FRQ1) plus two bands with adjustable width (Q2, Q3). Gains: centre = flat.", {64,64,64,40,40,70,100,40}},
    {"PHASE 98", {"SPD","DEP","SHP","LAG","FREQ","FDBK","STG","MIX"}, "Phaser that blends 4-stage and 6-stage (STG). SHP morphs the LFO from falling ramp to triangle to rising ramp, LAG offsets left/right.", {32,64,64,20,64,60,64,127}},
    {"PULSE GATE", {"ATK","GATE","REL","DEPTH","START","PATT","LEN","SPEED"}, "Trance-style rhythmic gate. PATT picks the gate pattern: EDIT is this track's own pattern (set the 16 steps and their strength in the editor under the knobs), or a preset (RANDOM makes a new one each cycle). LEN its length in steps, SPEED how fast it runs against the tempo. ATK/GATE/REL shape each gate, DEPTH how deep it cuts. START: NOTE restarts on each note, SEQ+NOTE also on play, SEQ+FREE on play and pattern loop.", {2,64,10,127,0,0,16,60}},
    {"RUMSKLANG REVERB", {"PRE","EARLY","DAMP","SIZE","LOWC","HIGHC","",""}, "Big-space reverb for send tracks. EARLY early reflections, DAMP darkens the tail as it fades, SIZE length (about 0.4 to 20 seconds), LOWC/HIGHC filter the reverb.", {10,40,50,64,20,110,0,0}},
    {"STEEL BOX REVERB", {"PRE","FDBK","BRIT","SIZE","LOWC","DIFF","WDTH","MIX"}, "Character reverb in the style of early digital and 90s plate reverbs, with deliberately wide ranges. FDBK decay, BRIT brightness, DIFF smears the input, WDTH stereo width.", {0,80,80,64,10,90,100,64}},
    {"TRANSIENT CTRL", {"ATK","SUS","POS","GATE","BAND","SENS","GAIN","MIX"}, "Shapes punch (ATK) and body (SUS), centre = unchanged. GATE noise gate threshold (0 = off), POS puts it before or after the mix. BAND makes detection listen to lows (left) or highs (right). SENS how strongly it reacts.", {64,64,0,0,64,64,64,127}},
    {"WARBLE", {"SPD","DEP","BASE","WDTH","N.LEV","N.HPF","S.WDTH","MIX"}, "Worn tape: pitch warble (SPD, 0 = random; DEP), band-limited tone (BASE and WDTH set the band), hiss (N.LEV, not affected by MIX; N.HPF), S.WDTH spreads the warble across stereo.", {40,30,10,100,0,64,40,127}},
};

static_assert(FX_COUNT == 24, "append new FX at the end and update fx1t/fx2t ranges");
inline const char* kRouteNames[12] = {"MIX","BUS 1","BUS 2","BUS 3","BUS 4","OUT 2","OUT 3","OUT 4","OUT 5","OUT 6","OUT 7","OUT 8"};
inline const char* kPlayNames[4] = {"FWD","REV","FWD LOOP","REV LOOP"};
inline const char* kWaveNames[7] = {"TRI","SINE","SQR","SAW","EXP","RAMP","RND"};
inline const char* kLfoModeNames[5] = {"FREE","TRIG","HOLD","ONE","HALF"};
inline const char* kPModeNames[4] = {"POLY","POLY M.LFO","MONO","MONO LEG"};
inline const char* kChainNames[6] = {"OD>BW>FLT","OD>FLT>BW","BW>OD>FLT","BW>FLT>OD","FLT>OD>BW","FLT>BW>OD"};
inline const int kMult[12] = {1,2,4,8,16,32,64,128,256,512,1024,2048};
inline const char* kVcurveNames[5] = {"OFF","LOG","LIN","EXP","EXP 2"};

// ---- source machines (stage 2)
enum Machine { M_SINGLE, M_MULTI, M_SUB, M_REPITCH, M_WERP, M_STRETCH, M_STRETCHER, M_SLICE, M_GRID, M_GRAINER, M_WAVEFINDER, M_WAVESWARMER, M_COUNT };
inline const char* kMachNames[M_COUNT] = {"SINGLE PLAYER","MULTI PLAYER","SUBTRACKS","REPITCH","WERP","STRETCH","STRETCHER","SLICE","GRID","GRAINER","WAVEFINDER","WAVESWARMER"};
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
    "Grainer (Tonverk): cuts the sample into tiny grains and plays up to 8 at once per voice, at random, on a tempo grid, or overlapped like an oscillator. Has its own shelf EQ and filter page.",
    "Wavefinder (Tonverk): two wavetable oscillators (OSC 1 and OSC 2 pages), each with its own table, position, level and animation shape.",
    "Waveswarmer (Tonverk): one wavetable oscillator plus a swarm of six detuned copies, with noise, a sub-octave option and an animation shape.",
};
inline bool isWtMachine(int m) { return m == M_WAVEFINDER || m == M_WAVESWARMER; }
inline bool hasMachFilter(int m) { return m == M_GRAINER || m == M_STRETCHER; }
inline bool hasUnison(int m) { return m == M_SINGLE || m == M_MULTI || m == M_WAVEFINDER || m == M_WAVESWARMER; }
inline const char* kGmodNames[3] = {"RAND","SYNC","OSC"};
inline const char* kMtypNames[8] = {"LP 4","LP 2","BP 2","HP 2","LP NOTCH","NOTCH 1","NOTCH 2","OFF"};
inline const char* kAnimNames[12] = {"EXP DN 1","RAMP DN 1","TRI 1","RAMP UP 1","EXP UP 1","RAMP DN","TRI","SQUARE","RAMP UP","RANDOM","S&H","TABLE"};
inline const char* kRtrgNames[4] = {"OFF","MAIN","SWARM","ON"};
// Grainer SYNC divisions, in sequencer steps (16ths) between grains: slow to fast
inline const float kGrainDiv[16] = {16, 12, 8, 6, 4, 3, 2, 1.5f, 1, 0.75f, 0.5f, 1.0f / 3, 0.25f, 1.0f / 6, 0.125f, 1.0f / 16};
// Grainer SYNC: density and size set the division together (Elektron OS 1.1 video): more density = faster,
// bigger size = slower. Each 16 of difference doubles or halves it; FUNC (Ctrl/Alt here) snaps both knobs to steps of 16,
// which lands on straight note values. DENS 16 / SIZE 16 (the manual's "clocked stutters") = 1/16.
inline int grainSyncIdx(float dens, float size) { return std::max(0, std::min(15, 8 + (int)std::lround((dens - size) / 8.0f))); }
inline const char* kGrainDivNames[16] = {"1/1","3/4","1/2","3/8","1/4","3/16","1/8","3/32","1/16","3/64","1/32","1/48","1/64","1/96","1/128","1/256"};
// animation loop lengths, in beats per cycle: slow to fast
inline const float kAnimBeats[18] = {16, 12, 8, 6, 4, 3, 2, 1.5f, 1, 0.75f, 2.0f / 3, 0.5f, 0.375f, 1.0f / 3, 0.25f, 1.0f / 6, 0.125f, 1.0f / 16};
inline const char* kAnimBeatNames[18] = {"4 bars","3 bars","2 bars","6 beats","1 bar","3 beats","2 beats","3/8","1/4","3/16","1/4T","1/8","3/32","1/8T","1/16","1/16T","1/32","1/64"};
inline const float kBars[14] = {1.0f/16, 1.0f/8, 0.25f, 0.5f, 1, 2, 3, 4, 6, 8, 12, 16, 24, 32};
inline const char* kBarsNames[14] = {"1/16","1/8","1/4","1/2","1","2","3","4","6","8","12","16","24","32"};
inline const char* kSmodNames[4] = {"FWD","REV","FWD LOOP","REV LOOP"};
inline const char* kAlgoNames[3] = {"RPTCH","BEAT","TONAL"};
inline const char* kSroutNames[5] = {"FX 1+2","FX 2","NO FX","OFF","FX 1"};   // FX 1 appended (Tonverk users asked for FX 1 alone)
inline const char* kChokeNames[3] = {"NONE","A","B"};
inline const char* kRrNames[5] = {"FWD","PING-PONG","REV","RANDOM","RND NO REP"};
constexpr int WTPOOL = 128, NUM_FACTORY_WT = 8;
constexpr int POOL = 128, NUM_SUB = 8, MAX_SLICES = 64;
// subtrack notes over MIDI (Tonverk): C D E F G A B C from middle C
inline const int kSubNotes[8] = {60, 62, 64, 65, 67, 69, 71, 72};
// Parameters each subtrack keeps for itself (the rest are shared by the whole track = the supertrack)
inline bool perSub(int p) {
    if (p == SND1 || p == SND2 || p == SND3 || p == SROUT || p == CHOKE || p == EMODE) return true;
    if (p >= VM1D && p <= VM4A) return true;                // Tonverk: velocity modulation is set per subtrack
    if (p == MACH || p == SLOT || p >= ARPM) return false;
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
        /*GRAINER*/  {TUNE, DENS, GSIZ, SLOT, GPOS, SCAN, GSPR, GPAN},
        /*WAVEFIND*/ {TUNE, O1LV, O1PS, WT1, O1SP, O1AL, O1AP, O1AN},
        /*WAVESWARM*/{TUNE, WMIX, O1PS, WT1, O1SP, WDTN, O1AP, O1AN},
    };
    return k[m < 0 || m >= M_COUNT ? 0 : m];
}
// second SRC page (synth machines), nullptr = none
inline const int* srcKnobs2(int m) {
    static const int g[8] = {GAMT, GDIR, GFAD, GSHP, GMOD, -1, -1, -1};
    static const int f[8] = {O2DT, O2LV, O2PS, WT2, O2SP, O2AL, O2AP, O2AN};
    static const int w[8] = {MOCT, WRTG, AMIX, ADTN, NLEV, NCOL, PHAS, NMOD};
    return m == M_GRAINER ? g : m == M_WAVEFINDER ? f : m == M_WAVESWARMER ? w : nullptr;
}
// FLTR page for the machines with their own filter (Grainer, Stretcher)
inline const int kMachFltKnobs[8] = {LOG, LOF, HIF, HIG, FREQ, RESO, MTYP, FSPR};

// Track kinds
enum TrackKind { TK_AUDIO, TK_BUS, TK_SEND, TK_MIX };
inline TrackKind kindOf(int t) { return t < 8 ? TK_AUDIO : t < 12 ? TK_BUS : t < 15 ? TK_SEND : TK_MIX; }
constexpr int NUM_TRACKS = 16, NUM_OUTS = 8, MAX_VOICES = 8, MAX_STEPS = 256, MAX_LOCKS = 12;

} // namespace dv
