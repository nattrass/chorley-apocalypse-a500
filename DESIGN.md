# Chorley Apocalypse — Design Bible

A top-down run-and-gun with character building, in the style of The Chaos Engine
(Bitmap Brothers, 1993), set in a post-apocalyptic Chorley, Lancashire.

Steampunk foundations, cyberpunk intrusion. Victorian industry that never stopped running,
and a signal coming off Winter Hill that nobody can switch off.

---

## 1. Premise

In 1887 a Chorley mill owner sank an engine beneath Botany Bay — a machine to drive every
loom on the Leeds & Liverpool canal from a single boiler. It worked. It has not stopped since.

The transmitter on Winter Hill was raised over its exhaust column. What went up the mast was
never only television. Everything inside the broadcast footprint — the town, the moor, the mill,
the dead theme park at Charnock Richard — has been running the Engine's instructions for
longer than anyone can account for. Machines that should be scrap are walking. People who go
up the hill come back with aerials.

You are two mercenaries paid in salvage to walk from the Flat Iron to the mast and shut it down.

The structure is Chaos Engine's: four worlds, four levels each, two players, six classes,
upgrades bought between levels. Reach the top of the hill, kill what is broadcasting.

## 2. What we are cloning, precisely

From The Chaos Engine, deliberately:

- **Two-player co-operative**, both on screen at once, camera tracking the midpoint. Player 2
  can be CPU-controlled. This is the signature of the game; design for it from day one even if
  second-player input lands later.
- **Six mercenary classes**, two picked per run. Each has a movement speed, a stamina pool,
  a special ability and a weapon upgrade ceiling.
- **Four stat tracks** bought between levels: Speed, Stamina, Special, Weapon.
- **Node/gate level structure.** Levels are not corridors. You find switches that open the way
  forward, backtrack through cleared ground, and the exit only lights once the level's nodes
  are triggered.
- **Muted, heavy art.** Chaos Engine is not colourful. It is brown, grey, olive and rust with
  very small amounts of extremely bright signal colour. The restraint is the whole look.

Deliberately *not* cloned: the fantasy-Victorian bestiary, and arbitrary map layouts. Chorley's
real geography is the level design.

## 3. Target and budget

**A500, 1MB, OCS. 68000 at 7MHz. 320x256 lowres, 5 bitplanes, 32 colours, 50Hz.**

The critical constraint: a 1MB A500 is 512KB chip + 512KB trapdoor slow RAM, and **slow RAM is
not DMA-accessible**. Bitplanes, bobs, tiles, copper lists, sample data and the module all have
to live in the 512KB chip half. Code, tile maps, enemy tables and precalc go in slow RAM.

### Chip RAM budget (512KB)

| Item | Bytes | Notes |
| --- | ---: | --- |
| Playfield, double-wide | 130,560 | 768x272x5 interleaved, 96 bytes/plane-row. Each incoming tile column is blitted twice so the display window never wraps mid-line. Three tiles of horizontal margin, one of them ahead of the camera so bobs at the left edge have somewhere to be clipped against |
| Tile sheet, 256 tiles | 40,960 | 16x16x5 interleaved, 160 bytes/tile |
| Player bobs, 2 classes loaded | 61,440 | 32x32, 8 directions x 2 frames, 1,920 bytes/frame with mask and the shift guard word |
| Enemy bobs | ~40,000 | Per-world set, loaded on level entry |
| Explosions | ~10,000 | 16x16. Bullets moved to hardware sprites at the M2 gate, pickups became tiles at M5 |
| HUD panel | 5,760 | 320x48x3 via copper split — fewer bitplanes below the play area, its own 8 colours loaded at the split |
| Music module | ~60,000 | P61, one per world |
| Copper lists | ~4,000 | Double buffered, plus the panel split |
| Blitter scratch / restore | ~10,000 | |
| Sprite chains + bullet sprite sheet | ~7,200 | Rebuilt per frame; see the sprite section below |
| **Total** | **369,920** | ~151KB headroom for level-specific assets |

The headroom is the point. Each Chaos Engine world has its own tile set and enemy set; a
per-world load into that ~158KB is what makes four visually distinct worlds affordable.
`game/gamedefs.h` holds these numbers as `static_assert`s, so the build fails rather than the
hardware if a subsystem outgrows its line.

