# STEM SIIQ

**User manual with pictures: [Docs/manual/MANUAL.md](Docs/manual/MANUAL.md)**

*(formerly Meltdeck)*

Four-deck hot-cue sampler and glitch-FX instrument. One codebase builds:

- **STEM SIIQ.app**: standalone (`build/Meltdeck_artefacts/Release/Standalone/`)
- **STEM SIIQ.vst3** → `~/Library/Audio/Plug-Ins/VST3`
- **STEM SIIQ.component** (AU) → `~/Library/Audio/Plug-Ins/Components`

> **Status: work in progress.** STEM SIIQ is an active project. This repo is an archive of where it stands, updated as it grows.

## Vision
A performance sampler that feels like a piece of glowing hardware out of a manga cockpit: four stacked decks you can slice, glitch, sequence and re-route by hand, built for finger drumming and live resampling rather than mixing.

- **Break any track into a playable kit.** Drop a song and STEM SIIQ splits it into stems, finds the kicks, snares, fills, breaks, bass notes and vocal hits, and lays them out as rows you can sequence, re-pitch and randomize.
- **Glitch as an instrument.** Loop, repeat, stutter, chop, glitch, time-distortion and data-mash effects that stay on the beat and can be played, sequenced or tied to pads.
- **Patch it like a modular.** Drag cables between decks and effects to daisy-chain them, then glue the master with a multiband squash and clipper.
- **Get the sound out fast.** Drag kits, single rows or whole takes straight into a DAW; record any deck or the master in time with the bar.
- **The look is part of the instrument.** Soft emissive light, cel-shaded panels and CRT signal monitors, with swappable themes.

Runs as a standalone Mac app and as a VST3 / AU plugin (JUCE 8, C++).

## Progress
| | |
|---|---|
| **1. First build** (4 decks, hot cues, stem mixer, FX rack) | **2. Meltdown skin** (tempo display, deck FX tabs, per-unit FX targets) |
| ![First build](Docs/progress/01-first-build.png) | ![Meltdown skin](Docs/progress/02-meltdown-skin.png) |
| **3. Sequencer, pads and themes** (step sequencer under every deck, slice pads, laptop keys) | **4. Cockpit layout + Breakdown kit** (stacked decks, KIT tab, pickwhip routing, Squash) |
| ![Sequencer and pads](Docs/progress/03-sequencer-and-pads.png) | ![Cockpit](Docs/progress/04-now-cockpit-kit.png) |
| **5. Now: kit patterns A–D, velocity, 15 rows** (chain, select / copy, Squash band screen) | **6. Now: 9-pad MPC-style mode** (note repeat, REC, full level, MIDI learn) |
| ![Kit patterns](Docs/progress/05-kit-patterns.png) | ![Pad mode](Docs/progress/06-kit-pads.png) |

Themes: [Ink](Docs/progress/theme-ink.png) · [Forest](Docs/progress/theme-forest.png) · [Rainbro](Docs/progress/theme-rainbro.png)

### Done so far
Hot cues and gate cues · beat grid, sync and keylock (Signalsmith Stretch) · on-device stem separation (Demucs / Core ML) · loop, repeat, stutter, chop, glitch, time-distortion and mash effects · per-deck step sequencer and slice pads · 7-unit FX rack with deck targets and FX sequencing · MIDI learn and laptop-keyboard play · bar-synced recording and resampling · Breakdown kit (KIT tab) · drag-out to a DAW (loops as WAV / MP3, MIDI, stems) · crash-safe autosave (on change, safe writes, backups before risky actions, crash restore), SAVE button / Cmd+S, recent sessions, fresh deck · pickwhip routing between decks · Squash multiband compressor and clipper with a band screen · kit patterns A–D with chain · step velocity, hit drag, box select / copy / duplicate · 15 rows by frequency band (sub, kick, mid bass, bassline, snare, clap, perc, melody, vox, adlib, hat, cymbal, unique, fill, break), one slice per row, best slice first, BANDS filter · SUS from stab to 4 bars, real ATK · laptop keys for the kit pads · kit reverse (row or step) · Repeat / Stutter / Chop / Glitch cut the kit too · row FX (reverb, delay, drive, crush, filter, chop, glitch per row) · kit grid FOLLOW, zoom (1 / 2 / 4 bars) and hotkeys · 9-pad MPC-style mode with note repeat and MIDI learn · decks open with a click on the card, volume knob on every compact card · launch grid (1 bar to 1/16) with a START marker and pause-to-start · master play / pause (Space) · undo / redo (Cmd+Z) · drag the art to duplicate a deck · pickwhip duck (3-band sidechain under the target deck) · per-rank kit swing · live frequency-coloured scope with KIT ON · spring squash-and-stretch deck stack · 4 pad banks (tabs you can rename) on keys T Y U / G H J / B N M and 5–8 · drag slices onto pads · pad SLICE LEN · pad REC to steps · split steps / ranks to 1/32 · select and duplicate up to 16 bars · melody phrase slices with NEXT pads · rescan the kit from one stem · CLICK metronome and time signatures (4/4, 3/4, 2/4, 5/4, 6/8, 7/8, 12/8) · steady pad timing and a 128-sample buffer in the app · rank-to-rank duck whips (DK: drag a rank onto the kick or snare to pump it) · 8-band track EQ screen (spectrum, curve, draggable bands you can switch on / off), loop volume, kit volume and FX > LOOP / FX > KIT · sampler (app in, external in, computer audio, master or any deck) with a live scope and WAV drag · launch grid 1/16 to 4 bars, kit plays from the top · Cmd+Space plays only the open deck · Matrix admin (every setting, XML save / load) · source code inside the app · no network code · LOOP / KIT main tabs with the effects in their own group · headless test suite (177 checks).

