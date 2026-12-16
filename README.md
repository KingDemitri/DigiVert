# Digivert

One plugin that works like a Digitakt II and a Tonverk together (own name and look; no Elektron samples, firmware or artwork).
Feature map: https://claude.ai/artifact/RaDm9hCppWD5Z9fUdm2e2S

## Stage 1 (this build)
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
2 sample machines (Repitch, Werp, Stretch, Stretcher, Slice, Grid, Multi Player, Subtracks) · 3 Grainer, Wavefinder, Waveswarmer ·
4 full FX library + Digitakt send cascade + master section · 5 patterns/song mode, arpeggiator, chord mode, Euclidean, Auto Sampler, presets.

## Build
`cmake -B build && cmake --build build --target Digivert_VST3` (GitHub Actions builds Windows, macOS and Linux and runs pluginval).
