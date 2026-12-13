# Chorley Apocalypse — Delivery Plan

How [DESIGN.md](DESIGN.md) gets built, in increments that each end in something you can run.

## The rule that makes this incremental

**Every milestone ends with a binary you can F5 into WinUAE and look at.** No milestone is
"refactor the entity system" or "design the map format" — each one adds something observable, and
if it can't be described as a thing you can see on screen, it isn't a milestone, it's part of one.

**Worlds are releases.** Once the engine carries one complete level, each world is an independent
increment that ships on its own. You are never holding sixteen half-finished levels waiting for a
big-bang launch: v0.1 is a real, complete, playable thing, and every release after it is v0.1 plus
more.

**Risk goes first.** The two things that can invalidate the design are the scroll engine holding
50Hz and bobs drawing over a scrolling playfield. Both are proven in M1 and M2, before any content
is built on top of them.

---

## Phase 1 — Engine (M0-M5)

No game content. Placeholder tiles and one white square for a player. The goal is a machine that
can run a level, proven at 50Hz, before a single pixel of Chorley is drawn.

### M0 — Clear the decks
Break the template demo into modules and leave a game loop behind.

- Split `main.cpp`: `system.cpp` (takeover/restore), `copper.cpp` (list building helpers),
  `music.cpp` (P61 glue), `main.cpp` (init → loop → exit).
- Drop the demo's bob and scroll code; keep the idioms.
- **Fix the `WaitBlit()` calls in the main loop.** They currently `jsr` into graphics.library with
  the OS disabled — replace with the local OS-free `WaitBlt()`. Harmless in a demo, not in a game
  loop that runs for an hour.
- Add a frame-time counter so profiling has something to read from M1 onward.

**Done when:** builds, runs, black screen, music plays, LMB exits cleanly, and no AmigaOS call
happens between `TakeSystem()` and `FreeSystem()`.

**Current status:** M0 is complete: `main.cpp` coordinates init/loop/exit, `system.cpp` owns takeover/restore and interrupt plumbing, `music.cpp` contains the P61 glue, and `copper.h` holds the copper helpers. The P61 pointer type declaration and EXTER interrupt handling have been corrected, and the binary builds, boots to a black screen, plays music, and exits cleanly with LMB.

### M1 — Scrolling tilemap ← *the big risk*
The single most important milestone in the project.

- Procedural placeholder tile sheet, ~32 tiles, generated at startup inside `warpmode()`. Number
  them visibly so wrap and alignment bugs are obvious on screen.
- Procedural 128x128 map.
- Double-wide playfield buffer, copper list with bitplane pointers and the HUD split.
- 4-way scroll from joystick, edge tile blitting, vertical wrap via copper.

**Done when:** you can scroll the whole 2048x2048 map smoothly, no tearing, no glitch at any wrap
boundary, holding 50Hz.

**Current status:** M1 is complete. The procedural 32-tile sheet with high-contrast numbers and 32-color palette has been implemented, along with the procedural 128x128 Chorley map (2048x2048 px), double-wide 768x272 playfield buffer (widened from 704 in M2), double-buffered copper lists with seamless vertical wrap and 48-line HUD split, blitter edge seam updates, and 50Hz joystick/manual/auto scrolling with background P61 music playback.

> **GATE — profile before going further.** Measure with the extension's profiler. You need
> **≥40% of the frame still free** with nothing but scrolling on screen; bobs will eat the rest.
> If it fails, the fallbacks in order: narrow the buffer and accept a hitch at wrap; drop the view
> to 4 bitplanes (16 colours); shrink the visible play area. Take that decision here, not in M6
> when there is art riding on it.

### M2 — Player
- Bob draw and restore over a *scrolling* background — the second hard problem. Restore-behind has
  to survive the playfield moving under it.
- 8-direction movement, 8-direction independent fire (Chaos Engine's feel: move on the stick, fire
  direction latched while the button is held).
- Camera follows with a dead zone so small movements don't shake the screen.
- Bullets as 16x16 bobs from a fixed pool.

**Done when:** you can run around the map and shoot in eight directions at 50Hz.

**Current status:** M2 is built and awaiting the gate. `bob.cpp` draws cookie-cut bobs clipped to
the playfield window and split across its vertical wrap, and restores behind them by re-blitting
the map tiles they covered rather than saving pixels -- the buffer is indexed by world position, so
the tiles are the backup, which costs no scratch chip RAM and survives the playfield scrolling
between the draw and the restore. `player.cpp` has eight-way movement at the Mill-Hand speed,
fire direction latched on the button press, a 24-bullet pool and a dead-zone camera. Two engine
fixes came with it: `initPlayfield` was filling buffer slots with map columns offset by the start
camera tile, which disagreed with both `updateTileSeams` and the copper; and the playfield grew
from 22 to 24 tile columns with the window anchored one tile ahead of the camera, without which a
bob at the left screen edge loses up to 15 columns to the blitter shift.