**Reopened at M4 — see "the flicker" below.** **Settled at the M2 gate: stay double-wide.** The figure above buys a *double-wide* playfield, not
a double-buffered one — the two cost the same and only one is affordable. The gate measured the
frame at 4.2x its budget with 24 bobs live, and double buffering moves no blitter work whatever:
it would have bought a clean-looking 12Hz. The problem was never that the overrun was visible, it
was that the work did not fit, so the decision goes to the option that costs nothing in
throughput. Tearing gets judged again once the frame fits, at a bob count that actually runs.

Two consequences of single buffering are settled, though. Restoring behind a bob is done by
re-blitting the map tiles it covered rather than by saving the pixels underneath: the buffer is
indexed by world position, so the tiles *are* the backup, which costs no scratch RAM, survives
the playfield scrolling between the draw and the restore, and does not care in what order
overlapping bobs are drawn. And bobs are stored one word wider than they draw, because the
blitter shift that reaches a sub-word X has to put the pixels it shifts out somewhere -- that is
the 1,920 rather than 1,280 bytes per frame in the table above.

### Slow RAM (512KB)

Code, the tile maps (128x128 tile index + 128x128 attribute layer = 32KB per level), enemy
spawn tables, class stat tables, sine/atan precalc, and save/continue state.

### Performance budget

At 50Hz on a 7MHz 68000 a frame is roughly 128,000 cycles, and blitter time is the real currency.
The M2 gate measured it rather than estimating it, and the estimate this section used to carry was
wrong by more than 4x: "restore and redraw ~24 bobs at 32x32x5, plus a tile seam" was not close to
the whole budget, it was 4.6 times over it.

The unit is the raster line the frame's work finishes on, read off the HUD. Work starts at line 16
and the frame ends at 312, so the budget is **296 lines**.

| | at the gate | after the M2 optimisation pass |
| --- | ---: | ---: |
| 24 bobs, static camera | 1,315 | 961 |
| 24 bobs, scrolling | 1,437 | 1,022 |
| Cost per 32x32x5 bob | ~54 lines | ~37 lines |
| Fixed cost before any bob, scrolling | ~159 lines | ~136 lines |
| **Bobs that fit at 50Hz while scrolling** | **3** | **4–5** |

Three findings drove that pass, and they apply to every subsystem still to be written:

1. **`%` is a function call.** The 68000 has no 32-bit divide, so GCC lowers a modulo by a
   non-power-of-two into `__divsi3` — a few hundred cycles. The buffer-wrap arithmetic was calling
   it twice per tile and twice per bob, and roughly 45 of the 125 lines a column seam cost were
   that alone. `wrapMod()` in `game/gamedefs.h` replaces it with repeated subtraction. **Never
   write `%` in a per-frame path.**
2. **Blitter register writes cost more than a small blit does.** A tile transfer is 160 blitter
   cycles; writing the nine registers around it cost more than the transfer. Every tile blit in
   the game shares its minterm, masks, modulos and size, so `tileBlitBegin()` hoists them and the
   inner blit writes only the two pointers that vary.
3. **Halving a bob's size does not halve its cost.** 16x16 measured 34 lines against 32x32's 54 —
   75% less area for a 37% saving, because per-blit overhead and the restore's whole-tile
   granularity do not scale with area. Shrinking the art is a weak lever. Drawing fewer things is
   a strong one.

After that pass the frame is genuinely blitter-throughput-bound, which is where it should be. Every
remaining lever is a variation on "blit less": fewer bobs, or move objects off the blitter entirely.

Enemy counts therefore do **not** stay in the twenties. Four or five 32x32 bobs is what a scrolling
frame affords today, and that number is the constraint the world designs have to be built against
until something structural changes.

### The flicker, and the case for double buffering

The M2 gate deferred the tearing question until the frame fitted. M4 answered it, and the answer
is worse than tearing: **bobs strobe**.

Single buffering means an erased bob is genuinely gone from the screen until it is drawn again.
With the erase done in a block at the top of the frame, drawing did not start until raster line
262 under load — below the whole display window of lines 44–251. The raster painted every visible
line before a single bob went back, so bobs appeared on alternate fields: 25Hz flashing, the player
included.