### Next
- Try drag-out, cable patching and the kit pads by hand (Ableton, a MIDI pad controller) and tune from real use
- Check the new rows (mid bass, adlib, unique) on more tracks with stems
- More look tuning toward the reference art
- Signed / notarized builds and an installer
- Windows build

## Getting the code
JUCE is a submodule, so clone with:
```
git clone --recursive <this repo>
```
(or run `git submodule update --init` after a plain clone). Stem separation needs the htdemucs Core ML model (not in the repo, ~205 MB); see **Stems** below to build it.

## Rebuild
```
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j8
```
Headless tests (engine, stems, FX, UI snapshot):
```
cmake -B build-test -DMELTDECK_TESTS=ON && cmake --build build-test --target MeltdeckTest
build-test/MeltdeckTest_artefacts/Release/MeltdeckTest <audio file> snapshot.png
```


## Recording STEM SIIQ into Ableton (or anything) like a mic
1. In STEM SIIQ click **Virtual Out**, then **Audio I/O...** and choose **BlackHole 2ch** as the output.
   You still hear STEM SIIQ on your normal output (standalone: Options → Audio settings).
2. In Ableton: Preferences → Audio → Input device = BlackHole 2ch (or use an Aggregate Device with your interface).
3. Arm an audio track with that input and record.

The same **Audio I/O** window sets an *input* (mic or audio interface) for recording into a deck.

## Decks
- Load: **Load** button or drag a file onto a deck (wav/aiff/flac/mp3/m4a). The deck shows **Artist – Title** (album beside it) and cover art from the file's tags,
  or from cover.jpg/folder.jpg next to it. Untagged files named `Artist - Title.mp3` are read the same way.
- 8 hot cues per deck: tap an empty pad to set a cue, tap a set pad to play from exactly that marker (on the next beat when playing with QUANT on), shift-click or right-click to clear. **Cue Mode = Gate** plays only while the pad is held.
- **Sync** locks the deck to master BPM using **Smp BPM**, which is estimated when a file loads. Turn Sync off to use **Rate** instead.
- **KEY** (keylock, on by default) changes tempo without changing pitch, using the Signalsmith Stretch phase-vocoder: clean, no grain warble, at any tempo ratio. Its ~100 ms latency is compensated so the deck stays on the beat.
- Deck layout: a tab row (**LOOP · REPEAT · STUTTER · CHOP · GLITCH · TIME · KIT · MORE**; the slice-pad settings are in MORE, the step sequencer is under the waveform). Clicking a tab only **shows** that effect's page (so looking at Loop never resets a running loop). Each page has its own **ON** switch; a tab is lit while its effect is on. Shift-click a tab to switch its effect on/off without leaving the page you're on.
  Beside the tabs: **KEY · REV · QUANT**. Mixer knobs: Volume, Pan, Pitch, **Filter**, Rate (greyed while synced), Jump Grid.
