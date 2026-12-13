// Chorley Apocalypse - core geometry and the chip RAM budget.
//
// Target is a 1MB A500: 512KB chip + 512KB trapdoor slow RAM. Slow RAM is NOT DMA-visible,
// so every bitplane, bob, tile, copper list and sample has to fit the 512KB chip half.
// The static_asserts at the bottom are the budget from DESIGN.md section 3, made executable
// so it fails the build rather than failing on hardware.

#pragma once

// --- Display -------------------------------------------------------------------------------

#define SCREEN_W        320
#define SCREEN_H        256
#define BITPLANES       5                       // 32 colours, OCS lowres

#define HUD_H           48                      // status panel, copper-split to fewer planes
#define HUD_BITPLANES   3
#define VIEW_H          (SCREEN_H - HUD_H)      // 208 visible rows of playfield

// --- Tiles ---------------------------------------------------------------------------------

#define TILE_SIZE       16
#define TILE_BYTES      (TILE_SIZE / 8 * TILE_SIZE * BITPLANES)   // 160, interleaved
#define TILE_COUNT      256
#define TILE_COUNT_USED 38                      // indices the placeholder art and the attr table define
#define TILESHEET_BYTES (TILE_BYTES * TILE_COUNT)

// Level objects are tiles, not bobs. A pickup, a node, a gate or the exit costs nothing per frame:
// it is part of the background, so the restore path already redraws it for free, and changing one
// is a map write plus one tile blit into each buffer half. Tiles from here up are objects -- they
// draw without the debug badge and border, because a gate three tiles wide has to read as one gate.
#define TILE_DEEP_WATER    11
#define TILE_FIRST_OBJECT  30
#define TILE_NODE_OFF      30
#define TILE_NODE_ON       31
#define TILE_GATE_SHUT     32
#define TILE_GATE_OPEN     33
#define TILE_EXIT_SEALED   34
#define TILE_EXIT_OPEN     35
#define TILE_BRASS         36
#define TILE_CAKE          37

// --- Playfield -----------------------------------------------------------------------------
//
// Double-wide buffer. Every incoming tile column is blitted twice, at x and x + PLAYFIELD_W/2,
// so the display window never has to wrap horizontally mid-line: we scroll the bitplane
// pointer across the first half, then jump it back by half a buffer, which is invisible
// because the content is duplicated. Costs 2x horizontal memory and buys a hitch-free
// infinite horizontal scroll.
//
// Vertical wrap is handled by a copper split that rewrites the bitplane pointers back to the
// top of the buffer at the wrap line, so the buffer only needs screen height + margin.

#define PLAYFIELD_HALF_W 384                    // 24 tiles: screen + 3 tiles of margin
#define PLAYFIELD_W      (PLAYFIELD_HALF_W * 2) // 768
#define PLAYFIELD_H      272                    // 17 tiles: view + margin

// Tile grid of one buffer half, and the buffer's world window.
//
// The buffer slot for map column c is always c % BUF_COLS, and for map row r always r % BUF_ROWS
// -- that mapping is what puts world pixel x at buffer pixel x % PLAYFIELD_HALF_W. What the
// margin buys is *which* columns are loaded: the window is anchored BUF_ANCHOR tiles before the
// camera tile, so a bob straddling the left or top screen edge still has buffer to be clipped
// against instead of wrapping round to the opposite edge.
//
//   columns loaded: [camTileX - BUF_ANCHOR, camTileX - BUF_ANCHOR + BUF_COLS - 1]
//   rows    loaded: [camTileY - BUF_ANCHOR, camTileY - BUF_ANCHOR + BUF_ROWS - 1]

#define BUF_COLS        (PLAYFIELD_HALF_W / TILE_SIZE)   // 24
#define BUF_ROWS        (PLAYFIELD_H / TILE_SIZE)        // 17
#define BUF_ANCHOR      1                                // tiles of margin before the camera tile

#define VIEW_COLS       (SCREEN_W / TILE_SIZE + 1)       // 21 columns can be on screen at once
#define VIEW_ROWS       (VIEW_H / TILE_SIZE + 1)         // 14 rows can be on screen at once

#define PLAYFIELD_ROW_BYTES  (PLAYFIELD_W / 8)                        // 96 per plane-row
#define PLAYFIELD_LINE_BYTES (PLAYFIELD_ROW_BYTES * BITPLANES)        // 480, interleaved
#define PLAYFIELD_BYTES      (PLAYFIELD_LINE_BYTES * PLAYFIELD_H)     // 130,560