Two structural changes cut it a long way without spending anything. The erase is now spread
through the draw phase, one rect per bob drawn, so a bob is absent only for its own redraw; and the
tile seam blit moved after the bobs, because it is ~56 lines of blitting in front of them and the
column it fills is off screen anyway. Start-of-drawing went from 262 to 118 under load and 120 to
68 when idle.

That is a large improvement and it is not a fix. Anything above screen row `DRW - 44` is still
painted before its bobs are drawn — the top 74 rows under load. **Only double buffering removes it,**
and the arithmetic says it cannot be paid for at 5 bitplanes:

| | per buffer | two buffers | headroom left |
| --- | ---: | ---: | ---: |
| 5 planes, double-wide, H=272 (today) | 130,560 | 261,120 | fails: ~0 |
| 5 planes, double-wide, H=240 | 115,200 | 230,400 | 54,528 |
| 4 planes, double-wide, H=240 | 92,160 | 184,320 | ~132,000 |

The budget assert wants 150KB of per-world headroom, and only the 4-bitplane row comes close. So
the choice is the one section 3 always said it would be: **16 colours, or a much thinner per-world
content budget.** Dropping to 4 bitplanes is scope lever 5 and the one that costs the look; it is
also the only row here that leaves room to build four worlds. This wants deciding before M6 commits
art to 32 colours, not after.

### Hardware sprites

Sprite DMA costs the blitter nothing, so anything that can ride a sprite stops competing for the
only resource that is scarce. **Bullets are on sprites.** What that buys and what it costs:

- OCS gives 8 channels, 16 pixels wide, any height, 3 colours plus transparent — which is exactly
  a bullet.
- The colours come from fixed triples in the upper half of the palette, and at 5 bitplanes the
  playfield owns those same registers. Bullets use channels 6 and 7, which share the single triple
  **29–31**. That is the entire price, and only the hazard stripes had to move (to colour 23).
  Going to four channels means also spending 25–27, which the Winter Hill signal tiles want.
- One channel carries many bullets down the screen by chaining their control words, but only one
  at a time: **two bullets whose rows overlap need two channels.** Bullets fired along a horizontal
  run all share a row band, so a sideways stream wants more channels than exist.
- Bullets that cannot get a channel fall back to being drawn as bobs. The worst case is therefore
  exactly the old cost and the common case is free. Firing downward, 24 bullets cost the blitter
  nothing: the HUD reads BOBS:01, line 154. Running and firing sideways, two go on sprites and the
  rest on bobs: BOBS:13, line 408.

That fallback is what makes the feature safe to build on. It also makes bullet rate and lifetime
performance parameters as much as feel parameters — a 24-bullet pool emptied sideways is still over
budget, and that is a tuning decision rather than an engine limit.

**The player is not on sprites, and could be.** 32 pixels wide at 15 colours needs two attached
pairs, so one player is four channels and two players is all eight — which is very likely why Chaos
Engine had exactly two. It also hands the whole upper palette to the player art. Worth revisiting
when the class art is real; not worth it against a placeholder.


### The collision layer

Built at M3. A second 128×128 byte layer beside the tile indices, in slow RAM (16KB each, neither
DMA-visible and neither needing to be), carrying four bits per tile: `ATTR_SOLID`, `ATTR_WATER`,
`ATTR_HAZARD`, `ATTR_TRIGGER`.

**It is derived, not authored.** `generateMapAttrs()` runs the tile layer through a table of what
each tile index *is*. Hand-authoring a second layer would mean the art and the collision drift
apart the first time a tile is repainted; a table cannot drift, because there is only one place
that says a brick wall is solid. When real level data arrives the table stays and only the tile
layer stops being procedural.

Where the two disagreed, the table won and the map was corrected: the canal bridge parapets used
the hazard-stripe tile, which is ground paint you walk straight over, and now use the warning
border (15), which is solid as well as hazardous. Market stalls are solid — waist-high clutter in
the art, but a top-down game reads anything you cannot walk through as a wall.

**Water is a hazard, not a wall.** You can walk into the canal and you can shoot across it. Only
`ATTR_SOLID` stops movement and only `ATTR_SOLID` kills a bullet. What being in water then *does*
needs the health system, so it arrives with M4; M3 makes the layer observable rather than
consequential, and the HUD reads the bits under the player as `SWHT`.