- Per-deck playhead FX: **LOOP**, **REPEAT** (beat repeat with slip), **STUTTER** (retriggers one grid slice: Rate 1/16 … 2 beats, Roll speeds it up while held, Decay fades each hit), **CHOP** (tempo-synced random slice jumps), **GLITCH** (mirrors Chop: Glitch Step/Len/Pos pick where each hit grabs from, Chance rolls each step, modes Stutter/Reverse/Oct Up/Oct Down/Dropout/Jump/Mash, plus a **Mash** knob for data-mashing: smear, bit damage, byte swap, decimate), **TIME DIST** (tape stop, wobble, half time, warp, rewind). **Kit Too** (on the Repeat, Stutter, Chop and Glitch pages, on by default): the effect cuts the kit as well as the track, so the whole deck repeats / stutters / chops / glitches together. Switch it off to keep the kit running straight under the effect.
- **Filter**: one knob. Left of centre is a low-pass (down to 80 Hz), right of centre a high-pass (up to 8 kHz), centre = off.
- **Sequencer (under every waveform)**: the deck's step sequencer, always in view. It runs on the master beat while the deck plays (jumps, loops and effects don't knock it off), 1 to 32 bars long (**Length**), steps of 1/32, 1/16, 1/8 or 1/4 (**Step**).
  - **Lane menu**: **Slices** (each step plays a slice) or one effect lane (Stutter, Repeat, Glitch, Chop, Rev, Mash).
  - **Slices**: where slices come from is set right on the strip: **Range** (how far from cue 1 / the downbeat to take slices, up to 32 bars) and **Space** (how far apart they are). **DICE** scatters slices over the whole pattern: a hit every Space, **Fill** sets how many, mostly the slice that sits at that spot (keeps the groove) with some swapped in from anywhere in the Range.
  - Clicking a step places a slice. **AUTO** (default) places the slice that sits at that step's spot; hit a pad to place that pad instead (the readout shows **PAD n**; click it to go back to AUTO). Drag up/down or scroll on a step to change its slice; click it again (or right-click) to clear. A slice pattern replaces the track; switch on **TRACK** to play it over the track.
  - **REC**: pads, keys and MIDI played while the deck runs are written into the nearest step.
  - The **bar strip** on top is the whole pattern: it always fits the same space, whatever the length. Click a bar to edit it; otherwise the steps follow the playhead.
  - Placing a step switches **SEQ** on. **CLR** clears the lane shown.
  - The **SEQ** tab shows all six effect lanes for the same steps.
- **MENU → User Manual** opens the full manual explaining every control.

## Finger drumming (slice pads)
Switch on **Slices On** (MORE page) on a deck and its pads, MIDI and laptop keys play **slices** of the sample as drum hits.
- **Slice By**: **Grid** (every *Grid* note value, e.g. 1/8, from hot cue 1, or from the grid downbeat if cue 1 is at the very start), **Transients** (detected hits, sample-accurate, from cue 1), **Track** (whole track in equal parts) or **Hot Cues** (your 8 cues are the slices). **Slices**: 4, 8, 16 or 32.
- **Length**: **To Next** (exactly one slice), 1/32 … 2 bars, or **Hold** (One-Shot: the deck plays on from the slice; Gate: plays until you let go).
- **Trigger**: **One-Shot** plays the full length, **Gate** stops when you release the pad/key/note.
- **Hit Quant**: Off (play exactly when you hit, for finger drumming) or 1/32 … 1/4 (hits wait for the next step).
- **Voices**: **Mono** (each hit chokes the last, MPC-style) or **Poly** (hits ring over each other, up to 8).
- **Velocity** (MORE page): hits follow how hard you play.
- Hits are mixed after keylock, so they sound instantly (no keylock delay), at the sample's own tempo with Pitch applied. On a playing deck a hit mutes the track while it sounds and the track carries on underneath (slip), still grid-locked.
- Slice markers are numbered along the bottom of the waveform; the sounding slice lights up and gets its own playhead.
- **MIDI**: channels 2–5 = decks 1–4, note C2 (36) = slice 1 upward, velocity-sensitive, note-off ends Gate hits. On channel 1, the hot-cue notes play slices 1–8 on decks with Slices On.