Press **T** for a screen-filling grid of 24 32x32 bobs, which is what the gate below wants to
measure. The HUD shows the live bob count and the raster line reached at the end of frame work,
held at the worst of the last 16 frames: past 312 is a dropped frame.

> **GATE — profile again with ~24 bobs live.** This is the real budget test. If it fails here, the
> lever is bob count and bob size, and DESIGN.md's enemy counts come down to match.
>
> **Run, and failed: 1,315 lines against a 296-line budget.** The pass that followed got it to 961
> and raised what a scrolling frame affords from 3 bobs to 4–5. Bob size turned out to be a weak
> lever (16x16 cost 34 lines against 32x32's 54) and bob count a strong one; bullets came off the
> blitter onto sprites entirely. DESIGN.md section 3 carries the numbers and the three findings.

### M3 — The map becomes real
- Attribute layer: `ATTR_SOLID`, `ATTR_WATER`, `ATTR_HAZARD`, `ATTR_TRIGGER`.
- Player-vs-map and bullet-vs-map collision.

**Done when:** walls stop you, walls stop bullets, water reads as hazard.

**Done.** The layer is derived from the tile indices through a table rather than authored beside
them, so art and collision cannot drift apart. Collision is an inset box, narrower than a tile so
one-tile doorways stay passable, with the two axes tested separately so diagonals slide along walls
instead of sticking. Water and hazard are observable on the HUD but not yet consequential -- acting
on them needs health, which is M4. See DESIGN.md's collision section.

### M4 — Enemies
- Enemy pool, spawn from map data, state machine: idle → chase → shoot → die.
- Damage in both directions, health, death animation.

**Done when:** **the first real gameplay loop exists.** You can walk into a room, get shot at,
shoot back, and clear it.

**Done.** Scrappers and Cogsmen stream in from a map-derived spawn table, close, shoot and die;
bullets carry an owner bit so one pool serves both sides; health is in hits and hazards now cost
some. Two numbers came out of measurement rather than choice: three enemies is what a scrolling
frame affords (four measured 362 lines against a 296 budget), and the bullet rate had to come down
because a sideways stream of thirteen bullets measured 632. DESIGN.md section 7 has the detail.

### M5 — Level structure and HUD
- Nodes, switches, gates, level exit.
- Brass and Chorley cake pickups.
- HUD panel in the copper-split region: health, Brass, class.

**Done when:** you can start a level, find the nodes, open the way, and reach the exit.

---

## Phase 2 — First release (M6)

### M6 — v0.1 "The Flat Iron"
The first build you can hand to somebody.

- World 1 tile set: market square, Market Street, St Laurence's, the arches.
- Four maps.
- Scrappers and Cogsmen.
- The Bellfounder boss.
- One playable class (the Mill-Hand — the all-rounder, so it reads as neutral).
- Title screen, World 1 music.

**Done when:** a stranger can load it and play four levels through to a boss.

> **GATE — is it fun?** This is the real question and this is the first moment you can honestly ask
> it. Everything after M6 multiplies whatever you have here by four worlds and six classes. If the
> core loop is flat, fix it now, while there is one tile set to redraw and not four.

---

## Phase 3 — Systems (M7-M8)

### M7 — Character building
- Six classes with the DESIGN.md stat lines.
- Astley Hall between-levels screen.
- Brass economy and per-class upgrade costs.
- Save/continue — password is cheaper than disk save and fits the era.

### M8 — Two players
- Second joystick, shared camera with clamping so neither player can be pushed off screen.
- The Curate's revive.
- CPU-controlled player 2 *(deferrable — see scope levers)*.

**→ v0.2 = v0.1 + classes + upgrades + co-op.**

---

## Phase 4 — Content (M9-M11)

Each world is the same shape of work and each one ships: tile set, four maps, ~6 enemies, a boss,
music. The engine does not change.

| Milestone | Release | World |
| --- | --- | --- |
| M9 | v0.3 | Botany Bay — the mill and the canal |
| M10 | v0.4 | Camelot — the abandoned park |
| M11 | v0.5 | Winter Hill — the climb and the mast |

Do Botany Bay first. It is the strongest world in the design and the most different from the Flat
Iron, so it is the one that proves the game has range.

---

## Phase 5 — Ship (M12)

### M12 — v1.0
- Intro, outro, credits.
- Disk build and loading. The doynax depacker is already in `support/`.
- **Testing on real hardware.** WinUAE is not the target; a real A500 is. Budget real time for this
  — timing, disk loading and memory behaviour all differ.

---

## The art and audio track

Runs in parallel from the moment M1 fixes the tile format. It does not block engine work, and
engine work does not block it.

| Asset | Volume | Notes |
| --- | --- | --- |
| Tile sets | 4 worlds x ~200 tiles | `gfx/convert.cmd` and KingCon already do this |
| Character bobs | 6 classes x 16 frames | 8 directions x 2 frames. **The largest single art job in the project** |
| Enemy bobs | ~24 types | Per-world sets |
| Bosses | 4 | Large, bespoke |
| Music | 5-6 P61 modules | One per world, plus title |

Character art is the volume risk. 96 character frames is a lot of pixel art before anything else
gets drawn, which is exactly why the class count is the first scope lever below.

---

## Scope levers

Pull these in order when time or RAM runs short. Listed worst-consequence-last on purpose.

1. **Six classes → three.** Halves the largest art job and keeps the mechanic intact.
2. **Four worlds → two.** Ship the Flat Iron and Botany Bay. They are the strongest pair and the
   game still has a beginning, a middle and an end.
3. **Four levels per world → three.**
4. **Drop CPU player 2.** Human co-op only.
5. **32 colours → 16.** Frees blitter time and chip RAM. Genuine last resort — it costs the look,
   and the look is most of what makes this read as Chaos Engine.

Note what is *not* on the list: the A500 target. That was fixed deliberately, and relaxing it to an
A1200 is not a scope lever, it is a different project.

---

## Standing rules

- Every milestone ends runnable under WinUAE, on the **A500** launch config — not AROS.
- Profile at M1, M2, M4, and once per world after that. Frame time only goes one way if unwatched.
- The `static_assert`s in `game/gamedefs.h` stay green. Growing a subsystem means raising its
  `BUDGET_*` define so the total is re-checked — never deleting the assert.
- Update [DESIGN.md](DESIGN.md) when a design decision changes. A stale bible is worse than none.

## Current position

**M5 is built and needs its A500 run.** It compiles clean and the level logic was checked
on the host against the real generated map, but nobody has played it under WinUAE yet. Until that
run, M5 is not done.

What landed:

- **Objects are tiles.** Nodes, gates, the exit, Brass and Chorley cakes are all map tiles, so
  none of them costs any per-frame time. `levelSetTile` is the one way to change the map: tile
  layer, attribute layer and, if it is loaded, the playfield. See DESIGN.md "Level structure".
- **A level with a route.** The deep canal channel and a new wall south of the mill are the
  barriers, and the bridges and wall openings are gated. Node 1 (market) opens the west bridge,
  node 2 (mill, north-east quarter) opens the moor wall, and node 3 (mast) opens the road home to
  the exit by the railway. The level restarts on clear, with the level number counting up.
- **Brass and cakes.** Brass is 10 a pickup, enemies drop it, and it is kept across levels. A cake
  restores 3 Stamina and stays put at full health.
- **The HUD is a panel.** It shows class, nodes, Brass, a Stamina bar that goes red at two, a
  message line and the level number. Colours 1-7 are swapped at the copper split, so the panel has
  brass, red and green. The profiler readout (`LINE`, `DRW`, `BOBS`) is still there, dimmed. The
  `SWHT` ground readout and the `FOE` count are gone.
- **Killed enemies stay dead.** Before this, a kill re-armed its spawn, which woke again the next
  frame, so rooms could never be cleared.

The host check, a 4-connected flood fill of the generated map, showed:

| State | Node 1 | Node 2 | Node 3 | Exit |
| --- | :-: | :-: | :-: | :-: |
| Start | reachable | — | — | reachable, sealed |
| Node 1 on | reachable | reachable | — | sealed |
| Node 2 on | reachable | reachable | reachable | sealed |
| Node 3 on | | | | open |

All 18 pickups were placed and reachable once the level was open. Touching the open exit cleared
the level, and the restart fired after the 150-frame pause.

**Next action: play M5 on the A500 config.** Check:

1. **The route plays as the table says:** node 1 is by the arch north of the start, the west
   bridge opens, and the mill's pipe gaps are passable for a 12-pixel box.
2. **A gate opening while it is on screen** appears at once and leaves no stale tile behind.
3. **The HUD:** no colour flash at the split, the bar colours are right, and messages clear.
4. **`LINE` while collecting and opening gates.** Those frames add a few tile blits and a HUD
   redraw on top of a frame that already peaks around 334.
5. **The level restart.** It is visibly redrawn rather than faded, which is expected, but it must
   not leave stale bobs behind or crash.

Then M6. Carry into it:

1. **Three enemies on screen is the ceiling.** The world designs have to be built against that.
2. **Enemies stop at range and never reposition.** That is the first thing to look at when M6's
   "is it fun?" gate asks the question.
3. **The level table is code.** `level.cpp` holds one hand-written level over the procedural map.
   M6's four Flat Iron maps want real map data. When it arrives, the table and `levelStart` stay,
   and only the terrain source changes.
4. **Level transitions are raw.** A fade belongs with M6's title screen work.

Left on the table from M2, unchanged: deferring the seam's second blit (~28 lines, against breaking
a verified invariant), and putting the player on sprites (four channels, worth doing when the class
art is real).
