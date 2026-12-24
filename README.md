# Digivert

One plugin that works like a Digitakt II and a Tonverk together (own name and look; no Elektron samples, firmware or artwork).
Feature map: https://claude.ai/artifact/RaDm9hCppWD5Z9fUdm2e2S

## Stage 5.2: instrument editor, Recorder, transforms and track tools (built around owners' complaints)
- **Instrument editor** (SRC > last page > EDIT INSTRUMENT, for Multi Player and Subtracks): pick a subtrack or zone, velocity layers drawn as a bar with their numbers (up to 16, drag the borders, VEL LO / VEL HI, SPLIT EVENLY), round robins with LEVEL and TUNE per sample, RR mode, ADD SAMPLES / ADD AS LAYERS, drop files on a subtrack box, NEW EMPTY KIT, LOAD SFZ / FOLDER into one subtrack (layers and round robins come along), FOLLOW KEY, LOOP ON RELEASE, EXPORT SFZ.
- **Zoomable waveform** with START / END / LOOP markers, SNAP TO ZERO, crossfade, and AUTO LOOP (finds a loop on whole periods near the end).
- Subtracks keep **per-step sample locks**, and SROUT has an **FX 1** only option.
- **Recorder** (SAMPLER > RECORDER): input stereo / L / R / mono sum, the mix, any track or bus; length in steps or MAX; start at once, on THRESHOLD (the meter and the trigger read the same signal, so the line is exact) or on FL's play; NORMALIZE is optional; zoomable trim; save to the track, a subtrack, a wavetable or the pool.
- **Auto Sampler**: each note lined up on its own onset (fixes notes starting late), silent notes reported, NORMALIZE (same gain for every take) and AUTO LOOP options.
- **Transforms** (TRANSFORM, page or whole track): random velocity in a range, ramps, accents, random octave, humanize, random probability, shift, reverse, reset, clear locks.
- **Knob right-click**: lock the value on every trig of the page or track, clear that knob's locks, reset. **Track right-click**: copy, paste, swap with another track (every pattern), clear.
- Comb filter FREQ shows the note it rings at, and Ctrl-drag snaps it to octaves of C.

## Stage 5.1: from Elektron's OS 1.5 / Wavefinder / Subtracks / sampling videos and Digitakt II OS 1.10
- Track SETUP > CONTROLS (Tonverk 11.1.13-18): key tracking, velocity (per subtrack on Subtracks), pitch bend, aftertouch, mod wheel (CC 1), breath (CC 2), each with 4 destinations and bipolar depth. PB.DEP (SETUP 2) bends the pitch with FL's pitch bend.
- Digitakt II filter machines (FLTR 2 > FILTER): MULTI-MODE, LOWPASS 4, EQ, COMB-, COMB+, LEGACY.
- Wavefinder oscillator 2 detune now +-24 semitones (the tutorial uses +19).
- MEMORIZE snapshots are saved with the project; right-click a page tab to recall just that page.
- Auto Sampler shows an estimated time and size.

## Stage 5: patterns, songs, arpeggiator, chords, Euclidean, Auto Sampler, presets
- 8 banks x 16 patterns (PTN button). Each pattern keeps its own sounds (every knob of every track) and its own sequence, like the hardware; an empty pattern starts with the sounds you came from. Copy / paste / clear, MEMORIZE / RECALL snapshot, MIDI program change 0-127 picks A01-H16.
- TRANSITION: SEQUENTIAL (at the end of the pattern's CHANGE length), DIRECT JUMP, DIRECT START, TEMP JUMP. Pattern CHANGE (AUTO = longest track) and RESET.
- Chains (up to 64) and 16 songs of up to 256 rows (pattern, label, plays, length, row mutes, END loop/stop). Chains and songs follow FL's timeline, so bar 1 in FL is the start of row 1 and you can jump around. Row tempo isn't used (FL sets the tempo).
- Mutes: M button per track; GLOBAL (every pattern) or PATTERN mode; songs can mute tracks per row.
- Arpeggiator per audio track (TRIG > ARP): TRUE/UP/DOWN/CYCLE/RAND, speed 1/64-1 bar, octave range, note length, arp length with per-step offset and mute (step editor). Works on notes from FL and from the sequencer.
- CHORD / SCALE per pattern: 36 scales, GUIDE off/light/snap/filter, CHORD mode with chord types (chromatic) or diatonic shapes. Applies to notes from FL and to step NOTE values.
- Euclidean mode per track (TRIG > EUCLID, Digitakt II): PL1, PL2, OR/XOR/AND/SUB, rotations, track rotation; MAKE TRIGS turns it into normal trigs.
- Track presets: PRESET loads factory sounds (drums, bass, lead, keys, pad, arp; level-matched within 1.7 dB, hats a little lower) or your own; SAVE writes Documents/Digivert/Presets/<style>/<name>.dvpreset.
- Auto Sampler: plays notes over MIDI out to another instrument and records them back through Digivert's audio input (off unless the host turns it on), measures latency and release with a test note, writes WAVs + SFZ to Documents/Digivert/Auto Sampler and loads them as a Multi Player instrument.
- Chord types beyond MAJ/MIN/MIN7/MAJ7/DIM, the diatonic shapes beyond 1-3-5/1-3-5-7, and the arp speed/offset ranges are our own choices: Elektron's manual doesn't list them.

## Stage 4: FX library, send chain, master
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

## Host automation
Every knob is a host parameter (FL Studio's "Last tweaked", automation clips). `source/HostParams.h` exposes the engine's own values, so patterns, presets and projects keep their format. The 8 x 8 subtracks share 128 slots: a subtrack knob takes one the first time it is turned, and right-click frees it. Step locks and the pattern grid are not host parameters. `testAutomation` in `tests/PluginTest.cpp` visits every page and fails if a knob is missing.