### Laptop keyboard (KEYS)
Press **KEYS** in the top bar to play from the computer keyboard. Each hand gets a 4×4 grid, bottom row = pads 1–4 (MPC order):
```
left (Keys L deck)     right (Keys R deck)
1 2 3 4   13-16        7 8 9 0   13-16
Q W E R    9-12        U I O P    9-12
A S D F    5-8         J K L ;    5-8
Z X C V    1-4         M , . /    1-4
```
**Keys L / Keys R** choose the deck for each grid. With Slices On, keys play slices 1–16; with it off, keys 1–8 play hot cues. The key letter shows on each pad.
Keys are sent as MIDI notes on channel 16, so **MIDI LEARN** works with them: click a control, press a key. Cmd/Ctrl/Alt shortcuts pass through untouched. In a DAW, click the STEM SIIQ window first (and turn off the host's own computer-keyboard MIDI if it grabs the keys).

## Stems
Tracks split into **Vocals | Drums | Bass (<230 Hz) | Music (230 Hz-20 kHz)** automatically when they load (or press **STEMS**).
Separation is **native and in-process**: the htdemucs network runs through Apple CoreML on the GPU, and STEM SIIQ does the spectrogram and segment blending itself in C++ exactly as Demucs does (output matches Python Demucs to >115 dB). No Python involved.
- About **7× faster than real time**, and **progressive**: it starts at the playhead, so stems are live where you're playing after ~1.5 s while the rest of the track fills in (the button shows `STEMS n%`; parts not yet split play the full mix).
- Everything that isn't vocals or drums is split with a 230 Hz Linkwitz-Riley crossover into Bass and Music.
- Cached: a track you've split before loads its stems instantly.
- The model lives in `~/Library/Application Support/STEM SIIQ/models/htdemucs.mlpackage` (~205 MB). To rebuild it from the Demucs weights:
  `~/Library/Application\ Support/STEM\ SIIQ/venv/bin/python Tools/export_coreml.py ~/Library/Application\ Support/STEM\ SIIQ/models`
- If the model is missing, STEM SIIQ falls back to the older Python Demucs engine below.
Stem files are also written to `~/Music/STEM SIIQ/Stems/<track>/` so you can drag them into Ableton.
**Auto-delete:** stems are deleted 24 hours after they're made by default. Change this under **MENU → Stem auto-delete**: 4, 6, 12 or 24 hours, or never.
Cleanup runs at startup and every 10 minutes. It never touches a separation that's in progress, and a deck keeps the stems it already has loaded.
**MENU → Delete all stems now** clears the folder. MENU also opens the Recordings and Stems folders.
Each deck has a stem mixer (volume knob + mute per stem) that you can map with MIDI.

Python fallback engine / model export tools (already installed on this Mac; ~1 GB):
```
brew install uv
cd ~/Library/Application\ Support/STEM\ SIIQ
uv venv --python 3.11 venv
uv pip install --python venv/bin/python torch==2.5.1 torchaudio==2.5.1 demucs==4.0.1 soundfile "numpy<2" coremltools==9.0
```

## Grid, quantize and tempo
- **Tempo display**: with SYNC on, the big display shows (and drags) the **master** tempo, with the track's own BPM underneath. Switch SYNC off to see and set the track's BPM.
- **M / S** on each deck: mute, solo (only soloed decks are heard).
- **TAKE** (top bar): records the master mix (**Mix**) and every deck with **ARM** lit, each to its own WAV in one folder (`~/Music/STEM SIIQ/Recordings/Take_<date>/Master.wav`, `Deck 1.wav` ...), all sample-aligned and taken after each deck's own FX, mute and solo. Bar Sync starts and stops it on a bar; Format also makes MP3/AAC copies. Files menu: **Show last take**.
- **Stretch** (beside KEY): the deck plays at 1/4x, 1/2x, 3/4x, 1x, 1.5x, 2x or 4x the master tempo and stays grid-locked (1/2x = half time). With KEY on the pitch is kept. Slice hits follow the deck's tempo too: with KEY on they're time-stretched (pitch kept), so a slice always lasts its musical length.
- **Loop scrub**: drag a running loop on the waveform to slide it along the track in beats (same length, still on the beat). A click without dragging still jumps.
- Lengths go up to **32 bars**: Loop, Jump Grid, Chop and Glitch windows.
- **Slices**: **Range** (from cue 1) and **Space** (how far apart) set the slices: Grid = Range / Space slices; Transients = hits within the Range, at least Space apart (up to 64). **Snap** (on by default) starts each transient slice on the nearest 1/16, so chops play in time. Track Cuts sets the count for Slice By: Track.
- **Beat tracking on load**: each track's tempo (to 0.01 BPM) and first downbeat are detected when it loads, so the grid sits on the music and **SYNC** is switched on: the master BPM drives every deck. Fix the odd mis-detection by dragging SMP BPM or pressing GRID on a downbeat.
- **Beat map**: real tracks drift (live drums, old records, DAW tempo automation), so a single BPM can be 25–30 ms off by the end. STEM SIIQ tracks **every beat** of the track and builds a beat map. Loops, quantize, jumps, slices, Stutter/Repeat/Chop/Glitch and the step sequencer all count the track's real beats, and synced playback stretches each beat onto the master beat, so a drifting track plays tight against the master. Steady tracks keep a straight grid. Editing SMP BPM by hand switches back to a straight grid at that tempo; GRID snaps the downbeat to the nearest tracked beat.
- **Loops** start on a grid step (floored to the loop length) and are exactly N of the track's beats long, so they cut on the music and stay locked to the master beat.
- Setting the master BPM by hand switches **Host Tempo** off, so your change is heard even inside a DAW.
- **Loops** of any length (1/16, dotted, 3 beats...) stay locked to the master clock.
- Each deck has a beat grid built from its **SMP BPM** (the big display) and a downbeat anchor. Press **GRID** on a downbeat to line the grid up.
- **Grid lock**: with SYNC and QUANT on (the default), every playing deck is held on the master beat. STEM SIIQ measures each deck's phase against the master all the time and nudges it back (±2% speed, or a de-clicked snap if it's far off), so jumps, cues, glitches and keylock never let it drift. Switch QUANT off to free a deck.
- **QUANT** + **JUMP GRID** (1/32 note ... 4 bars): cues, waveform clicks, slices and play-start snap to the nearest grid step and stay in phase with the master clock. A cue on a stopped deck starts on the next master beat.
- The big BPM display: drag or click to type the sample's BPM, right-click for x2 / half, click **SYNC** to lock to the master. The bottom line shows the tempo the deck actually plays at, green **ON GRID** when it matches the master.
- **CHOP**: Chop Step = slice size, Chop Len = how far from the playhead it cuts from, Chop Pos = where that window sits (<100% behind the playhead, CTR around it, 100%> ahead). The window shows hatched on the waveform.
- **ZOOM** knob next to each waveform: whole track, 32, 16, 8, 4 or 1 bar. The view follows the playhead when zoomed in.