Three decisions worth keeping:

- **Collision is a box inset into the bob, and it must be narrower than a tile.** 12 pixels wide
  against a 16-pixel tile. Movement is 4 pixels straight and 2.75 diagonal so the player never
  lands tile-aligned; a box as wide as a tile would only fit through a one-tile doorway on the
  frame it happened to line up, and in practice would refuse to pass. The cost is that the bob
  overlaps a wall by a few pixels when pressed against one, which is the right way round — a
  character that clips a wall reads as fine, one that will not fit through a door reads as broken.
- **The two axes are tested and reverted separately.** Moving both and reverting both stops you
  dead on any diagonal into a wall. Testing them apart drops only the blocked component, which is
  what makes a diagonal slide along a wall instead of sticking to it.
- **Being inside solid ground does not trap you.** Every direction out of a solid tile is itself
  solid, so a bad spawn or a tile repainted under a standing player would be an unrecoverable
  lock. If the player's box already overlaps solid, movement is allowed unconditionally. This is
  not hypothetical: M3's first run spawned the player inside a market stall, and without the rule
  the game was simply unplayable.

**Revised at M5: deep water is a wall you can shoot across.** Level structure needs barriers, and
a canal you can wade straight through is not one. `ATTR_LOW` stops walkers but not bullets, and the
canal's middle channel carries it while its margins stay shallow and merely hurt. So "water is a
hazard, not a wall" still holds for shallow water. It is not true of the channel. `ATTR_LOW` is also
the right attribute for anything waist-high that should not block fire, and the market stalls are a
candidate if they ever want to stop being solid.

### Level structure

Built at M5. **Every level object is a map tile:** nodes, gates, the exit, Brass and Chorley cakes.
None of them is a bob or a sprite. That decision came straight out of the frame budget. A bob is
~37 raster lines and the frame has none to spare, and sprites cost palette entries and channels
that bullets are already using. A tile costs nothing per frame because it is background, so the
restore path redraws it for free. Changing one is a map write plus one tile blit into each buffer
half. The cost is that objects cannot move or animate, which nodes, gates and pickups do not need
to. It also takes pickups off `BUDGET_FX_BOBS`: they now live in tile sheet slots that were already
paid for.

- **Nodes are walked on, not shot.** Switching one on lights it and opens every gate in its group.
  The exit is sealed until every node is on, and touching it while sealed says so on the HUD.
- **Gates only open.** A gate closing on a player would trigger the "already inside solid ground"
  rule and let them walk through walls.
- **Pickups are placed by intent, not by exact coordinate.** The level table says where one is
  wanted, and placement takes the nearest plain floor within two tiles. A pickup never sits on a
  hazard or in a wall, and an edit to the terrain moves a pickup a little instead of losing it.
- **A cake is left on the floor at full Stamina.** Eating it would punish exactly the player who is
  doing well.
- **Killed enemies stay dead for the level, and drop Brass.** Before M5 a kill re-armed its spawn,
  and a spawn near the screen woke again the next frame, so no room could be cleared. With Brass
  drops that would also have been an endless money supply. An enemy that wanders off screen still
  goes back to sleep and returns.
- **Brass is a run-wide total**, kept across levels for M7's Astley Hall to spend.

The placeholder level asks for the Chaos Engine shape. Node 1 in the market opens a bridge. Node 2
is deep in the mill, whose pipes split the floor into quarters joined by one-tile gaps, and it opens
the wall onto the moor. Node 3 at the mast opens the road home, and the exit, visible and sealed
since the start, is back up by the railway. A flood fill of the generated map confirmed that each
node is unreachable until the one before it is on.
## 4. The four worlds

Real Chorley geography, walked outward and upward from the town centre. Each world is a tile
set, a palette shift, an enemy set and a boss.

### World 1 — The Flat Iron
Chorley town centre. The Flat Iron market square, Market Street, St Laurence's parish church,
the railway arches. Collapsed market stalls as cover, cobbles, shuttered shopfronts. The
teaching world: movement, shooting, nodes, the first gates.
**Boss:** the Bellfounder — St Laurence's bells, driven by the Engine, walking on a frame.