#define PLAYFIELD_MODULO (PLAYFIELD_ROW_BYTES * (BITPLANES - 1) + (PLAYFIELD_ROW_BYTES - SCREEN_W / 8))

// Wrapping a world coordinate into a buffer slot, without a divide.
//
// The 68000 has no 32-bit division, so GCC lowers `%` to a __divsi3 call -- a software routine
// costing a few hundred cycles. The tile path was paying two of those per tile and the bob path
// two per bob, which measured as roughly 45 of the 125 raster lines a column seam was costing.
// None of the moduli here are powers of two (BUF_COLS 24, BUF_ROWS 17, PLAYFIELD_H 272,
// PLAYFIELD_HALF_W 384), so masking is out -- but every value handed to these is already within
// a few periods of the range, so repeated subtraction is both exact and an order of magnitude
// cheaper than the call.
__attribute__((always_inline)) static inline int wrapMod(int v, int m) {
	while (v >= m) v -= m;
	while (v < 0)  v += m;
	return v;
}

// --- Map -----------------------------------------------------------------------------------
// Tile index layer + attribute layer, both in slow RAM.

#define MAP_W           128
#define MAP_H           128
#define MAP_BYTES       (MAP_W * MAP_H)         // per layer

// Attribute bits for the collision layer
#define ATTR_SOLID      (1 << 0)
#define ATTR_WATER      (1 << 1)
#define ATTR_HAZARD     (1 << 2)
#define ATTR_TRIGGER    (1 << 3)                // a node: walk onto it to switch it on
#define ATTR_LOW        (1 << 4)                // stops walkers, not bullets: deep water
#define ATTR_PICKUP     (1 << 5)                // Brass or a Chorley cake
#define ATTR_EXIT       (1 << 6)                // the level exit, sealed or open

// What stops a walker. Bullets test ATTR_SOLID alone, which is the whole difference between a wall
// and the canal: you cannot wade the deep channel, but you can shoot across it.
#define ATTR_BLOCKS_WALK (ATTR_SOLID | ATTR_LOW)

// Anything the player can touch for an effect. One test of this against the ground under the
// player is all a frame costs when there is nothing there, which is nearly every frame.
#define ATTR_OBJECT     (ATTR_TRIGGER | ATTR_PICKUP | ATTR_EXIT)

// --- Level structure -------------------------------------------------------------------------
// Fixed-size tables in slow RAM. MAX_PICKUPS covers the placed pickups plus the Brass enemies
// drop; a drop that finds the table full is simply not made.
#define MAX_NODES       8
#define MAX_GATES       8
#define MAX_PICKUPS     32

// The player's collision box, inset into the 32x32 bob. A top-down character collides on the
// ground it stands on, not on its head and shoulders, so the box is narrower than the sprite and
// sits low in it -- that is what lets you walk a shoulder past a wall corner without catching.
//
// The width is the load-bearing number and 12 is not arbitrary: **the box has to be narrower than
// a tile**, or a one-tile gap becomes impassable. Movement is 4 pixels straight and 2.75 diagonal,
// so the player never lands tile-aligned; a 16-wide box in a 16-wide doorway would only fit on the
// one frame it happened to line up, and in practice would simply refuse to go through. 12 leaves
// 4 pixels of slack. The cost is that the bob visibly overlaps a wall by a few pixels when it is
// pressed against one, which is the right way round -- a character that clips a wall reads as
// fine, one that will not fit through a door reads as broken.
#define PLAYER_BOX_X    10
#define PLAYER_BOX_Y    14
#define PLAYER_BOX_W    12
#define PLAYER_BOX_H    14

// Bullets collide on a small box about their centre rather than a point, so a shot along a wall
// does not slip between two tiles' worth of sampling.
#define BULLET_BOX_X    5
#define BULLET_BOX_Y    5
#define BULLET_BOX_W    6
#define BULLET_BOX_H    6

// --- Bobs ----------------------------------------------------------------------------------
// Interleaved with an interleaved mask, same layout as bob.bpl: each plane row is followed by
// a copy of the mask row.
//
// A bob is stored one word wider than it draws. The blitter shifts A and B right to reach a
// sub-word X, and the pixels shifted out of the last word have to land somewhere -- that guard
// word is where. Without it a bob could only be drawn on 16-pixel boundaries.