## Knobs
- Each knob shows its value inside it. Click the number to type a value: `128`, `1/4`, `1/8D`, `2 bars`, `50%`, `L30`. Alt-click resets the knob.
- Drag speed matters: move slowly for fine changes, fast for big jumps. Hold Cmd for a plain drag.
- **MAGNET** (top bar): knobs cling to musical values. Lengths snap to 1/64 ... 1/4 ... 1 bar ... 8 bars (plus dotted values), Rate to 0.5x/1x/2x, BPMs to common tempos,
  Pitch to semitones, and amount knobs to 0/25/50/75/100%. Between detents you can still fine-tune. With MAGNET off the ticks stay visible but grey. Hold Shift while dragging to ignore magnets for that one move.

## Waveforms
- Click or drag on a waveform to jump around the track.
- Top half: the full mix coloured by frequency (red = sub/bass, green = vocal/mid range, blue = highs).
- Bottom half: stem layers stacked from the centre outward. Bass is red, drums amber, **vocals always green**, music blue. A muted stem shows as a faint ghost.

## Layout: the deck stack
One deck is **open** as a full console; the other three are slim **cards** above and below it, in deck order. Click a card (or drop a track on it) to open that deck; the stack slides over.
- **Card**: artwork, name, PLAY / STOP, M / S, waveform, the 8 pads, tempo and a mini VIS screen. Everything you need to keep a deck going while you work on another.
- **Open deck**: header (track, LOAD / PLAY / STOP / STEMS / GRID, M / S / ARM, stretch, KEY / REV / QUANT) -> big waveform screen -> pads -> sequencer -> effect tabs and the page for the tab you picked. Artwork, tempo and zoom on the left; the VIS screen, mixer and stem mixer on the right.
- FX rack along the bottom, top bar above, as before.

## Look (Cockpit UI)
Late-80s anime cockpit, drawn in code: slate-blue cel-shaded bezels with heavy ink outlines, hard cast shadows and screentone, specular glints and screws; recessed CRT screens; knobs with a hard light/shadow split and an LCD cap; keys that glow like dash lamps when on; soft bloom on every light.
Each deck has a **VIS** screen (a small one on each card and FX unit) whose science-film graphics loop to what its effects are really doing, on the beat:
- **DNA helix**: Loop / Repeat (turns once per loop or repeat).
- **Posterised heat map** with crosshairs: Distort / Melt; each chop / glitch hit pulls a zoom tile out on a leader line.
- **Cyan wire lattice** with red hit squares: Glitch / Mash (re-grows on every glitch).
- **Neon route map** with red stencil tags and lights running the routes: Time warp / Ping-pong.
- **Warm tunnel** with lamps flying past: Reverb / Freeze (Freeze stops them).
- **Compass**: Pitch (needle = semitones heard).
- **Code table** with a red box stepping on 16ths: Chop / Gate.
- Idle: a slanted STAND BY readout. Always: a sequence string with the current step boxed, red beat LEDs and lime level dashes on the bezels, and a glowing target reticle on whatever you just moved.

