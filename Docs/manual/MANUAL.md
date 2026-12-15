# SIIIIQ user manual

SIIIIQ is a four-deck loop and breakdown instrument. It runs as a Mac app (Standalone) and as a VST3 / AU plug-in.
Load a track. SIIIIQ finds the tempo, splits the stems and cuts the track into drum and music hits (the **kit**).
Then you play the track (the **loop**) and the kit together, add effects, and drag the result into your DAW.

The pictures in this manual come from the app's own test snapshots.

## Contents

1. [The screen at a glance](#1-the-screen-at-a-glance)
2. [Top bar](#2-top-bar)
3. [Deck header and waveform](#3-deck-header-and-waveform)
4. [Left column: art, tempo, zoom, transport, volume](#4-left-column)
5. [The three side tabs: KIT, LOOP, MORE](#5-the-three-side-tabs-kit-loop-more)
6. [KIT tab: step grid](#6-kit-tab-step-grid)
7. [KIT tab: pad view](#7-kit-tab-pad-view)
8. [LOOP tab](#8-loop-tab)
9. [MORE tab](#9-more-tab)
10. [The screen section: EQ, SAMPLER, VIS + MACROS](#10-the-screen-section)
11. [Loop and kit together: clock, duck, split scope](#11-loop-and-kit-together)
12. [Compact decks and routing](#12-compact-decks-and-routing)
13. [FX RACK: chains, KIT buses and the devices](#13-fx-rack)
14. [Drag out and export](#14-drag-out-and-export)
15. [Skins](#15-skins)
16. [Keys and MIDI](#16-keys-and-midi)
17. [Sessions and files](#17-sessions-and-files)
18. [Your layout: containers, own windows, colours, profiles](#18-your-layout)

---

## 1. The screen at a glance

![The whole window, Cyber City skin, deck 1 open on the LOOP tab](img/00-overview-dark.jpg)

From top to bottom:

- **Top bar**: master tempo, global switches, recording, MIDI and the launch grid.
- **Open deck**: one deck at full size, in four containers: **DECK**, **WAVEFORM**, **SCREEN** and **KIT**. This is where you do most of the work.
- **Compact decks**: the other three decks as cards, side by side. Click a card to open that deck.
- **RACK strip**: one slim line at the bottom. It shows the FX RACK chain of MAIN and of each deck. Click a bus to open it in the FX RACK. The **FX RACK** key at the right opens and closes the rack.
- **Status line**: tips and the MIDI map in short form. The **LAYOUT** key is at its right end.

This is the default. You can move every container, change its size, or give it its own window. See [section 18](#18-your-layout).

**Right-click = menus only.** A right-click is never a click. This is the same for a right button, a Ctrl-click and a two-finger click, in every SIIIIQ window. It never presses a button, turns a knob, plays a pad, picks a rank or a step, drags, or unplugs a cable. It only opens the menu of the part under the pointer (or nothing, if that part has no menu). The menu opens when you **let go** of the button, so the release can never pick an item. To pick an item, left-click it. A right-click while a menu is open closes that menu and picks nothing. The menus hold more features and settings for each part:

- A knob: **Type a value...** and **Back to default**.
- A switch: **Switch on / off** and **Back to default**.
- A part with its own menu (a hot cue, a step, a rank, a pattern, a duck cable, the waveform, an EQ band): that menu.
- Anywhere else on a deck: the deck menu.

---

## 2. Top bar

![Top bar](img/02-top-bar.png)

The top bar is in labelled groups, left to right: **PLAY**, **MASTER**, **RECORD / TAKE**, **LAPTOP KEYS**, **SETUP**.

| Group | Control | What it does |
|---|---|---|
| | **SIIIIQ logo** | The four dots under it are the four decks. A lit dot = that deck plays. Click the dots for the metronome (you hear it only in your speakers). |
| | **BPM** | The master tempo. Drag it, or click it and type a value. |
| **PLAY** | **PLAY ALL / PAUSE ALL** (the big button) | Start or pause every loaded deck together (also Space). |
| | **LAUNCH** | PLAY waits for the next bar (or beat, or 2 / 4 bars). **Off** = start at once. |
| | **TO START** | On (the default): PLAY always starts from the START marker (or the loop start). Off: PLAY carries on from where you paused. |
| **MASTER** | **HOST TEMPO** | In a DAW: follow the DAW tempo. |
| | **TREMOR** | Screen shake on hits (a visual effect only). |
| | **VOLUME** | Master volume. |
| **RECORD / TAKE** | Row 1: **REC, Rec Source, Rec To, In Monitor, Rec Gain**, input meter | Record audio into a deck from an input or the master (resample). **REC GAIN** (-24 to +24 dB) sets the level that goes into the recording, the monitor and the meter. Double-click it for 0 dB. |
| | Row 2: **TAKE, MIX, Format, Bar Sync, MASTER** drag-out | Record the master mix (MIX) and every armed deck, each to its own WAV. Format and Bar Sync apply to REC too. **MASTER** drag-out gives the last 8 bars of the master as you hear it now (whole bars, to the last downbeat; made fresh each drag). The **▾** menu: 4 / 8 / 16 bars, the last TAKE (with each armed deck as its own file), **each deck: the whole track + its kit looped over it** (one file per loaded deck, not looped), **all decks in turn** (one file: deck 1's kit patterns A→D, then deck 2's A→D, and on; only patterns with notes; at the master tempo, each deck's FX tail rings into the next; a cue marker at each deck and pattern), and the file type. A silent master gives no file. A REC recording does not come out of MASTER: drag it from the deck it went to. |
| **LAPTOP KEYS** | **KEYS, FX STEP, Keys L, Keys R** | Play pads from the laptop keyboard. FX STEP = the step rate of the old effect-row SEQ lanes (not used now: the effects are in the FX RACK). |
| **SETUP** | **MENU, SAVE, UNDO, REDO** | Sessions, skins, stems, the manual; save (Cmd+S); undo and redo. |
| | **MIDI LEARN, AUDIO, MAGNET** | Map a controller (right-click MIDI LEARN for its menu: clear the map); all audio settings in one window; knobs snap to musical values. |

**CLEAR MAP** is in **MENU** now. **VIRTUAL OUT** is in the **AUDIO** window.

**Text size.** On a small screen (for example a 13" laptop) the whole board shrinks to fit the window. With **MENU > Text size > Auto** (the default) the text gets bigger to make up for most of that. You can also pick **Normal**, **Large** or **Larger**. Long names squeeze a little to fit instead of being cut.

> **Why does PLAY not start at once?** The launch grid (LAUNCH, top right) is set to 1 bar by default.
> PLAY waits for the next bar of the master clock, so the deck always comes in on the one.
> Set LAUNCH to **Off** to start the moment you press PLAY.

---

## 3. Deck header and waveform

![Deck header, waveform and live scope](img/03-deck-header-waveform.png)

**Hot cues**: the 8 hot cue pads sit in a row **above the waveform**, on the KIT, LOOP and MORE tabs alike. Click a pad to set or play its cue; right-click it for its menu.

**OUT socket (pickwhip)**: on the open deck it sits at the right end of the **SCREEN** container's tab row (EQ / SAMPLER / VIS). You can reach it on every tab: it does not hide when the EQ is not on screen. Drag a cable from it onto another deck to route this deck there.

**Header** (left to right): a stripe in the deck colour (hover the title to see the deck number), track title, the deck menu (**▾**: load a track, fresh deck, export), **STEMS** (shows only when a split needs you: to start it by hand or to retry; stems split on their own when a track loads, and the stem controls stay grey with the reason until they are ready), **GRID** (set the downbeat at the playhead), **ARM** (record this deck in a TAKE), **EXP** (drag the last TAKE of this deck), **OUT** (the routing socket), stretch (**1x**), **KEY** (keylock: tempo changes keep the pitch; off = tempo changes bend the pitch), **REV** (reverse), **QUANT** (jumps and cues snap to the grid).

**Waveform**: the whole track, coloured by frequency (red = bass, green = mids, blue = highs).

- Click or drag on it to jump. Alt-click sets the **START** marker (green flag): PLAY starts there. When the deck is stopped, the playhead line is exactly where PLAY begins.
- The **ZOOM** knob (left column) zooms it: ALL (the whole track), 32, 16, 8, 4 or 1 bar.
- **Zoom with gestures**: put the pointer on the waveform. **Pinch** (fingers apart = closer), or move two fingers **up** (closer) or **down** (wider). A mouse wheel works too. This zoom is smooth and can stop between two steps; the knob shows the nearest step. The zoom is around the playhead. A side-to-side scroll does nothing, so the track never moves by accident.
- At ALL you can drag along the track to scrub. Zoomed in, the view follows the playhead.

- **Precise jumps**: Shift-click jumps to exactly that point (no jump-grid snap). Zoomed in, drag the waveform left / right to move the track under the playhead, like moving a record.

**LOOP CLOCK**: shows where the deck is in its loop, so you can time the next sequence on this deck or on another deck. It is on the open deck (right end of the waveform row), on each full-width card, and on each small deck when the FX RACK is open.
- One loop wide: the kit pattern (the group most of the rank list shows) when KIT ON, else the LOOP when LOOP ON is on, else 1 bar of the master clock.
- Each bar is a block with its number; thin ticks are the beats. The beat now is lit, the part played so far is filled, and the white line is the playhead.
- Top line: the playing pattern and the bar (for example **A  BAR 2/4**). Bottom: the time to the end (**1.5 BARS LEFT**, then **BEATS LEFT** in the last bar).
- A cued pattern shows a blinking line with its letter at the point where it takes over (at the kit's CUE timing).
- It goes dim when the deck stops.

**With KIT ON**:

- The loop (track) waveform is always on screen. The screen is split: the track waveform on top (ZOOM works, click to jump), the kit's live scope under it (close up, 2 beats).
- On the **KIT** tab, right-click the screen to pick **Split** (the default) or **Ghost** (the track waveform in grey behind the kit scope; click to jump).
- See [section 11](#11-loop-and-kit-together).

![The split live scope: kit above the red laser line, loop below](img/15-split-scope.png)

---

## 4. Left column

These controls are in the **DECK** container.

![DECK container](img/04-left-column.png)

- **Artwork**: the cover from the file's tags. The small scope over it is the deck's output.
- **Tempo tile**: with SYNC on, it shows (and drags) the master tempo, with the track's own tempo under it. Click **SYNC** to lock the deck to the master. With SYNC off it shows the track's BPM.
- **ZOOM**: the waveform zoom (ALL to 1 bar).
- **PLAY / PAUSE** and **STOP**: STOP goes back to the START marker.
- **M** (mute) and **S** (solo), under STOP. They are always on the left beside the transport: on the open deck here, and on each closed deck card right of PLAY / STOP.
- **VOLUME**: the deck volume.
- **GAIN dB** (under VOLUME): the track gain, -24 to +24 dB, before the volume. Use it to bring a quiet or loud file (and its kit) to the same level as the others. Double-click it for 0 dB.

---

## 5. The three side tabs: KIT, LOOP, MORE

The tall tabs on the left of the deck pick what the KIT container shows.

| Tab | What it is for |
|---|---|
| **KIT** | The breakdown kit: the step grid (or the pads) that plays the track's own hits. Stem volume is shown as slide bars. |
| **LOOP** | The track itself: the 8 cue pads, the step sequencer, the stem knobs, the loop controls, the mixer knobs and **DRAG LOOP**. |
| **MORE** | Settings for the cue pads and for slice finger-drumming (how the track is cut into slices, how a hit plays). |

The effects (Repeat, Stutter, Chop, Glitch, Time) are not under these tabs. They are on the **MACROS** (each one a knob with an ON / OFF key under it) in the SCREEN container, under **VIS + MACROS**. See [section 10](#10-the-screen-section).

---

## 6. KIT tab: step grid

![KIT tab, step grid (Skinny Cream skin)](img/05-kit-steps-cream.png)

The kit has 15 **ranks** (rows). Each rank holds one kind of sound from the track, low to high:

SUB BASS, KICK, MID BASS, BASSLINE, SNARE, CLAP, PERC, HAT, CYMBAL (red to yellow) · MELODY, UNIQUE (blue) · VOX, ADLIB (green) · FILL, BREAK (grey).

**All 15 ranks and 16 bars at one time.** The grid uses the full width of the window. When the container is too small for all ranks, the list scrolls. For taller ranks, use **LAYOUT > Big ranks**, make the container taller, or give it its own window.

**On each rank** (left to right): the **grip** (three lines), the name, `<` slice `>`, **M**, **S** and **DK** (duck).

**The strip under the ranks** shows the other controls of **one** rank: `<` slice `>`, **?** (dice), **x** (clear), **SW** (swing), reverse, and the **TONE** or **FX** knobs. Click a rank to show its controls there. **BANDS** and the swing amount at the right are for the whole kit.

**Your own order.** Drag a rank's grip up or down. An orange line shows where it goes. Only the order on the screen changes: the sound, the MIDI notes and the patterns stay the same. Copy and paste of a box of steps follow the order that you see.

**Your own colours.** Right-click a rank > **Colour**: 15 colours, or **Any colour...**.

- Swipe up or down on the trackpad (or turn the mouse wheel) over the rank names or the gap left of the grid. Each notch moves the list one rank. Over the hit names, the wheel changes the rank's slice. Over the steps, see **Swipes on the steps** below.
- Or drag the slim **scroll bar** at the left edge of the ranks (it shows only when some ranks are hidden). Small arrows show when more ranks are above or below.
- The ranks are still in two groups: **DRUMS** (SUB BASS to CYMBAL) and **MUSIC** (MELODY to BREAK). Each group can play its own pattern.

The app remembers the scroll place for each deck. A DUCK link to a rank that is off screen goes to the top or bottom edge, with that rank's name there.

**Duck across the groups** (for example the MUSIC ranks under the KICK):
- Drag a rank's **DK** whip and hold it at the top or bottom edge of the ranks: the list scrolls, and you can drop the whip on any rank.
- Or click the DK dot: **Duck under** lists every rank, in DRUMS and MUSIC groups.
- The same menu has **Every MUSIC rank ducks under** (pick a drum rank) and **Every DRUMS rank ducks under** (pick a music rank): one click for a whole group. **Off for every rank** removes all duck links.

**Zoom.** The grid shows **16 bars** at a time (the zoom key can show 1, 2, 4 or 8). A shorter pattern fills the width. With 16 bars, a step is about 5 pixels wide and shows as a plain bar: zoom in to see the slice numbers.

**Pinch to zoom.** On a trackpad, pinch over the steps. Move your fingers apart to zoom in (fewer bars, wider steps). Move them together to zoom out (more bars). Each pinch moves one step: 16, 8, 4, 2 or 1 bar. The step under your fingers stays on screen. With a mouse, hold **Cmd** and turn the wheel over the steps.

**Steps scroll by half a view.** `<` and `>`, the `[` and `]` keys, a side-to-side swipe (or Shift + wheel) over the steps, or any swipe over the **bar strip** move the view by **half** of it: with 4 bars on screen, 2 bars at a time, so you always see where you came from. With **FOLLOW** on, the view moves the same way with the playhead: 2 bars at a time, with the next 2 bars ahead in view.

**The bar strip** (the bar over the steps, with the bar numbers): the whole pattern, with the part on screen lit. It lights up under the mouse. Swipe or scroll over it (any direction) to move the view, or click or drag in it to go to that place. A swipe there never changes a note.

**Swipes on the steps.** A trackpad gesture keeps the direction it starts with:

- **Side to side**: the view moves. No note changes, even if your fingers drift up or down.
- **Up / down on a lit note**: its pitch, one semitone at a time (every note in the box, if it is in one). The slice never changes. The glide after you lift your fingers does nothing.
- To change a note's slice, use **HIT** mode (drag up / down) or the right-click menu.

**Header row**

| Control | What it does |
|---|---|
| **KIT ON** | Play the kit with the track. |
| **LOOP** | The loop (track) audio on / off, with one click, as KIT ON is for the kit. LOOP VOL stays where it is. The same switch is under EQ ON on the EQ screen (**LOOP** and **KIT**), and on the LOOP tab as **LOOP AUDIO**. |
| **A B C D** | Patterns. Click to edit. While playing, a click cues the pattern for the next cycle. Right-click: copy, clear, chain count, and **Cue for DRUMS only** / **Cue for MUSIC only**. A click cues the pattern for every rank. The groups can still play apart (from the right-click menu): for example the drums play A while the music plays C. Then each rank shows its own group's playhead, and the status line says DRUMS / MUSIC. |
| **CHAIN** | Play A → B → C → D, each for its count. |
| **CUE** | When a pattern you pick takes over while the kit plays. **END** = when the playing pattern ends. **1 BAR, 1/2, 1/4, 1/8, 1/16** = on the next bar, half bar, beat, 1/8 or 1/16 of the master clock. The new pattern starts from its top. CUE END also works with **REV** on (the pattern "ends" at its top). **NOW** = at once (on the next 1/16), and the new pattern goes on from the same place in the bar, so you can switch when you want. |
| **4 Bars** | The pattern length (1 to 32 bars). |
| **STEPS / PADS** | Step grid or MPC-style pads. |
| **AUDITION** | Hear a hit when you place it. |
| **VEL / HIT / PITCH** | What a drag up / down on a lit step changes: its volume (VEL, the default), which slice it plays (HIT), or its pitch (PITCH). See **Step pitch** below. |
| **SELECT** | Draw a box to copy, paste, duplicate or delete. |
| **Kit loop · WAV** and **DRAG OUT** | Drag the kit (or rows, MIDI, track loop, stems) into your DAW. See [section 14](#14-drag-out-and-export). |

**Second row**: `<` `>` (2 bars back / on), **FOLLOW** (the view follows the playhead), **zoom** (1, 2, 4, 8 or 16 bars on screen; keys `-` and `=`), **GROOVE**, **DICE ALL**, **CLEAR**, **RESCAN**, **COPY**, **PASTE**, **DUP**.

**Each rank**: name (click it while paused to hear the rank), `< slice >`, **M** mute, **S** solo, **?** dice, **×** clear (clears this rank's row in the pattern; UNDO brings it back), the knob bank, with each knob's name and value beside it (TONE: VOLUME, PITCH, ATTACK, SUSTAIN, LOW, MID, HIGH, or FX: reverb, delay, drive, crush, filter, chop, glitch), **DK** (duck cable), **SW** (swing), **◀** (reverse). **SWING box** (SW 62% …): the amount for every rank with SW lit. **SW** = 1/16 swing: the 2nd 1/16 of each 1/8 comes late (use it for hats in 1/16s). **SW8** = 1/8 swing: the "and" of each beat comes late (use it for hats or chords in 1/8s; 1/16 swing does not move hits that sit on 1/8s). Drag-out files have the swing too.

**PITCH and TEMPO FIT**: a rank's **ROW PITCH** knob moves the pitch only. The slices stay as long as before (they are time-stretched). With the deck on **SYNC**, every slice also plays at the master tempo. For example, a track at 100 BPM with a master at 125 BPM: each slice is 1.25 times shorter, and its pitch stays the same. With SYNC off, the slices play as cut. The drag-outs do the same.

**Step pitch**

Each step can have its own pitch, from -24 to +24 semitones. The length of the slice stays the same. The step's pitch adds to the rank's ROW PITCH knob.

![Step pitch and the knob pop-up](img/18-step-pitch.png)

- Swipe up or down on a lit step (in any mode), or click **PITCH** in the header row and drag a lit step up or down. You see the pitch while you drag, and the note on the bass and melody ranks. With AUDITION on and the kit stopped, you also hear it.
- In PITCH mode, the number on each step is its pitch, not its slice.
- **NOTE PITCH and ROW PITCH are separate.** In the rank strip at the bottom, the orange **NOTE PITCH** knob moves **one note only**. An orange ring shows that note. The **ROW PITCH** knob moves **every note** of the rank. The two add up.
- The ring goes on the last note that you placed, clicked or pitched. A click on a lit step picks it (it does not clear it). A **double-click** on a lit step clears it.
- **To write a melody with one slice:** click **PITCH**. Place a note and turn NOTE PITCH. Place the next note: it starts at the same pitch, so you only turn it to the next note. Each note keeps its own pitch.
- **More than one step**: draw a box with SELECT (or Shift-drag). Then drag a step in the box: all its steps move together.
- **In any mode**: swipe up / down on a step, or put the mouse on it and press the up / down arrow keys. With Shift, the arrow keys move it an octave.
- **Right-click a step**: pick a pitch from the list, give every step that plays this slice the same pitch, or set the whole rank back to 0.
- In the other modes, a small arrow on a step shows that it is pitched up or down. With 8 or 16 bars on screen, it is a white line above or below the middle.
- Copy, paste, undo, the session file and the drag-outs keep the pitch. In the kit MIDI file, the notes of the bass and melody ranks follow it.

**Slice edit**

Right-click a rank name, its slice name, or a note in the grid, and pick **Edit slice ... (start, length, frequencies)** (from a note: the slice that note plays). A window opens.

With stems, the big view shows **one lane per stem** in its own colour: VOCALS (green), DRUMS (yellow), BASS (red), MUSIC (blue), all on the same scale. The slice part is bright, so you can see which stems are really in it before you set START and END. A stem at OFF is dim. Without stems the **STEMS** knobs are off (dim, "--"); click **SEPARATE STEMS** there. Your slices stay where they are when the stems come.

- **Go to another slice** without closing the window: **◀ ▶** (top left) step to the slice before / after in this rank, **▲ ▼** to the rank above / below (only ranks with slices). Click the title (rank / slice name, with "▾") for a menu of every slice, by rank. The arrow keys do the same (click in the window first). Each new slice plays once.
- **The strip at the top** shows the whole track through the slice's band. This is everything on those frequencies, from start to end. The lime mark is the slice. The light box is the part that the big view shows. Click the strip to look at that part.
- **The big view** shows the sound through the band. The lit part is the slice. Drag the green line (START) or the orange line (END). The dim dashed lines are where the analysis cut it.
- **SET START** (green) and **SET END** (orange): click one to light it. While it is lit, a click in the view puts that marker there, and the **< 10ms** ... **10ms >** buttons move that marker. Click it again to turn it off. Only one is lit at a time. With both off, a click or drag moves the nearer marker. The markers have flags: **START** and **END**. The start can not go past the end.
- **Playhead**: a white line shows where the slice plays now, in the close view and on the strip above. It moves when you click **HEAR**, hit the pad, or the kit plays this slice. It goes away when the sound stops.
- **ZOOM**: how much of the track the view shows (10 ms to 30 s). The mouse wheel or a pinch over the view zooms too, around the pointer.
- **Type a value:** click a wheel, or its name or value (ZOOM, CENTRE, RADIUS, LENGTH). Type, then press Return. Esc cancels. Examples: "250 ms" or "4.5 s" (ZOOM, LENGTH), "1.2k" or "700" (CENTRE, Hz), "1.5" (RADIUS, octaves).
- **STEMS (a mix of stems per slice):** the row of 4 knobs **VOCALS, DRUMS, BASS, MUSIC** sets how much of each stem this slice plays (OFF to 200%). They start where the rank is (MID BASS starts at BASS 100%, the rest OFF). Turn up **MUSIC** to bring in the growl and the synth layers that the bass stem does not have. Then CENTRE / RADIUS filter the mix. BASS is the full-range bass (sub, body, growl, pluck); MUSIC is everything else that is not vocals or drums. **RANK SOURCE** puts the slice back on its rank's own stem. Double-click a knob: back to where it started. Click its name or value to type, for example "150%" or "off". The session keeps the mix. Needs stems (the knobs are off without them).
- **QUANTIZE** (on from the start): the START, the END and the LENGTH snap to the track's beat grid, so a slice stays on the beat. The view shows the grid lines (the beats are brighter). Hold **Alt** while you drag = free. The outer move buttons go one grid step (**< 1/16**, **1/16 >**); the 1 ms buttons stay for fine moves. **Right-click** it for the step (1/4, 1/8, 1/16, 1/32) or to put every slice of the rank on the grid (a backup is made first). Click it to switch it off. QUANTIZE never moves a slice by itself: a slice that is off the grid stays there until you move it or click PUT ON GRID. The session keeps the setting.
- **PUT ON GRID**: the START and the END of this slice go to the nearest grid lines now. **BACK TO CUT** undoes it.
- **TAKE LANES**: only on the drum break ranks (**FILL** and **BREAK**). See [Take lanes](#take-lanes). A slice on another rank that already has takes keeps them, and its button.
- **CENTRE**: the middle of the frequencies that the slice plays (like a wavetable position). Type "1.2k" for 1200 Hz.
- **RADIUS**: how far above and below the centre the slice reaches, in octaves. Wider = more of the sound.
- **LENGTH**: how long the slice is. The start stays.
- **< 10ms**, **< 1ms**, **1ms >**, **10ms >**: small moves of the start (the end stays). **SNAP TO HIT**: the start goes to the nearest attack (also when that is not on the grid). **HEAR**: play the slice. **BACK TO CUT**: the start and the length go back to the cut (the band stays). **RANK BAND**: the slice plays through its rank's band again.
- The top line shows the band (ITS OWN or RANK BAND), how far the start is from the cut, and the length.
- A band of its own works also with BANDS off. The edits are saved with the session and used everywhere: the steps, the pads, the drag-outs and the slice bank.
- New breakdowns cut tonal slices so they do not overlap: each slice ends at the next one.

**Slice bank**

Right-click a rank name or its slice name to open the slice bank menu.

- **Save to the bank**: the slice goes to `~/Music/SIIIIQ/Slice Bank/<Category>/<Song>/`. The file name is `<Song> - <Category> 01 [slice name].wav`.
- **Save as a favourite**: the slice goes to the bank and also to `Slice Bank/Favourites/<Category>/<Song>/`.
- **Save all slices** of the rank, or of every rank, in one step.
- A dot in the slice name box means the slice is in the bank. A star means it is a favourite.
- With **BANDS** on, the saved slice goes through the rank's band, as you hear it in the kit.

**Slice bank browser** (MENU > Slice bank browser, or the slice right-click menu)

- **ALL** / **★ FAVOURITES** at the top, a search box (song or slice name), and the categories at the left with how many slices each has.
- **Click** a slice to hear it. You hear it only in your speakers: it is not recorded and not sent to virtual out. **STOP** stops it.
- **Click the star** to make it a favourite (or not).
- **Drag** a slice into your DAW or Finder, or onto a deck (it loads there).
- **Right-click** a slice: hear it, favourite, load onto deck 1-4, show in Finder, move to the Trash.
- **OPEN FOLDER** opens the bank in Finder. **REFRESH** reads the folder again (if you changed files in Finder).

**The grid**

- Click an empty step to place a hit. Click a lit step to pick it (to edit it or set its pitch). **Double-click** a lit step to clear it.
- **Move a note:** drag a lit step left or right. It takes its slice, velocity, reverse, pitch and split with it. A note that it passes over comes back when it moves on. The note under it when you let go is replaced. (Up / down changes the volume, or HIT / PITCH when that mode is lit.)
- **Another slice for a note:** hold **Cmd** and drag the note left or right. The note stays on its step and plays the slice before / after (each one plays as you pass it).
- **Note trails:** after each note, a faded band shows how long it sounds (its slice length, with SUSTAIN and the tempo), up to the next note in the row. A louder note has a brighter trail. Use it to see how much space each sound takes.
- **Volume (velocity) of one note:** drag a lit step up or down (1 to 127). VEL mode is on by default; if HIT or PITCH is lit, click **VEL** first. The bar under the step shows it. The colour shows it too: a quiet note is dim and greyer, a loud note is bright and full colour.
- The number on a step is the slice it plays. The bar under it is its velocity.
- A thin line marks each beat (4 steps). A heavier line marks each bar. In Skinny Cream every other beat is also a lighter band, so the beats are easy to count.

The same grid in the Cyber City skin:

![KIT tab, step grid (Cyber City skin)](img/06-kit-steps-dark.png)

---

**AUDITION NOTE** (bottom strip, next to BANDS): when it is lit, moving a TONE or FX knob plays the note it changes, with its effects (the note you picked on that rank, else the rank's slice), the same way the NOTE PITCH knob plays its note. While you drag, it plays again every 140 ms. While the track plays you hear the change anyway, so it does not add a hit. Click it off: the sound stops at once. The **AUDITION** button in the header is different: it plays one hit when you place or change a note.

## 7. KIT tab: pad view

![KIT tab, pad view](img/07-kit-pads.png)

- 9 pads, MPC order (pad 1 bottom left). Click high on a pad for a hard hit. Right-click a pad to pick its rank and hit.
- **Bank tabs** (1 to 4) over the pads: four sets of 9 pads.
- **REC**: what you play is written into the pattern on the nearest 1/16.
- **LEARN MIDI**: map a controller pad. **NOTE REPEAT**: a held pad repeats at the rate in the box.
- **FULL LEVEL**: every hit at full velocity. **ERASE**: hold a pad to remove its steps as they pass.
- **PAD KEYS**: play the pads from the laptop (Z X C / A S D / Q W E).
- **CLICK** and the time signature: a metronome on the master tempo.

---

## 8. LOOP tab

![LOOP tab](img/08-loop-tab.png)

From top to bottom:

1. **Cue pads 1 to 8**: click an empty pad to set a cue, click a set pad to play from it. Shift-click clears it. Right-click opens its menu (Clear this cue).
2. **Step sequencer**: **SEQ** on/off, the lane (Slices, or one effect lane: Chop, Stutter, Repeat, Glitch, Rev, Mash), **CLR**, length (**1 Bar**), step size (**1/16**), **REC**, **TRACK** (play the slices over the track). Click a step to light it.
3. **Stem knobs**: VOX, DRM, BASS, MUS. Turn a knob for the stem's volume. The key under it is lit (coloured glass) while the stem plays. Click it to turn the stem off (the key goes dark). Click it again to turn the stem on. (On the KIT tab the same stems are slide bars.)
4. **DRAG LOOP** (right of the stem knobs): drag the loop out as a WAV.
5. **Loop and mixer row**: **LOOP ON** (the repeat mode), **LOOP AUDIO** (the track's sound on / off with one click; lit = on; LOOP VOL stays where it is), **LOOP LEN**, **PAN**, **PITCH** (moves the pitch only: the tempo stays, with KEY on or off), **RATE** (only with SYNC off), **JUMP GRID**.

### Take lanes

Take lanes build one loop or one drum break from several places of the track, stem by stem. For example: the drums of bar 5 under the bass of bar 1.

- **For the loop:** switch **LOOP ON**, then click **TAKE LANES** (beside DRAG LOOP). The window builds the loop that runs now. The stem levels are the deck's stem knobs. **PLAY** starts and stops the deck.
- **For a drum break:** open SLICE EDIT on a **FILL** or **BREAK** slice and click **TAKE LANES**. The stem levels are the STEMS knobs there.
- **The strip on top** shows the track around the takes. Each take is a coloured box (T1 = the loop or the slice). Click an empty place, or **+ TAKE**, to add a take (up to 6). Drag a box to move that take (it snaps to the cell grid from T1; hold Alt for free). T1 of a loop stays where the loop is.
- **The lanes:** each take has 4 lanes: VOCALS, DRUMS, BASS, MUSIC. Click or drag across cells to choose which take each stem plays there. **Shift** = all 4 stems at once. **Alt** = mute those cells. The × next to a take removes it.
- **COMP** (top row) is what plays. The cuts have 3 ms crossfades (no clicks).
- **CELLS** sets 4, 8, 16 or 32 cells per lane (your picks are kept). **TAKES OFF** goes back to the track as it is.
- Each loop place and length keeps its own takes (up to 16 per track). Move the loop, and it plays the track. Move it back, and its takes are there again. DRAG LOOP prints them when that loop runs. The session keeps them. Take lanes need stems.

### DRAG LOOP

![DRAG LOOP with its length and effect boxes](img/16-drag-loop.png)

- Drag the **DRAG LOOP** button into your DAW or a Finder folder. You get one WAV.
- The loop starts at the bar the playhead is in and plays at the track's own tempo.
- The first box sets the length: 1, 2, 4, 8 or 16 bars.
- The second box sets what is printed on the loop:

| Choice | Result |
|---|---|
| **Dry** | The track only, no effects. |
| **+ FX as set** | The deck's effects as they are set now, with their SEQ lanes. |
| **+ Repeat / + Stutter / + Chop / + Glitch / + Time** | Only that effect, on for the whole loop, with its current settings. |

The stem knobs and mutes are in the bounce too, so you can drag (for example) only the drums with a Chop on top.

---

## 9. MORE tab

![MORE tab](img/09-more-tab.png)

MORE holds the settings for how cue pads and slice hits play. The slice controls are on the **LOOP** tab (see below).

| Control | What it does |
|---|---|
| **CUE MODE** | Trigger (a cue plays on) or Gate (plays only while you hold the pad). |
| **WRAP** | The track loops back to the start at the end. |
| **VELOCITY** | Hits follow how hard you play. |
| **LENGTH** | How long a hit plays: To Next (one slice), a note value, or Hold. |
| **TRIGGER** | One-Shot (plays the full length) or Gate (stops when you let go). |
| **VOICES** | Mono (each hit cuts the last) or Poly (hits ring over each other). |

### Slices (LOOP tab, right side)

With **SLICES ON**, the pads, the laptop keys and MIDI channels 2 to 5 play short slices of the track as drum hits, not cue jumps. Hits play on top of the track: the track keeps going.

| Control | What it does |
|---|---|
| **SLICES ON** | Pads play slices, not cues. |
| **SLICE BY** | Grid (equal steps from cue 1), Transients (detected hits), Track (the whole track in equal parts) or Hot Cues. |
| **CUTS** | How many slices for Slice By: Track. |
| **HIT QUANT** | The deck's one quantize, for hot cues and slice hits: Off (at once), or wait for the next 1/64, 1/32, 1/16, 1/8, 1/4, 1/2, 1 bar, 2 bars or 4 bars. When it is Off, hot cues follow QUANT and JUMP GRID. |
| **SNAP** | Transient slices start on the nearest 1/16. |
| **RANGE** | How far from the start the slices go (up to 32 bars). |
| **SPACE** | How far apart the slices are. |
| **SLICE HERE** | Moves the whole slice set so slice 1 starts at the playhead. Use it to slice any part of a long track. |
| **RESET** | Back to the slices from SLICE BY (drops the lines you moved). |

**Move slices on the waveform** (SLICES ON): point at a slice line (the numbered tags along the bottom). Drag it to move that slice (it snaps to 1/16; hold Alt for exact). Shift-drag moves all slices together. Right-click a line for SLICE HERE and RESET. Moved slices are saved with the session.

---

## 10. The screen section

The panel on the right of the open deck has three tabs over its screen.

### EQ

![EQ screen](img/10-screen-eq.png)

- An 8-band EQ on the whole deck. **EQ ON**, and the band keys **1 to 8** turn bands on or off. Drag a point on the screen to set a band.
- **FX > LOOP / FX > KIT**: the deck's effects act on the loop, the kit, or both.
- **LOOP M / LOOP S / KIT M / KIT S** (the row under them): which part of the stereo goes through the effects, for the loop and the kit on their own. **M** (mid) = the centre (L + R). **S** (side) = the width (L − R). All four are on by default. Switch one off and that part stays dry. Example: KIT S off puts the effects on the centre of the kit only, so the sides stay clean.
- **DUCK** (the box) and **DUCK AMT**: the loop / kit duck. See [section 11](#11-loop-and-kit-together).
- **EQ OUT**, **LOOP VOL**, **KIT VOL**: output trim, loop level, kit level.

### SAMPLER

![SAMPLER screen](img/11-screen-sampler.png)

Record audio into a deck: **SOURCE** (the app input, or computer audio), **TO DECK**, **REC**, **BAR SYNC** (start and stop on a bar), **MONITOR** (hear the input), **TAKE WAV** (drag the recording out). **TO DECK starts on this deck:** when you open a deck's SAMPLER tab (or press its REC), the recording goes into that same deck. Change TO DECK there to record into another deck; that choice stays until you open the tab again. (REC TO in the top bar is the same setting.)

### VIS + MACROS

The signal monitor, with the deck's **MACROS** under it. A new deck opens on this screen.

**What a macro is.** One effect on one knob. Each macro has:

- its **number** and an **EDIT** key at the top,
- its **name**,
- a **knob** that sets the effect (for example REPEAT's length),
- an **ON / OFF** key under the knob that turns the effect on and off.

Each deck has **16 macros**. **8** are on the screen at a time (4 across, 2 down).

**Scroll.** The macros scroll one way only. The **SCROLL** key at the top switches the way:

- **SCROLL ⇆ (side)**: macros 9-16 sit to the right of 1-8. The mouse wheel (up / down or left / right) and the bar under the macros move them sideways, one column at a time.
- **SCROLL ⇅ (up / down)**: macros 9-16 sit under 1-8. Only the up / down wheel and the bar at the right move them.

The header shows which macros are on screen (for example **MACROS 1-8**).

**The default macros:**

| Macro | Knob | ON / OFF |
|---|---|---|
| 1 REPEAT | Repeat length | Repeat |
| 2 STUTTER | Stutter rate | Stutter |
| 3 CHOP | Chop step | Chop |
| 4 GLITCH | Glitch chance | Glitch |
| 5 TIME | Time depth | Time |
| 6 TIME MODE | Tape stop, wobble, half time, warp, rewind | Time |
| 7 MASH | Glitch mash | Bypass |
| 8 FILTER | Deck filter | Bypass |
| 9-16 | (free) | Press EDIT to pick an effect |

**Bypass:** when an effect has no on / off of its own (MASH, FILTER, a mixer control), OFF puts what the knob moves back to its default. While it is OFF, the knob moves nothing. ON gives the knob back.

A session made before this change that still has the old 12 default macros gets the new ones. If you changed your macros, they stay as you made them.

**EDIT a macro.** Click **EDIT** on a macro. A panel opens:

- **NAME**: type a name (16 letters at most).
- **EFFECT**: pick what the macro plays:
  - **DECK EFFECTS**: REPEAT, STUTTER, CHOP, GLITCH, TIME, LOOP, MASH.
  - **DECK MIXER**: FILTER, PITCH, GAIN, PAN, LOOP VOL, KIT VOL.
  - **FX RACK**: each device in this deck's chains (TRACK, KIT A-D) and on MAIN. Add your own devices in the FX RACK first, then pick them here.
- **KNOB**: which control of that effect the knob turns (for example CHOP: STEP, LENGTH or POSITION; a rack device: each of its knobs, or MIX / SEND).
- **ON / OFF**: shows what the key switches (the effect's own on / off, or bypass).
- **AUDIO**: which audio the effect cuts: **LOOP** (the track only, the kit plays on), **KIT** (the kit only, the track plays on) or **BOTH**. This is for REPEAT, STUTTER, CHOP and GLITCH. TIME and MASH work on the loop only. A rack device works on the audio of its own chain (move it in the FX RACK to change that).
- **MIN / MAX**: where the control sits with the knob all the way left and all the way right. MAX under MIN turns it backwards.
- **MORE LINKS...**: one macro can move more controls at once, each over its own range (the menu below).
- **CLEAR**: empties the macro.

**Right-click a macro** for the full menu:

- **Rename...**
- **Knob** (sweeps each link from its MIN to its MAX) or **Toggle** (one big key that jumps between MIN and MAX).
- **Link / unlink a parameter**: every setting of the deck effects (also each effect's KIT TOO), the deck mixer, and every knob, MIX and ON in the FX RACK.
- Each link: **MIN = where it is now**, **MAX = where it is now**, **Invert**, **Full range**, **Unlink**.
- **Unlink all**, **Back to the default macros**.

**The macro follows its first link.** If you move that parameter some other way (its own knob, MIDI, a session), the macro moves with it. The other links stay where they are.

**RACK** (top right) opens this deck's chains in the FX RACK.

Each macro glows while what it moves is working (for example a DISTORT in the rack that changes the sound). Macros can be MIDI-learned and automated ("Deck 1 Macro 1" and so on). The links are saved with the session.

---

## 11. Loop and kit together

**One clock.** The kit always runs on its own track's clock, so the loop and the kit stay together. With SYNC on, the track, the kit and the master share one tempo. With SYNC off (or RATE, pitch or stretch), the kit follows the track.

**Start.** The kit starts on its first step the moment the track starts (after the launch grid, if LAUNCH is on).

**Deck under kit rows.** A deck routed into another deck (a cable) can dip under that deck's whole sound, or under only some of its kit rows. Right-click the **DUCK** tag on the cable and pick **The whole track**, or tick the rows (for example KICK only, or the Drums / Low end sets). Drag the tag up / down for how hard it ducks.

**Loop / kit duck.** One part dips under the other, like a sidechain.

1. Open the **EQ** screen (right panel).
2. In the **DUCK** box, pick **Loop under Kit** (the track dips when the kit hits) or **Kit under Loop**.
3. Turn **DUCK AMT** for how deep it dips.
4. Click **SHAPE** (next to the DUCK box) for **ATTACK**, **HOLD**, **RELEASE** and **KNEE**. The panel shows one dip as a curve. The cable duck uses the same shape (deck menu > Duck under cable target > Shape).

**Kit rank duck (DK whips).** Right-click a whip's DK socket > **Shape** for depth, attack, hold, release and knee of that rank.

**Split scope.** With KIT ON, the lower half of the waveform screen is a live scope:

- the kit's whole waveform (peaks up, troughs down) along a red laser line, with a bright streak that crosses once a beat;
- colour = energy (red = bass, green = mids, blue = highs);
- **dither**: the kit fades in through a pixel dither when it comes in after silence or when its pattern starts again. The part that is ducked is covered in dither, as dense as the duck is deep. On the track waveform the dither is light, so you always see the waveform.

---

## 12. Compact decks and routing

![Compact decks with a routing cable](img/13-compact-decks.png)

- Each card has the volume, **PLAY** and **STOP** on the left, then **M**, **S**, the title, **OUT**, **OPEN**, then the 8 pads (above the waveform), the art, the waveform and the tempo. When the container is tall, the cards are one under the other at full width, and also show the LOOP CLOCK.
- **CUES / SEQ** (left of the pads on a card, above the waveform): switch the pad row between the 8 hot cues and the kit's sequence tabs **A B C D**. Click a tab to play that sequence (KIT ON goes on if it was off). While the kit plays, it takes over at the kit's CUE timing. **Right-click a tab** to set the CUE timing: END, next BAR, 1/2, beat, 1/8, 1/16, or **NOW**. Lit = playing, blinking = cued, dim = empty.
- **Routing**: drag a cable from a deck's **OUT** socket onto another deck. The first deck then plays through the second deck's effects and volume. The cable has the colour of the deck it comes from, and glows when that deck is ducked (**DUCK** tag). Cables bend away from the mouse, so you can see and use the controls under them. The DUCK tag leans toward the mouse when you come near it. **To unplug:** hold **Shift** (the cable comes back) and right-click it > **Unplug this cable**, or right-click the DUCK tag > Unplug.
- Kit duck whips (the DK column) also take the colour of the rank they come from; right-click a whip for its menu (Unhook this duck cable).
- Drop a track on a card to load it. Click a card to open it.

---

**Volume**: deck and master volume go up to 200% (+6 dB). A clean master limiter keeps the peaks under -0.3 dBFS, so turning up gets louder without the old squash at 90%.

**Knobs**: hold the mouse over a knob for what it does (the help goes away after 7 s). While you turn a knob, a tag over it shows its name and value.

## 13. FX RACK

The effect row under the decks is gone. All the effects are in the **FX RACK**: your own chains, on the master, on each deck, and on 4 **KIT buses** per deck. Each deck's **MACROS** are its portal to the rack.

### Open the rack

- Click **FX RACK** at the bottom right, or a bus in the **RACK strip** at the bottom (it opens on that bus), or **RACK** on a deck's macros.
- A drawer slides up over the decks. It looks like an old TV screen: soft glowing knobs, soft MIX sliders, pill toggles.

**While the drawer is open,** each deck becomes a small card across the top:

- The album art. Click it to close the rack and open that deck.
- The scope (the deck's sound).
- Under the scope: the kit's sequences **A B C D**, or the 8 hot cues. The **SEQ / CUES** key at the right switches. This is the same setting as on the compact deck card.

### Buses

- **MAIN**: the master, after all decks are mixed, before the limiter.
- **DECK 1** to **DECK 4**. A deck tab shows a second row of tabs:
  - **TRACK**: the deck's own chain. All of the deck (track + kit), before its TRACK EQ. The deck's LOOP / KIT and M / S switches apply to it.
  - **KIT A**, **KIT B**, **KIT C**, **KIT D**: chains for kit ranks and single slices that you send there. A KIT bus joins the kit after its chain, so the TRACK chain and the deck's switches still apply after it.

That is 21 buses: MAIN, 4 TRACK and 16 KIT. The deck tab remembers the part you looked at last.

### Send a rank or a slice to a KIT bus

In the KIT, right-click a rank name (or its slice name). The menu has **SEND TO FX BUS**:

- **Rank > KIT OUT (no bus)**, **Rank > KIT A** ... **KIT D**: the whole rank plays through that bus.
- **Only slice ...**: only the slice shown in the rank goes to its own bus (**As its rank** = back). Example: the snare rank on KIT A (a short room), but one snare slice on KIT B (a long delay).
- **Open this rank's bus in the FX RACK**.

A rank on a KIT bus shows the bus letter at the right of its name. The letter glows while that bus's chain works. A change is heard at once.

### Make a chain

1. Pick a bus.
2. Click **+ FX** and pick a device. It goes to the end of the chain. A chain holds up to 8 devices.
3. Set its knobs on the right. Each knob shows its value under it.

- You can use the same device many times, on one bus or on all of them. Each one has its own settings.
- **Chain list (left):** drag a name up or down to change the order. Click the lamp to turn a device on or off. Click **×** to take it out.
- **MIX** (a slider at the right) blends the device with the dry sound. On DELAY and REVERB it is **SEND** (how much goes into the echo or the room). Their tails ring out when you turn them off.
- **COPY TO** copies the whole chain, with its settings, to another bus (any of the 21). The chain on that bus is replaced.
- **CLEAR** takes all the devices out of this bus.
- **CLOSE** (or the FX RACK key) closes the drawer. The decks come back.
- **Live view:** each device shows what it does to the sound, in the space between its knobs and MIX. Grey = the sound before the device, colour = after it. The left view shows about the last second (louder, quieter, chopped, echoes). The right view (**WAVE SHAPE**) shows a few milliseconds of the wave itself, so you see a DISTORT square off or fold the wave. Both views scale to the loudest part, and the grey and the colour use the same scale.

### Devices

| Device | Knobs | What it does |
|---|---|---|
| FILTER | CUTOFF, RESO, MODE, DRIVE | Low / band / high pass, 24 dB per octave |
| EQ | LOW, MID, FREQ, HIGH | 3 bands, ±15 dB |
| COMPRESSOR | THRESH, RATIO, ATTACK, RELEASE | One band |
| **OTT** | DEPTH, TIME, UPWARD, DOWNWARD | 3 bands (under 120 Hz, to 2.5 kHz, over 2.5 kHz). Loud parts go down (DOWNWARD), quiet parts come up (UPWARD). DEPTH = how much of both. TIME = attack (the release is 12 times longer). This is SQUASH, with your own settings |
| **SATURATE** | DRIVE, TYPE, TONE, FILTER | Warm drive: TAPE, TUBE or TRANSISTOR. The level stays about the same (auto gain). TONE tilts darker / brighter. FILTER is a DJ filter after it: left = low pass, right = high pass, centre = off |
| **DISTORT** | DRIVE, CRUSH, TYPE, TONE | 7 types: **TUBE** (warm, the old DISTORT), **TAPE** (soft, round), **FOLD** (the wave folds back: metallic), **CLIP** (hard edge), **FUZZ** (square, one-sided), **RECTIFY** (an octave up), **CRUSH** (bit and rate reduction only). CRUSH adds bit / rate reduction to any type. TONE is a low pass after it (OPEN = off) |
| PITCH | SEMIS, JITTER | Pitch shift |
| GATE | RATE, PATTERN, DEPTH | Tempo gate |
| MELT | AMOUNT, WOBBLE | Tape warble |
| FREEZE | SIZE, JITTER | Holds a grain |
| DELAY | TIME, FEEDBACK | Tempo ping-pong |
| REVERB | SIZE, DAMP | Room |
| CHORUS, PHASER | RATE, DEPTH, ... | Modulation |
| UTILITY | GAIN, WIDTH, PAN, BASS MONO | Level and stereo |

### The visuals follow the rack

The deck plates react to what the rack does to that deck (its TRACK chain and its KIT buses), and to MAIN while the deck plays: a DISTORT, SATURATE or OTT bends the plate, a DELAY echoes it, a REVERB blooms, a GATE chops it, a FREEZE slows its clock. The harder a device changes the sound, the more the plate moves.

### Old sessions

A session saved with the old effect row opens with the same sound: each unit that was on moves into the FX RACK, on the same bus (MAIN, or the deck it was cabled to), with its settings. SQUASH becomes an **OTT** on MAIN (DEPTH = its old amount).

Every knob can be MIDI-learned and automated (in a DAW: "Rack Deck 2 Slot 1 Knob 1", "Rack D1 Kit A Slot 1 Knob 1" and so on). The chains are saved with the session.

**Limits:** 21 buses × 8 devices. An empty slot uses no CPU. DELAY and FREEZE keep a long buffer (about 6 MB for each DELAY). Kit exports (DRAG OUT) do not have the KIT bus chains on them.

---

## 14. Drag out and export

All files go to `~/Music/SIIIIQ/Recordings/Breakdown/`.

| Where | What you get |
|---|---|
| **DRAG LOOP** (LOOP tab) | The loop, 1 to 16 bars, dry or with effects printed on. [Section 8](#drag-loop). |
| **DRAG OUT** (KIT tab) | The box beside it picks: Kit loop WAV / MP3, Kit pattern MIDI, Kit rows (one WAV each), Track loop WAV / MP3, Track stems loop, Track stems whole. |
| **Rank name** (KIT tab) | Drag a rank's name: that rank alone as a WAV. The DRAG OUT options below apply. |
| **EXP** (deck header) | The deck's file from the last TAKE. |
| **Deck menu ▾ > Export to folder** | The same exports, saved to a folder. |

### Kit DRAG OUT options

Click the small **▾** to the right of **DRAG OUT** on the KIT tab. These options apply to the kit loop WAV / MP3, the kit rows, and each rank's WAV handle.

| Option | What it does |
|---|---|
| **THIS PATTERN** | Only the pattern on screen, as a clean loop. |
| **A→D ONE FILE** | Every pattern with notes, one after another in one file, as if you queued them A to D. Cue markers show where each pattern starts. |
| **A–D SEPARATE** | Every pattern with notes, each as its own file, all in one drag. |
| **WET / DRY** | WET: with each rank's FX (reverb, delay, drive, crush, filter, chop, glitch). DRY: no rank FX. The tone settings (volume, pitch, attack, sustain, EQ) stay in both. |
| **Keep the FX tail** | WET only. The reverb and delay ring on past the end of the loop until they are silent (up to 12 s). They are not cut off. |
| **Trim silence** | Cuts the silence at the start and the end. |
| **LOOP** | The default: a clean loop of the kit (the options above apply). |
| **WHOLE TRACK + KIT** | The whole track, not looped, with the kit looped under it from the first downbeat to the end. One file, mixed with the LOOP VOL / KIT VOL balance. |
| **TRACK \| KIT FILES** | The same, as two files of the same length: the whole track, and the kit looped over its full length. They line up at 0 in your DAW. |

With WHOLE TRACK, a rank handle or KIT ROWS gives that kit part over the whole length, with no track. Pattern choice and Trim do not apply (the kit plays the patterns as they are set to play).

**Put the files back together in your DAW.** Every WAV has a Broadcast WAV time stamp. The stamp tells where the file starts on the A→D timeline (after any trim). Drop the files in your DAW, then use its "move to original position" command (Logic, Pro Tools, Reaper and Cubase have one). Each pattern goes back to its place, and the tails overlap the next pattern as they did in the app.

### Sound quality

- Decks and kit slices are read with a 16-tap windowed-sinc reader. The highs stay clean when a slice or a synced deck plays between samples.
- KEYLOCK (on by default) time-stretches a synced deck. Small tempo changes sound clean. Big ones (for example a 140 BPM track at 87 BPM) smear the hits. For those, turn KEYLOCK off on that deck (the pitch follows the tempo), or set the master tempo closer to the track.
- The master limiter looks 1.5 ms ahead, so it turns peaks down smoothly instead of cutting into them. If several full decks play together, it still works hard. Lower the deck volumes a little to keep more punch.
- An OTT on MAIN makes the mix denser. Take it out (or lower DEPTH) for the most open sound.

### Audio settings

Click **AUDIO** in the top bar (or **MENU > Audio settings**). Everything is in this one window:

- **Speakers + input**: the output, the input, the sample rate and the buffer. A small buffer answers faster; if you hear clicks, pick a larger one. **TEST SOUND** plays a tone. If a saved device is not connected, the window tells you. The engine, recordings, takes and drag-outs all use this sample rate. In a DAW (plug-in), the host sets these.
- **Recording**: the source, the deck it goes to, the format, the gain, how much of the input you hear, and bar sync. These are the same controls as in the top bar.
- **Virtual out**: a second device that gets the master, so another app can record it (for example through BlackHole). It can also be one more input.

## 15. Skins

**MENU > Skin**: **Cyber City** (dark) or **Skinny Cream** (daylight).

![Skinny Cream skin](img/01-overview-cream.jpg)

- Skinny Cream has a cream palette and long shadows from a sun at the top-right. Every shadow falls down-left. Pressed or lit keys have shorter shadows.
- The displays stay dark glass in both skins, so the scopes and meters are easy to read.
- Buttons use four colours only: red, blue, yellow and green. Decks 1 to 4 are red, blue, green and yellow.

---

## 16. Keys and MIDI

**Laptop keys** (press **KEYS** in the top bar): each hand has a 4 × 4 grid. The bottom row is pads 1 to 4.

```
left hand (Keys L)     right hand (Keys R)
1 2 3 4   pads 13-16   7 8 9 0   pads 13-16
Q W E R   pads 9-12    U I O P   pads 9-12
A S D F   pads 5-8     J K L ;   pads 5-8
Z X C V   pads 1-4     M , . /   pads 1-4
```

**Shortcuts**

| Key | Action |
|---|---|
| Space | Master transport: start all loaded decks together, or stop them all (same as ALL) |
| Shift+Space | Play only the open deck (the others pause). Cmd+Space opens Spotlight on macOS. |
| Cmd+S / Shift+Cmd+S | Save / Save as |
| Cmd+Z / Shift+Cmd+Z | Undo / Redo |
| Kit grid: Cmd+C / X / V / D, Delete | Copy, cut, paste, duplicate, delete the selection |
| Kit grid: `-` and `=` | Zoom out / in |
| Waveform: pinch, or scroll up / down | Zoom in / out around the playhead |
| Kit grid: pinch, or Cmd + wheel | Zoom in / out around the mouse |
| Kit grid: `[` and `]` | Page back / forward |
| Kit grid: F | FOLLOW on / off |

**MIDI** (default map): channel 1 notes 36 to 67 = hot cues (8 per deck), 68 to 71 = play / pause decks 1 to 4. Channels 2 to 5 = slice hits on decks 1 to 4 from note 36. Channel 10 notes 36 to 44 = the kit pads. **MIDI LEARN** maps anything else.

---

## 17. Sessions and files

- The session saves by itself within 5 seconds of a change, and backups are kept. After a crash, the next start offers the last autosave.
- **VOX / ADLIB slices are real voice only** (new cuts and Rescan): a slice must be loud in the vocal stem and a fair part of the sound there, so bleed (hats, synths, reverb in the vocal stem) is left out. Sessions you already have keep their slices.
- The session keeps every kit slice where it was cut. When you open it again, the slices (and the notes and slice edits on them) are the same, even if the app would now cut the track a little differently. Only **Rescan** cuts it again. A slice edit that no longer fits a slice is kept in the session; it is never deleted.
- **MENU > Session**: New, Save, Save as, Open, Recent, Restore a backup.
- Stems are written to `~/Music/SIIIIQ/Stems/<track>/`. They are deleted after 24 hours by default (**MENU > Stem auto-delete**). A split made before the full-range bass existed is made again once, when you load the track.
- Recordings and takes: `~/Music/SIIIIQ/Recordings/`.

**Updates.** When the app opens, it asks GitHub for the newest SIIIIQ release (one check, a few seconds after start). If that release is newer than your app, a prompt shows:

- **Get it** opens the download (a zip with the new app). Unzip it and put **SIIIIQ.app** in place of the old one. Your sessions, stems, profiles and settings stay.
- **Skip this version** stops the prompt for that release. A newer release prompts again.
- **Later** asks again at the next start.

**MENU > Updates**: **Check now** (it always answers, also "you have the newest"), and **Check at launch** (on / off). The **UPDATES** button in **Matrix admin** also checks now (Shift+click turns the check at launch on / off). The check reads only the release list. It sends nothing about you or your music. While the repo is private, the check uses your own `gh` login (GitHub CLI) on this Mac.

**App icon.** The icon is a glowing wave over a row of 8 sequencer steps. Its source is `Docs/icon/siiiiq_icon.svg` (a 1024 px picture is `Docs/icon/siiiiq_icon_1024.png`). The build makes the Mac icon from the SVG. If the Dock still shows the old icon, remove SIIIIQ from the Dock and add it again.

## 18. Your layout

The window has 7 containers: **TOP BAR**, **DECK**, **WAVEFORM**, **SCREEN**, **KIT**, **OTHER DECKS** and **FX BUSES**.

![The KIT in its own window](img/17-kit-window.png)

- **Move:** drag a container by its title (or by the dots at its left end) onto another one. The two change places.
- **Resize:** drag the border between two containers.
- **Own window:** drag the title out of the window, or double-click it. With a second screen, a double-click puts it there. The keys, the tips and file drop work there too. Close the window to put the container back.
- When a place is too small for a container, all of its content becomes smaller. Nothing is cut off and nothing overlaps.
- While the FX RACK is open, it uses the main window under the top bar.
- A routing cable shows only when both of its ends are in the main window.

**LAYOUT** (bottom right):

| Item | What it does |
|---|---|
| **My profiles** | Open a profile that you saved. |
| **Save this as a profile...** | Saves the layout, own windows, rank order, rank and deck colours, big ranks, lock and zoom. |
| **Delete a profile** | Moves it to the Trash. |
| **Templates** | **Wide grid** (the default), **Kit on top**, **Classic** (screen on the right, decks stacked). |
| **Lock the layout** | Containers and ranks do not move by accident. |
| **Own window** | Puts a container in its own window, or back. |
| **Big ranks** | Taller ranks in the kit; the list scrolls. |
| **Colours** | A colour set for every rank, and a colour for each deck. |
| **Default rank order**, **Everything back to default** | Go back to the start. |

The app keeps your look when you close it. Profiles are small files in `~/Music/SIIIIQ/Profiles/`. They hold no audio and no session, and each one works with any session.

---

## Small notes

- **Typing a value**: click a knob's number, type, then press Return or click anywhere else. Esc cancels.
- **FILTER** (left = low-pass, right = high-pass) is in the **EQ** screen section, first in the knob row.
- **Pad hits play on top of the track.** The loop or track keeps sounding while kit and slice hits play, so the loop and the kit play independently.
- **DUCK tags** rest on the gap between two racks, where the cable crosses it.
- **Type a value on any knob**: click a knob without dragging. A box opens over it. Type the value, then press Return (Esc cancels; a click outside also sets it). This works on every knob: the deck and master knobs, the macros, the FX RACK, ZOOM and each rank's TONE and FX knobs. Type a plain number, or the words the knob shows: for example **1/16**, **2 bars** or **as cut** (SUSTAIN), **3/8** (delay time), **HP 40** or **LP 25** (rank filter; a minus number is low-pass), **off**. On the rank knobs a double-click still resets: the box opens after the double-click time.
- **Knob values**: while you turn a knob, its name and value show in a pop-up over it, in every window. They also show in the **status bar** at the bottom of the main window (for example ▶ KICK SUSTAIN 2.3/16). A macro's pop-up also names what the macro moves. A knob on your MIDI controller shows its name and value in the same way. To turn the pop-up off: MENU > **Knob values while turning** > Only in the status bar.
- **MID BASS and BASSLINE** keep the attack of each note: the first ~30 ms skips the band's low-pass, so these rows stay punchy with BANDS on.
- **MID BASS and BASSLINE** are cut from the full-range bass, not from the Bass stem (that one stops at 230 Hz). If the splitter puts a synth bass in "other", they use bass and other together.
- **SNARE, CLAP, PERC**: hits that sound alike make one group, and a group goes in one rank only. A rank holds only sounds that differ, so it can have fewer than 16 slices. If a note in an older pattern asks for a slice that is no longer there, it plays one that is.
- **MELODY** takes one phrase of the music (no bass): the 8 bars where the music sounds most fully (4 bars in a short track). It cuts that phrase on the beat grid into **16 equal chops, CHOP 1 to CHOP 16**. The chops join up and do not overlap, so pads 1, 2, 3 ... play the phrase back in order. Sessions made before this change keep their old melody slices. To get the chops on such a track without touching the other ranks, use **Rescan MELODY only** (below).
- **Rescan one rank only.** Right-click a rank's name and pick **Rescan <rank> only**, or open **RESCAN** and pick **Rescan MELODY only** or **Rescan one rank only > <rank>**. The track is cut again the way new tracks are cut now, and only that rank takes the new slices. The other ranks, your patterns and the other slice edits stay. The notes on that rank play the new slices (note 3 plays the new slice 3). Its old slice edits stay in the session, but no new slice uses them. A backup is made first.
- **BAND RANGE** (right-click a rank name): with BANDS on, each rank plays only its own band of the track (for example MID BASS 60 Hz – 4 kHz: its body, its growl and the pluck on top). If a rank sounds muddy or thin, make its band wider: **Tight** (½ octave in), **Normal**, **Wide** (+½ octave each side), **Wider** (+1: MID BASS becomes 42 Hz – 2 kHz), **Very wide** (+2), **Huge** (+3), or **Open** (no band). The menu shows the Hz range of each choice. **Every rank of this deck** sets all ranks at once. It changes only the sound: the hits in the rank stay the same. It is saved with the session, and the slice bank and drag-out use it too.
- **Volume** is in the left corner of every deck, open or compact.