### World 2 — Botany Bay
The five-storey Victorian mill on the Leeds & Liverpool canal, and the canal itself. Locks and
towpaths outdoors, then interiors: loom floors, the boiler house, the drive shafts. Water is a
hazard, lock gates are switches, the mill's own machinery is the obstacle. This is the
steampunk core and should be the best-looking world in the game.
**Boss:** the Great Loom — a full-floor machine that fills the screen with shuttle fire.

### World 3 — Camelot
The abandoned theme park at Charnock Richard, shut since 2012, fibreglass castle rotting in a
field. Rusted coaster track, a drained log flume, the jousting arena, collapsed marquees. The
surreal world — brightest palette, most wrong. Funfair colours gone bad.
**Boss:** the Dragon — the coaster train itself, still running its circuit, still on the rails.

### World 4 — Winter Hill
The climb. Rivington Pike and the Terraced Gardens, up through bog and fog onto the moor, to
the transmitter mast. Sightlines cut to almost nothing by fog; the mast visible from every
level as a silhouette getting nearer. Cyberpunk finally surfaces here — the drones, the
aerial-grown things, the signal colours.
**Boss:** the Mast. Whatever has been broadcasting.

### Between levels — Astley Hall
The Jacobean hall in Astley Park is the safe house. Upgrade screen, class stats, Brass spent,
the map of how far you have got. The one warm, lit interior in the game.

### Landmarks to place as set pieces
Yarrow Valley, Healey Nab, Duxbury Park, Victory Park (Chorley FC), the hospital, the Coppull
mills, Frederick's, the railway station arches, the Big Lamp.

## 5. The six classes

Chaos Engine's archetypes recast as Lancashire industrial trades. Two are picked per run, and
only those two are loaded into chip RAM.

| Class | Speed | Stamina | Special | Weapon ceiling | Role |
| --- | :-: | :-: | --- | :-: | --- |
| **The Navvy** | 2 | 9 | Dynamite — heavy area damage | 6 | Canal digger. The tank. Slow, enormous stamina |
| **The Mill-Hand** | 4 | 7 | Steam vent — short-range cone, stuns | 7 | Loom worker. The all-rounder |
| **The Weaver** | 7 | 3 | Shuttle burst — very high rate of fire, brief | 8 | Fast, fragile, highest damage ceiling |
| **The Curate** | 4 | 6 | Ministry — heals and revives the other player | 5 | St Laurence's. Support, and the only class that can revive |
| **The Rambler** | 9 | 4 | Flare — reveals the map and marks nodes | 6 | Winter Hill trespasser. Fastest, the scout |
| **The Toff** | 5 | 5 | Hired gun — a temporary second shooter | 9 | Astley Hall gentry. Balanced, best ceiling, costliest upgrades |

Stats run 1-10 and behave as Chaos Engine's do: Speed is literal pixels-per-frame movement,
Stamina is both the health bar and how much a single hit takes off it.

The Curate's revive is what makes co-op matter mechanically. The Rambler's flare is what makes
the Winter Hill fog survivable. Class choice should change the run, not just the numbers.

## 6. Progression and economy

**Brass** is the currency — salvaged fittings, scrap, coin. Where there's muck there's brass.

- Brass drops from enemies and hides in the levels behind optional gates.
- Spent at Astley Hall between levels across the four tracks: Speed, Stamina, Special, Weapon.
- Costs escalate per point and scale per class — the Toff's weapon track reaches 9 but costs
  roughly double the Weaver's per point.
- **Chorley cakes** are the health pickup. Non-negotiable.
- Both players spend from a shared pot, which builds the co-op argument into the economy.

Weapon tiers, shared across classes and capped by the class ceiling:
single shot → twin → spread → piercing → homing → beam → overcharge.

## 7. Enemies

Per-world sets, roughly six types each plus the boss, loaded into the per-world budget.

- **Scrappers** — humans with jury-rigged guns. Fast, weak, everywhere. World 1.
- **Cogsmen** — clockwork automata that wind down and restart. Worlds 1-2.
- **Loom-Wights** — mill machinery walking on shuttle legs. World 2.
- **Boilers** — slow, huge, explode. Worlds 2-3.
- **Cast-offs** — fairground animatronics still running their routine. World 3.
- **Bog Hounds** — what the moor made. Fast, low, ambush out of standing water. World 4.
- **Mast Drones** — flying, ranged, the cyberpunk element. World 4.