### Two skins (MENU > Skin)
- **Cyber City** (dark): the cockpit above. The **SIIIIQ** logo is built from bars in shining chrome, with a glint that sweeps across.
- **Skinny Cream** (daylight): warm cream plates under a rising sun off the top-right corner. Every button, knob and box casts a long shadow away from the sun (its angle follows where the control sits); pressed or lit buttons sit lower and cast a shorter one. Every hard shadow, lit bevel and glint comes from the same sun, so shadows fall down-left. Displays stay dark glass with a sun glint across the top and the top-right corner. The logo is debossed into the plate.
- Buttons and decks use four colours only: red, blue, yellow, green (deck 1 red, 2 blue, 3 green, 4 yellow).
- A sub hit flashes **ラーマ!** (RA-MA!) by the logo.

### Split scope (KIT ON)
The waveform screen splits: the whole track stays on top (ZOOM to ALL, click to jump), and under it a split live scope (2 beats, close up): the kit on the top half, the loop on the bottom half. Each is cut along its centre line, so the two centres meet at the division, where a red laser line runs with a streak that crosses once a beat. When a part comes in after silence (or KIT goes on), when the loop wraps or the kit pattern starts again, it fades in through an ordered dither. The half that is ducked (LOOP / KIT DUCK) is covered in dither, as dense as the duck is deep.

### Kit and loop clock
The kit runs on its track's clock (tempo and beat phase), so the loop and the kit always play together. With SYNC on the track is on the master, so all three share one tempo; with SYNC off (or RATE, pitch, stretch) the kit follows the track.

The old skins (Gonzo, Rainbro, Sewerpunx, Soppy Forest, Ink) are archived: still in the code (`Skin.h`, `SkinFx.h`, `SkinThemes.h`) but not selectable.

## Breakdown (KIT tab)
Every loaded track is cut into labelled hits on 15 rows. Each row is one layer of the track with its own frequency band, and the rows run low to high (rank colours: SUB BASS to CYMBAL run red to bright yellow, MELODY / UNIQUE blue, VOX / ADLIB green, FILL / BREAK grey):

| Row | Band | What goes in it |
|---|---|---|
| SUB BASS | under 80 Hz | bass notes heaviest under 80 Hz (named by note) |
| KICK | 30 Hz – 8 kHz | low end that jumps and dies fast, beats the 200–500 Hz "mud" band, plus beater click (1.2–6 kHz) |
| MID BASS | 80 – 300 Hz | bass notes with the most 80–300 Hz (needs stems) |
| BASSLINE | 30 – 800 Hz | the bass notes left over after SUB and MID BASS |
| SNARE | over 150 Hz | body (150–400 Hz) + crack |
| CLAP | over 400 Hz | no body, all crack (1.2–5 kHz), a few quick bursts (the "flam") |
| PERC | 200 Hz – 8 kHz | the other drum hits |
| MELODY | over 250 Hz | pitched music notes (named by pitch) |
| VOX / ADLIB | over 120 / 150 Hz | long vocal phrases / short shouts (need stems) |
| HAT | over 5 kHz | short air |
| CYMBAL | over 3 kHz | long air |
| UNIQUE · FILL · BREAK | open | one-off sounds · rolls · whole bars |

- **A sound goes in one row only**, so two rows never play the same slice.
- **Slice 1 is the one that stands out most** in its band (with stems: compared with the same band in the full mix), then the next; drum rows put different-sounding hits first.
- **BANDS** (over the knobs): each row plays only its band (24 dB/oct), so SUB is only sub and HAT is only air. Off: full-range slices.
- It runs from the mix first, then again from the stems.