#define BOB_W           32
#define BOB_H           32
#define BOB_WORDS       (BOB_W / 16 + 1)                             // 3: 2 of bob, 1 of guard
#define BOB_ROW_BYTES   (BOB_WORDS * 2 * 2)                          // 12: data words then mask
#define BOB_FRAME_BYTES (BOB_H * BITPLANES * BOB_ROW_BYTES)          // 1,920

#define BOB_DIRECTIONS  8
#define BOB_ANIM_FRAMES 2
#define CLASS_BOB_BYTES (BOB_FRAME_BYTES * BOB_DIRECTIONS * BOB_ANIM_FRAMES)   // 30,720
#define PLAYERS_LOADED  2                       // only the two picked classes live in chip

// Bullets are 16x16 in the same layout, one frame per direction, no animation.

#define BULLET_W           16
#define BULLET_H           16
#define BULLET_WORDS       (BULLET_W / 16 + 1)                       // 2: 1 of bob, 1 of guard
#define BULLET_ROW_BYTES   (BULLET_WORDS * 2 * 2)                    // 8
#define BULLET_FRAME_BYTES (BULLET_H * BITPLANES * BULLET_ROW_BYTES) // 640
#define BULLET_SHEET_BYTES (BULLET_FRAME_BYTES * BOB_DIRECTIONS)     // 5,120

#define MAX_BULLETS        24                   // the pool, and the M2 gate bob count

// --- Enemies -------------------------------------------------------------------------------
//
// Enemies are 32x32 bobs like the player, but with **no walk cycle**: one frame per facing.
// That is a budget decision, not an art one. BUDGET_ENEMY_BOBS is 40,000 bytes and a full
// 8-direction 2-frame set is 30,720 per type, so two types with animation is 61,440 -- half as
// much again as the reserve. Raising the reserve is not available either: it would take the
// per-world headroom below the 150KB the assert at the bottom of this file insists on. So:
// eight facings, one frame each, and a death animation shared between both types.
//
//   2 types x 8 facings x 1,920  = 30,720
//   4 shared death frames x 1,920 =  7,680
//                                   ------
//                                   38,400   inside the 40,000 reserve

// The pool size *is* the frame budget, not a generous ceiling with a draw cap under it. A bigger
// pool would not buy bigger fights, it would buy dropped frames -- and capping the draw instead
// would mean enemies that shoot you while invisible, which is worse than one that has not spawned
// yet. Spawns that find no free slot stay asleep and are retried, so slots free up as the camera
// leaves them behind.
//
// Three is measured, not guessed. Running east and firing, against a 296 line budget:
//
//   4 enemies   BOBS:05   line 362   over, and it hitches on every tile seam
//   3 enemies   BOBS:03   line 298   fits
//
// M2's "four or five bobs" was the drawing cost alone; the enemy state machine, the collision
// tests and the sprite build spend the rest of the difference. The player plus three is what a
// scrolling frame with shooting in it actually affords.
#define MAX_ENEMIES           3
#define ENEMY_TYPES           2                  // 0 = Scrapper, 1 = Cogsman
#define ENEMY_DEATH_FRAMES    4
#define ENEMY_SHEET_FRAMES    (ENEMY_TYPES * BOB_DIRECTIONS + ENEMY_DEATH_FRAMES)
#define ENEMY_SHEET_BYTES     (BOB_FRAME_BYTES * ENEMY_SHEET_FRAMES)

// Where the death frames start, after both types' facing sets.
#define ENEMY_DEATH_FRAME0    (ENEMY_TYPES * BOB_DIRECTIONS)

// Spawn points are map data, generated beside the tile and attribute layers and living in slow
// RAM with them. Three bytes each, so the whole table is smaller than a single bob frame.
#define MAX_SPAWNS           64

// Enemies wake when their spawn point comes within this much of the *screen*, and are returned
// to the pool when they get this far beyond it. The gap between the two is hysteresis: without
// it an enemy sitting exactly on the boundary would respawn every frame the camera jittered.
#define SPAWN_WAKE_MARGIN    48
#define SPAWN_SLEEP_MARGIN  160

// The M2 gate wants ~24 bobs live. Holding fire gets close, but not reliably and not with them
// all on screen, so T spawns a screen-filling grid of 32x32 bobs: STRESS_BOBS plus the player.
// It lives here rather than in player.h because the shared draw list has to be sized for it.
#define STRESS_BOBS          23