### What M4 fixed in place

The first two types are built, and building them settled things the list above left open.

**Enemies have no walk cycle.** One frame per facing, and a death animation shared between types.
`BUDGET_ENEMY_BOBS` is 40,000 bytes and a full 8-direction 2-frame set is 30,720 *per type*, so two
animated types is half as much again as the reserve. Raising the reserve is not available either —
it drops the per-world headroom below the 150KB the budget assert insists on. Two types at eight
facings plus four shared death frames is 38,400, and that is the shape every future enemy set has
to take unless something else gives.

**Three enemies on screen, not twenty.** Measured, running and firing, against the 296-line budget:

| Enemies | Bobs | Raster line | |
| ---: | ---: | ---: | --- |
| 4 | 5 | 362 | over; hitches on every tile seam |
| 3 | 3 | 298 | fits |

The pool size is therefore the budget, not a ceiling with a draw cap under it — capping the draw
would mean enemies shooting you while invisible, which is worse than one that has not spawned.
Section 7's "roughly six types each" is still fine as an art brief; it is a claim about variety
across a world, not about how many stand in one room.

**Bullet rate is a performance parameter.** At the M2 values, speed 6 and one shot every 4 frames,
the screen held thirteen bullets; a sideways stream puts every one in the same sprite row band, so
eleven fell back to being bobs and the frame measured 632 lines. Speed 9 and one shot every 8
frames holds four or five. Bullets also went from two sprite channels to four, which cost three
palette entries rather than six because the art uses only colours 2 and 3 of each triple — see the
sprite section above.

**Stamina is hits.** DESIGN.md section 5 says Stamina is "both the health bar and how much a single
hit takes off it", which resolves as: the bar is Stamina units and a hit takes one. The Navvy's 9
means nine hits and the Weaver's 3 means three, which is the fragility the class table promises.
Enemies use the same unit: a Scrapper dies in 2, a Cogsman in 4.

**One thing that works but is not right yet.** Enemies close to about five tiles, stop, and shoot
from there without repositioning. It reads as static, and a player who stands still and fires one
way mostly misses. It is the first thing to look at when M6's "is it fun?" gate asks the question.
## 8. Art direction

32 colours, and the discipline is spending most of them on mud.

| Range | Count | Use |
| --- | :-: | --- |
| Greys | 8 | Stone, cobble, fog, concrete, the mast |
| Brick and rust | 6 | Mill, terraces, corroded iron |
| Moor greens and olive | 6 | Bog, grass, canal water, Rivington |
| Brass and copper | 4 | Machinery, pickups, the Engine |
| Signal | 4 | Cyan and magenta. The broadcast. Used *sparingly* — these are the only saturated colours in the game and they should always mean something |
| UI and sprite | 4 | HUD, player highlights |

Per-world palette shifts happen inside that structure: Botany Bay pushes brick and brass,
Camelot pushes the signal range towards funfair reds, Winter Hill desaturates nearly everything
to grey and lets only the signal colours through the fog.

Copper gradients do the sky and the fog. The existing `copper2` bar code is the seed of this.

## 9. Engine milestones

Summarised here for design context. **[PLAN.md](PLAN.md) is the authority on build order**, with
per-milestone completion criteria, the profiling gates and the scope levers.

1. **Scrolling tilemap.** 4-way hardware scroll, 352x272 double-buffered playfield, 16x16 tiles,
   edge tile blitting, copper-split HUD panel. Nothing else. This is the technical risk.
2. **Player.** One character, 8-direction movement and independent 8-direction fire, bob draw
   and restore, camera tracking.
3. **Collision and map.** Tile attribute layer — solid, water, hazard, trigger. Bullets, walls.
4. **Enemies.** Spawn tables, a simple state machine, damage in both directions.
5. **Two players.** Second input, shared camera, the Curate's revive.
6. **The RPG layer.** Brass, the Astley Hall upgrade screen, class stats, save/continue.
7. **Content.** Tile sets, maps and enemies per world, boss by boss.

Milestone 1 decides whether this is possible on the target. Build it first and profile it on
the A500 configuration before committing to any of the rest.