- **Patterns A–D**: click a letter to edit it. While the kit plays, the click cues it: it starts when the playing pattern ends. Right-click a letter to copy it to another letter, clear it, or set its chain count. **CHAIN** plays A → B → C → D, each for its count (0 = skip). Each pattern has its own length (1–32 bars).
- **Steps**: click an empty step to place the row's hit. Click a lit step to clear it. Each step plays its own slice: drag a lit step up / down (**HIT** mode, the default) or scroll on it to pick which slice of the row it plays. **VEL** mode (or Cmd-drag) sets its velocity. The number on a step is its slice; the bar under it is its velocity.
- **Change many steps at once**: draw a SELECT box, then scroll on it or click the row's `<` `>` arrows. Every lit step of that row in the box moves to the next / previous slice.
- **AUDITION**: on = you hear a hit when you place or change it (while the kit is stopped).
- **SELECT** (or shift-drag): draw a box over steps. **COPY** (Cmd+C), **PASTE** at the last clicked step (Cmd+V), **DUP** pastes the box right after itself (Cmd+D), Delete clears it.
- Per row: `< hit >` (the slice new steps use; click the name to hear it), dice **?**, clear **×**, VOL, PIT, **ATK** (left: fade in up to 300 ms, right: transient punch up to +12 dB), **SUS** (the tail: 0 = a sharp STAB, left of centre shortens the tail with a fade, centre = AS CUT, right holds the note from 1/16 up to 4 BARS through the stem), LO / MID / HI, M / S, drag-out.
- **Reverse**: the **◀** button on a row plays all its slices backwards. **Alt-click** a lit step to reverse only that step (a small wedge marks it; step + row = forward again).
- **Row FX** (click **FX** over the knobs; **TONE** goes back): each row has its own **REV** (reverb amount) and **SIZE** (room to hall), **DLY** (tempo echo, the repeats bounce left / right) and **TIME** (1/16 to 1/2), **DRV** (drive), **CRU** (bit / rate crush) and **FLT** (left = low-pass, right = high-pass). Tails ring on after the hit and go into the drag-out WAV.
- **PADS view**: 9 MPC-style pads (pad 1 bottom left). Click high on a pad for a hard hit. Right-click: pick the pad's row and hit. **REC** writes hits into the playing pattern on the nearest 1/16. **NOTE REPEAT** (1/4–1/32) repeats a held pad. **FULL LEVEL** plays every hit at 127. **ERASE** + hold a pad removes its row's steps as they pass. **LEARN MIDI** maps a controller pad; the default is notes 36–44 on channel 10. MIDI pads play the open deck's kit. With **KEYS** on, the laptop plays the pads as they sit on screen: Z X C = pads 1–3, A S D = 4–6, Q W E = 7–9.

Code: `Source/Breakdown.h/.cpp`.

## Routing (pickwhip)
Drag a cable from a deck's **OUT** socket onto another deck to feed it into that deck (its inserts, mute, volume), and chain as many as you like. Drop on the top bar or click the socket for master. Loops are refused. FX units have a socket too: drop it on a deck / the top bar to toggle that target.

## Squash
3-band compressor + soft clipper on the master (8th plate in the FX row): Amount, Low / Mid / High level, Clip. The band screen shows frequency left to right. The two lines are the crossovers (drag them). In each band the bar is the level going in, the dashed line is the threshold set by Amount, and the glow from the top is the gain reduction. The top line reads the threshold, ratio, clip drive and output level.

## Drag-out and export
Drag files straight into a DAW or Finder. They are written to `~/Music/STEM SIIQ/Recordings/Breakdown/`.
- **DRAG LOOP** (LOOP tab, right of the stem knobs): the loop, 1-16 bars from the bar the playhead is in, at the track's own tempo. Dry, with the effects as set (and their SEQ lanes), or with one of Repeat / Stutter / Chop / Glitch / Time printed on. Stem knobs and mutes are in the bounce.
- **DRAG OUT** (kit header) gives what the picker next to it says:
  - **Kit loop · WAV / MP3**: the whole kit, exactly the pattern's length at the master tempo, so it loops.
  - **Kit pattern · MIDI**: one track per row. Drums on channel 10 (GM notes: kick 36, snare 38, clap 39, hat 42, perc 47, cymbal 49), pitched rows at their own note, the others as slice triggers from C3 (slice 1 = C3).
  - **Kit rows · WAV each**: one loop per row that has notes (several files in one drag).
  - **Track loop · WAV / MP3**: the track's own audio, the pattern's length in bars, from the bar the playhead is in, cut on the beat grid.
  - **Track stems loop / whole · WAV**: the four separated stems (vocals, drums, bass, music) for that loop or the whole track.
- Each kit row's arrow: that row alone. **MASTER** (top bar) and **TAKE** (deck header): the files from the last TAKE.
- The deck menu (**▾** next to LOAD, or right-click a deck) has the same exports as **Export to folder**.