// The widest health bar the HUD has to draw: the Navvy's Stamina of 9, from DESIGN.md section 5.
// The bar is sized for the class ceiling so the panel layout does not move when classes change.
#define PLAYER_STAMINA_MAX    9

#define HUD_BYTES       (SCREEN_W / 8 * HUD_H * HUD_BITPLANES)       // 5,760

// --- Chip RAM budget -----------------------------------------------------------------------
// Reserves for subsystems not yet written, so the budget stays honest as they land.

// Sprite chains and the bullet sprite sheet. Both are DMA-visible, so both are chip. The
// numbers are derived in sprites.h; repeated here because gamedefs.h is the budget and must
// not depend on a header that depends on it.
#define BUDGET_SPRITES       7200

#define BUDGET_ENEMY_BOBS   40000
#define BUDGET_FX_BOBS      10000
#define BUDGET_MODULE       60000
#define BUDGET_COPPERLISTS   4000
#define BUDGET_SCRATCH      10000

#define CHIP_BUDGET_TOTAL ( \
	PLAYFIELD_BYTES + \
	TILESHEET_BYTES + \
	(CLASS_BOB_BYTES * PLAYERS_LOADED) + \
	HUD_BYTES + \
	BUDGET_SPRITES + \
	BUDGET_ENEMY_BOBS + BUDGET_FX_BOBS + BUDGET_MODULE + \
	BUDGET_COPPERLISTS + BUDGET_SCRATCH)

#define CHIP_AVAILABLE  (512 * 1024)

// The playfield must be a whole number of tiles in both axes or the edge blitter has to
// handle partial tiles, which it does not.
static_assert(PLAYFIELD_HALF_W % TILE_SIZE == 0, "playfield half-width must be a whole tile count");
static_assert(PLAYFIELD_H % TILE_SIZE == 0, "playfield height must be a whole tile count");

// attrAtBox() tests four corners, which is only exact while a box fits inside two tiles on each
// axis. Grow a box past a tile and it could straddle three, and the middle one would go untested.
static_assert(PLAYER_BOX_W <= TILE_SIZE && PLAYER_BOX_H <= TILE_SIZE,
	"player collision box must fit within one tile so the four-corner test stays exact");
static_assert(BULLET_BOX_W <= TILE_SIZE && BULLET_BOX_H <= TILE_SIZE,
	"bullet collision box must fit within one tile so the four-corner test stays exact");

// Margin of at least one tile each way, or a scroll step can outrun the edge blit.
static_assert(PLAYFIELD_HALF_W >= SCREEN_W + TILE_SIZE, "playfield needs >=1 tile of horizontal margin");
static_assert(PLAYFIELD_H >= VIEW_H + TILE_SIZE, "playfield needs >=1 tile of vertical margin");

// Bob clipping needs margin on both sides of the view, not only after it. Before the view it
// comes from BUF_ANCHOR; after it, from whatever the view leaves over. A bob blit is BOB_WORDS
// wide, so the trailing margin has to cover a whole blit and not merely the bob.
static_assert(BUF_ANCHOR >= 1, "a bob at the left or top screen edge has no buffer to clip against");
static_assert(BUF_COLS - BUF_ANCHOR - VIEW_COLS >= BOB_WORDS - 1,
	"not enough columns after the view for a bob blit at the right screen edge");
static_assert(BUF_ROWS - BUF_ANCHOR - VIEW_ROWS >= BOB_H / TILE_SIZE,
	"not enough rows after the view for a bob at the bottom screen edge");

static_assert(PLAYFIELD_BYTES == 130560, "playfield size drifted from the DESIGN.md budget");
static_assert(CLASS_BOB_BYTES == 30720, "class bob size drifted from the DESIGN.md budget");

// The whole point: if a subsystem grows past the target, fail here and not on an A500.
// The enemy art has to fit the reserve it is counted against. If this fires, the answer is to
// cut frames or facings -- raising BUDGET_ENEMY_BOBS pushes the per-world headroom below 150KB
// and trips the assert below instead.
static_assert(ENEMY_SHEET_BYTES <= BUDGET_ENEMY_BOBS,
	"enemy bob sheet does not fit BUDGET_ENEMY_BOBS");

static_assert(CHIP_BUDGET_TOTAL < CHIP_AVAILABLE, "chip RAM budget exceeded for a 512KB chip A500");
static_assert(CHIP_AVAILABLE - CHIP_BUDGET_TOTAL > 150000,
	"less than 150KB left for per-world tile sets and enemies");
