# Digivert

One plugin that works like a Digitakt II and a Tonverk together (own name and look; no Elektron samples, firmware or artwork).
Feature map: https://claude.ai/artifact/RaDm9hCppWD5Z9fUdm2e2S

## Stage 4 (this build): FX library, send chain, master
- All 23 Tonverk FX machines: Channel EQ, Chrono Pitch, Comb ±, Compressor, Daisy Delay, Degrader, Dirtshaper, Filter Folder, Filterbank, Frequency Warper, Infinite Flanger, Low-pass Filter, Multimode Filter, Panoramic Chorus, Parametric EQ, Phase 98, Pulse Gate, Rumsklang Reverb, Saturator Delay, Steel Box Reverb, Supervoid Reverb, Transient Ctrl, Warble. Each slot lists only the effects the hardware allows there (track, bus, send, mix), in its order; picking one loads its starting settings.
- Digitakt II send chain: a send track can feed the sends after it (chorus > delay > reverb).
- Master overdrive (MOVD) on the mix track, after its effect.
- FX LFOs: audio tracks get FX LFO 1 and 2 (MOD page), bus/send/mix tracks get LFO 1 and 2; they move any FX knob or send level, and LFO 2 can move LFO 1.
- Compressor sidechain source (SCS) on bus and mix tracks: its own input, a track or a bus.
- Pulse Gate pattern editor: 16 steps with a strength each (click, drag, right-click), INIT/FILL/CLEAR/RANDOM/RAMP UP/RAMP DOWN and rotate; PATT = EDIT plays it, or pick one of 12 preset patterns. Saved with the pattern.
- Waveswarmer detune and mix follow the Roland JP-8000 supersaw curves (Szabo 2010), the closest measured reference; Elektron publishes no numbers.

## Stage 3: synth machines
- Grainer: up to 8 grains per voice; RAND / SYNC / OSC modes (SYNC: density and size set the note value together; Ctrl/Alt-drag snaps both to steps of 16); density, size (10 ms-2 s), position, scan, spread, pan, amount, direction, window fade and shape. OSC mode lines grains up so they stay in tune.
- Wavefinder: two wavetable oscillators (OSC 1 / OSC 2 pages), each with table, position, level, animation shape (12) and speed; osc 2 detune; OSC PH reset or random (SETUP 2).
- Waveswarmer: main oscillator + 6 detuned copies, M.OCT, RTRG, noise level/colour/modulation, phase movement, animation on position, mix and detune.
- Grainer and Stretcher have their own FLTR page: low/high shelves, 8 filter types, frequency spread. Sample machines get SPRD on FLTR 2.
- Unison (SETUP 2: voices, detune, spread) for Single Player, Multi Player, Wavefinder and Waveswarmer.
- Wavetable pool: slots 1-8 hold 8 built-in tables; LOAD TABLE reads `_wt<size>` files (`r` suffix = raw); MAKE FROM SAMPLE builds a 64-wave table from any recording. Table locks per step.
- Worst case measured: 64 Waveswarmer voices with 8-voice unison + every FX slot = 20% of one core.

## Stage 2: sample machines
- Machine per audio track (SRC page > MACHINE): Single Player, Multi Player, Subtracks, Repitch, Werp, Stretch, Stretcher (RPTCH/BEAT/TONAL), Slice, Grid.
- Project sample pool (127 slots). SAMPLE picks the slot; lock it on a step for sample locks. LOAD SAMPLE with a step selected makes a sample lock.
- Multi Player: SFZ subset as Tonverk reads it (nearest root zone, velocity layers, round robin FWD/PING-PONG/REV/RANDOM/RANDOM NO REPEAT, lorand/hirand, loops incl. WAV smpl loops), or a folder of note-named files (C4 = MIDI 60). Vibrato depth/speed/fade.
- Subtracks: 8 samples on one track, each with its own lane and SRC/FLTR/AMP/MOD/send settings, routing FX 1+2 / FX 2 / NO FX / OFF, choke groups A/B. SUPER lane for the shared FX. MIDI notes 60 62 64 65 67 69 71 72.
- Slice: slice editor on SRC > WAVE (grid with optional transient detection, drag markers, double-click split, right-click remove, Alt-drag loop point), linear/random slice locks. Grid: 2-64 equal slices on zero crossings. SLICE = NOTE plays slices from C1 (MIDI 24).
- Repitch/Werp/Stretch fit start-end into BARS. Stretcher fits into SYNC steps or runs free 1/32x-2x; BEAT restarts grains on transients, TONAL aligns grains (WSOLA).

## Stage 1
- 16 tracks: 1–8 audio, 9–12 buses, 13–15 send FX (chorus, delay, reverb by default), 16 mix.
- Audio tracks: 1–8 voices (1 = Digitakt-style, 8 = Tonverk-style), Single Player / Oneshot sample playback (fwd, rev, loops with crossfade),
  overdrive + base-width filter + multimode filter in any order, AHD/ADSR amp envelope, filter envelope, 2 voice LFOs, mod envelope,
  bit and sample-rate reduction, portamento, mono/legato, reuse voices.
- Sequencer per track: up to 256 steps, per-track length and speed, note trigs, lock trigs, parameter locks on every knob,
  trig conditions (FILL, PRE, NEI, 1ST, A:B and their opposites), probability, micro timing, retrigs with velocity fade, swing.
- Routing: tracks to MIX, BUS 1–4 or separate outputs (OUT 2–8 for FL mixer inserts), 3 sends per track; routing is lockable per step.
- FX (stage 1 set): Panoramic Chorus, Saturator Delay, Supervoid-style reverb, 24 dB low-pass with LFO, Degrader, Compressor, Comb ±.
- FL piano roll: MIDI channel 1 = track 1 … channel 8 = track 8 (set the note colour/channel in FL).
- ? help on every control, undo/redo (Ctrl+Z, Ctrl+Shift+Z / Ctrl+Y), resizable window.

## Using it in FL Studio
- Load as an instrument. Press play in FL: the built-in pattern plays.
- Click steps to add notes; right-click a step to lock settings for that step.
- Drag samples onto tracks 1–8 (or LOAD SAMPLE).
- Separate outputs: in FL's plugin wrapper, enable the extra outputs and pick a mixer insert for each OUT; then set a track's ROUT to that OUT.

## Next stages
5 patterns/song mode, arpeggiator, chord mode, Euclidean, Auto Sampler, presets.

## Build
`cmake -B build && cmake --build build --target Digivert_VST3` (GitHub Actions builds Windows, macOS and Linux and runs pluginval).