## Sessions
- Every run is **saved by itself** (every minute and when you close) to its own file in `~/Music/STEM SIIQ/Sessions/`, once a deck has a track.
- **Autosave is a safety net (always on):** it writes the session within 5 s of a change, through a temporary file that must read back whole before it replaces the old one. Backups go to `Sessions/Backups/<session>/` every 5 minutes and before each risky action (CLEAR, GROOVE, DICE, paste / delete steps, load track, Fresh deck, New / Open session); the newest 40 are kept. **MENU > SESSION > Restore a backup...** After a crash, the next start offers the last autosave. A save while a restored kit rebuilds keeps its patterns.
- **SAVE** (top bar) or **Cmd+S** saves progress now, also with no track loaded; Shift+click or **Shift+Cmd+S** = Save as. The session also saves by itself each minute and on close.
- **Kit grid**: each row's controls sit together on the left (play, name, < slice >, M, S, dice, clear). **FOLLOW** (F) moves the view with the playhead; off, it stays put. **Zoom** (- / =) shows 1, 2 or 4 bars. Hotkeys: Cmd+C / X / V / D, Delete, Esc, [ ] pages; with the mouse on a row M mute, S solo, P or Return play, arrows change the slice (hold Shift for letters while the laptop KEYS are on). A paste past the last bar wraps to bar 1.
- **Row CHOP / GLT** (FX bank): a 1/8–1/32 tempo gate, and random 1/16 glitch repeats, per row.
- **Pause** stops the kit's slices at once; the row FX (reverb, delay) ring for a 1/8 note, then fade out. The next slice on a row always cuts the one before it.
- The sequencer (SEQ) and its REC open off, like the other performance switches.
- **MENU > SESSION**: New session (fresh decks, everything to default; MIDI mappings stay), Save session now, Save session as..., Open session..., **Recent sessions**, Open Sessions folder. Opening a session keeps saving into that file.
- **Fresh deck** (deck menu **▾**): unloads the track and clears that deck's kit, patterns and settings. The session is saved first.

## FX rack
Pitch Distort → Distort/Bitcrush → Gate → Melt → Freeze → PingPong → Reverb. Every effect fades in and out smoothly, so you can switch it from MIDI without clicks.
Each unit has a row of target buttons **M 1 2 3 4**. **M** runs it on the master mix; **1–4** run it as an insert on those decks (any combination). Switching **M** on turns the deck buttons off (they grey out); switching M off brings back the decks you had. Picking a deck while M is on switches M off. Each target has its own instance, so tails (reverb, delay) ring out per target when you switch it off.
- **SEQ** on a unit gates it with a 16-step lane (the strip under its knobs, click to paint), at the **FX Step** rate in the top bar (1/32 … 1/4).
Units keep the same chain order wherever they run. Targets are parameters, so you can automate them or map them with MIDI.

## Recording / resampling
Takes stream straight to disk, so there is no length limit (a deck loads up to the first 10 minutes of a take).
The **input meter** next to REC shows the level of the source you're recording. If it says NO SIGNAL, the recording will be silent.
In the standalone app, choose your audio interface or mic under Options → Audio/MIDI Settings → Input. STEM SIIQ switches off the app's built-in "mute input" automatically.
Pick **Rec To** (deck), **Rec Source** (plugin/app input, external input, or master = resample), **Bar Sync** and **Format**, then press **REC**.
Takes are saved to `~/Music/STEM SIIQ/Recordings/` as 24-bit WAV, plus an MP3 (LAME) or AAC (afconvert) copy at **320 kbps**. Each take loads into the target deck automatically.

## Third-party code
- [Signalsmith Stretch](https://github.com/Signalsmith-Audio/signalsmith-stretch) 1.4.0 and signalsmith-linear 0.6.4 (MIT) in `ThirdParty/`: keylock.
- htdemucs weights (MIT, Meta) converted with coremltools (BSD-3): stems.

## MIDI
- **MIDI Learn**: click it, click any knob, button, pad or Play button, then move a controller. **Clear Map** removes the selected control's mapping, or all mappings if nothing is selected.
- Default map: ch1 notes 36–67 = hot cues (8 per deck), 68–71 = play/pause decks 1–4. Channels 2–5 = velocity-sensitive slice hits for decks 1–4 from note 36 up. Channel 16 = laptop keys (KEYS).
- On/off controls are momentary from notes (on while held). On CCs, values of 64 or more mean on.
