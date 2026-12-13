#include "enemy.h"
#include "player.h"
#include "map.h"
#include "level.h"

// Enemies are the same 32x32 bob as the player, so they collide on the same inset box. See the
// note on PLAYER_BOX_W in gamedefs.h for why that box has to be narrower than a tile.

// Scrapper: fast, weak, everywhere. Notices you from a long way off and closes hard.
// Cogsman: slower and tougher, and every few seconds it winds down and stands there, which is
// the opening you are meant to use.
const EnemyKind enemyKinds[ENEMY_TYPES] = {
	//        speed health fire aggro range wind  windLen
	/* 0 */ {     3,     2,  30,    9,    5,   0,      0 },   // Scrapper
	/* 1 */ {     2,     4,  45,    7,    4, 150,     50 },   // Cogsman
};

struct Enemy {
	int   x, y;          // world position of the bob top-left, 1/16 pixel
	short spawn;         // index into the spawn table, so it can be re-woken later
	UBYTE type;
	UBYTE state;
	UBYTE facing;
	UBYTE health;
	UBYTE fireTimer;
	UBYTE windTimer;
	UBYTE deathTimer;
	bool  active;
};

// A spawn is asleep until the camera comes near it, awake while its enemy is live, and dead once
// that enemy has been killed. Asleep is the only state that can wake: an enemy that wanders off
// screen goes back to sleep and returns, but one that was killed stays killed for the level.
// Before M5 a kill re-armed the spawn, and since a spawn is by definition near the screen it was
// back the next frame -- no room could ever be cleared, and with Brass drops it would have been
// a mint.
enum { SPAWN_ASLEEP = 0, SPAWN_AWAKE, SPAWN_DEAD };

static Enemy       enemies[MAX_ENEMIES];
static const UBYTE* spawnTable;
static int          spawnCount;
static UBYTE        spawnAwake[MAX_SPAWNS];   // SPAWN_ASLEEP / AWAKE / DEAD

// --- helpers ---------------------------------------------------------------------------------

static inline int iabs(int v) { return v < 0 ? -v : v; }

// Chebyshev distance. Ranges here are "does it notice you" and "is it close enough to stop and
// shoot", neither of which wants a square root, and a square distance would overflow nothing but
// would still cost two multiplies per enemy per frame for no gain in feel.
static inline int chebyshev(int dx, int dy) {
	const int ax = iabs(dx), ay = iabs(dy);
	return ax > ay ? ax : ay;
}

// The eight-way facing that points along (dx, dy). Diagonal whenever neither axis is more than
// twice the other, which splits the circle into eight roughly equal sectors.
static int dirFromDelta(int dx, int dy) {
	const int ax = iabs(dx), ay = iabs(dy);
	const bool xCounts = ax * 2 > ay;
	const bool yCounts = ay * 2 > ax;
	if (yCounts && !xCounts) return dy < 0 ? 0 : 4;
	if (xCounts && !yCounts) return dx > 0 ? 2 : 6;
	if (dx > 0)              return dy < 0 ? 1 : 3;
	return dy < 0 ? 7 : 5;
}

static bool enemySolidAt(const UBYTE* attrs, int fpX, int fpY) {
	const int x = (fpX >> FP_SHIFT) + PLAYER_BOX_X;
	const int y = (fpY >> FP_SHIFT) + PLAYER_BOX_Y;
	return (attrAtBox(attrs, x, y, PLAYER_BOX_W, PLAYER_BOX_H) & ATTR_BLOCKS_WALK) != 0;
}

// Same axis-at-a-time rule as the player: the blocked component is dropped and the free one still
// happens, so an enemy closing diagonally slides along a wall instead of pinning itself to it.
// Without that they pile up on the first corner between them and the player and never arrive.
static void enemyMove(Enemy* e, const UBYTE* attrs, int dx, int dy) {
	const bool stuck = enemySolidAt(attrs, e->x, e->y);
	const int nx = e->x + dx;
	if (stuck || !enemySolidAt(attrs, nx, e->y)) e->x = nx;
	const int ny = e->y + dy;
	if (stuck || !enemySolidAt(attrs, e->x, ny)) e->y = ny;
}

// --- spawn table -----------------------------------------------------------------------------

int generateEnemySpawns(const UBYTE* map, const UBYTE* attrs, UBYTE* spawns) {
	(void)map;
	int n = 0;

	// A coarse stride, not a dense scatter. The frame affords three or four bobs on screen at
	// once, so spawns want to be far enough apart that walking into one room does not wake six
	// of them. 11 tiles is a little under a screen width and is coprime with the map's 6 tile
	// stall grid, so the points do not all land on the same kind of ground.
	for (int ty = 6; ty < MAP_H - 6 && n < MAX_SPAWNS; ty += 11) {
		for (int tx = 6; tx < MAP_W - 6 && n < MAX_SPAWNS; tx += 11) {
			// Nudge each point off the lattice so the layout does not read as a grid.
			const int jx = tx + ((tx * 7 + ty * 3) & 3);
			const int jy = ty + ((tx * 5 + ty * 11) & 3);
			if (jx >= MAP_W - 2 || jy >= MAP_H - 2) continue;

			// Standing room only: an enemy spawned in a wall or in the canal is either stuck or
			// drowning before the player ever sees it, and one spawned on a node or a pickup
			// would be standing on the thing the player came for.
			if (getMapAttr(attrs, jx, jy) != 0) continue;

			// The whole body has to fit, not just the centre tile.
			if (getMapAttr(attrs, jx + 1, jy) & ATTR_BLOCKS_WALK) continue;
			if (getMapAttr(attrs, jx, jy + 1) & ATTR_BLOCKS_WALK) continue;

			spawns[n * 3 + 0] = (UBYTE)jx;
			spawns[n * 3 + 1] = (UBYTE)jy;
			spawns[n * 3 + 2] = (UBYTE)((jx + jy) & 1);   // alternate the two types
			n++;
		}
	}
	return n;
}

void enemiesInit(const UBYTE* spawns, int count) {
	spawnTable = spawns;
	spawnCount = count;
	for (int i = 0; i < MAX_ENEMIES; i++) enemies[i].active = false;
	for (int i = 0; i < MAX_SPAWNS; i++)  spawnAwake[i] = 0;
}

// --- the state machine -----------------------------------------------------------------------

static void wakeSpawns(int camX, int camY) {
	for (int s = 0; s < spawnCount; s++) {
		if (spawnAwake[s]) continue;

		const int wx = spawnTable[s * 3 + 0] * TILE_SIZE;
		const int wy = spawnTable[s * 3 + 1] * TILE_SIZE;
		if (wx < camX - SPAWN_WAKE_MARGIN || wx > camX + SCREEN_W + SPAWN_WAKE_MARGIN) continue;
		if (wy < camY - SPAWN_WAKE_MARGIN || wy > camY + VIEW_H  + SPAWN_WAKE_MARGIN) continue;

		for (int i = 0; i < MAX_ENEMIES; i++) {
			if (enemies[i].active) continue;
			Enemy* e = &enemies[i];
			e->x          = wx * FP_ONE;
			e->y          = wy * FP_ONE;
			e->spawn      = (short)s;
			e->type       = spawnTable[s * 3 + 2];
			e->state      = ENEMY_IDLE;
			e->facing     = 4;
			e->health     = enemyKinds[e->type].health;
			e->fireTimer  = 0;
			e->windTimer  = 0;
			e->deathTimer = 0;
			e->active     = true;
			spawnAwake[s] = SPAWN_AWAKE;
			break;
		}
		// No free slot: leave the spawn asleep and try again next frame. The pool is the cap on
		// how much can be live at once, which is the same thing as the cap on frame cost.
	}
}

void enemiesUpdate(const UBYTE* attrs, int camX, int camY, int playerWX, int playerWY,
                   bool playerAlive, short frame) {
	(void)frame;
	wakeSpawns(camX, camY);

	for (int i = 0; i < MAX_ENEMIES; i++) {
		Enemy* e = &enemies[i];
		if (!e->active) continue;

		const int ex = e->x >> FP_SHIFT;
		const int ey = e->y >> FP_SHIFT;

		// Death plays out wherever it happened, then frees the slot. The spawn stays spent.
		if (e->state == ENEMY_DYING) {
			if (++e->deathTimer >= ENEMY_DEATH_FRAMES * 6) {
				e->active = false;
				spawnAwake[e->spawn] = SPAWN_DEAD;
			}
			continue;
		}

		// Well off screen: put it back in the pool and let the spawn re-arm. The sleep margin is
		// much wider than the wake margin so an enemy at the edge does not flicker in and out.
		if (ex < camX - SPAWN_SLEEP_MARGIN || ex > camX + SCREEN_W + SPAWN_SLEEP_MARGIN ||
		    ey < camY - SPAWN_SLEEP_MARGIN || ey > camY + VIEW_H  + SPAWN_SLEEP_MARGIN) {
			e->active = false;
			spawnAwake[e->spawn] = SPAWN_ASLEEP;
			continue;
		}

		const EnemyKind* k = &enemyKinds[e->type];
		const int dx = playerWX - ex;
		const int dy = playerWY - ey;
		const int dist = chebyshev(dx, dy);

		if (e->fireTimer) e->fireTimer--;

		// Clockwork: the Cogsman winds down on its own clock regardless of what it was doing,
		// and cannot act at all until it has wound back up.
		if (k->windPeriod) {
			if (e->state == ENEMY_WINDING) {
				if (++e->windTimer >= k->windLength) {
					e->windTimer = 0;
					e->state = ENEMY_CHASE;
				}
				continue;
			}
			if (e->state != ENEMY_IDLE && ++e->windTimer >= k->windPeriod) {
				e->windTimer = 0;
				e->state = ENEMY_WINDING;
				continue;
			}
		}

		if (!playerAlive) {
			e->state = ENEMY_IDLE;
			continue;
		}

		switch (e->state) {
		case ENEMY_IDLE:
			if (dist <= k->aggroTiles * TILE_SIZE) e->state = ENEMY_CHASE;
			break;

		case ENEMY_CHASE:
			e->facing = (UBYTE)dirFromDelta(dx, dy);
			if (dist <= k->rangeTiles * TILE_SIZE) {
				e->state = ENEMY_SHOOT;
			} else {
				const int step = k->speed * FP_ONE;
				enemyMove(e, attrs, dirX[e->facing] * step / 16, dirY[e->facing] * step / 16);
			}
			break;

		case ENEMY_SHOOT:
			e->facing = (UBYTE)dirFromDelta(dx, dy);
			// Back to chasing the moment the player opens the range, so you can pull them
			// through a doorway rather than trading shots across a room.
			if (dist > k->rangeTiles * TILE_SIZE + TILE_SIZE) {
				e->state = ENEMY_CHASE;
			} else if (e->fireTimer == 0) {
				spawnBulletFrom(ex, ey, e->facing, BULLET_ENEMY);
				e->fireTimer = k->fireInterval;
			}
			break;

		default:
			break;
		}
	}
}

// --- damage ----------------------------------------------------------------------------------

bool enemiesHit(int wx, int wy, int w, int h, int damage) {
	for (int i = 0; i < MAX_ENEMIES; i++) {
		Enemy* e = &enemies[i];
		if (!e->active || e->state == ENEMY_DYING) continue;

		// Hit box is the same inset body box the enemy walks on, so a shot that visually passes
		// over a shoulder misses, which is what the player expects from the silhouette.
		const int bx = (e->x >> FP_SHIFT) + PLAYER_BOX_X;
		const int by = (e->y >> FP_SHIFT) + PLAYER_BOX_Y;
		if (wx + w <= bx || wx >= bx + PLAYER_BOX_W) continue;
		if (wy + h <= by || wy >= by + PLAYER_BOX_H) continue;

		if (e->health > damage) {
			e->health = (UBYTE)(e->health - damage);
		} else {
			e->health     = 0;
			e->state      = ENEMY_DYING;
			e->deathTimer = 0;
			// Brass where it fell, under its feet rather than under its head. The death puff
			// plays over the top of it, which is the right order to see them in.
			levelDropBrass(bx + PLAYER_BOX_W / 2, by + PLAYER_BOX_H / 2);
		}
		return true;
	}
	return false;
}

// --- drawing ---------------------------------------------------------------------------------

int enemiesDraw(const RenderCtx* ctx, const UBYTE* enemySheet) {
	int count = 0;

	for (int i = 0; i < MAX_ENEMIES; i++) {
		const Enemy* e = &enemies[i];
		if (!e->active) continue;

		const int wx = e->x >> FP_SHIFT;
		const int wy = e->y >> FP_SHIFT;
		if (wx + BOB_W <= ctx->camX || wx >= ctx->camX + SCREEN_W) continue;
		if (wy + BOB_H <= ctx->camY || wy >= ctx->camY + VIEW_H)   continue;

		int frame;
		if (e->state == ENEMY_DYING) {
			int f = e->deathTimer / 6;
			if (f >= ENEMY_DEATH_FRAMES) f = ENEMY_DEATH_FRAMES - 1;
			frame = ENEMY_DEATH_FRAME0 + f;
		} else {
			frame = e->type * BOB_DIRECTIONS + e->facing;
		}

		if (bobDrawTracked(ctx, enemySheet + frame * BOB_FRAME_BYTES, BOB_WORDS, BOB_H, wx, wy))
			count++;
	}

	return count;
}

// --- procedural enemy art ----------------------------------------------------------------------

// A Scrapper: lean, hunched, a jury-rigged gun held out along the facing. Reads as human and as
// scruffy -- greens and bog browns against the Mill-Hand's rust and brass.
static void drawScrapper(UBYTE* frame, int d) {
	const int vx = dirX[d], vy = dirY[d];
	const int px = -vy,     py = vx;
	const int cx = 16, cy = 16;

	fillDisc(frame, BOB_WORDS, BOB_W, cx, cy + 7, 7, 1);                        // shadow
	fillDisc(frame, BOB_WORDS, BOB_W, cx + px * 4 / 16, cy + py * 4 / 16, 3, 14);
	fillDisc(frame, BOB_WORDS, BOB_W, cx - px * 4 / 16, cy - py * 4 / 16, 3, 14);
	fillDisc(frame, BOB_WORDS, BOB_W, cx, cy, 7, 15);                            // torso
	fillDisc(frame, BOB_WORDS, BOB_W, cx - vx * 3 / 16, cy - vy * 3 / 16, 5, 16);
	fillStroke(frame, BOB_WORDS, BOB_W,                                          // gun
	           cx + px * 4 / 16 + vx * 4 / 16,  cy + py * 4 / 16 + vy * 4 / 16,
	           cx + px * 4 / 16 + vx * 13 / 16, cy + py * 4 / 16 + vy * 13 / 16, 1, 3);
	fillDisc(frame, BOB_WORDS, BOB_W, cx + vx * 3 / 16, cy + vy * 3 / 16, 4, 13); // head
	fillDisc(frame, BOB_WORDS, BOB_W, cx + vx * 5 / 16, cy + vy * 5 / 16, 1, 0);  // face
}

// A Cogsman: boxier, brass, a gear where a Scrapper has a face. Built out of overlapping discs
// like everything else here, but wider across the shoulders and with no leg swing, so it reads
// as a machine standing on a plinth rather than a person.
static void drawCogsman(UBYTE* frame, int d) {
	const int vx = dirX[d], vy = dirY[d];
	const int px = -vy,     py = vx;
	const int cx = 16, cy = 16;

	fillDisc(frame, BOB_WORDS, BOB_W, cx, cy + 8, 8, 1);                         // shadow
	fillDisc(frame, BOB_WORDS, BOB_W, cx, cy + 6, 6, 12);                        // plinth
	fillDisc(frame, BOB_WORDS, BOB_W, cx, cy, 8, 20);                            // brass body
	fillDisc(frame, BOB_WORDS, BOB_W, cx - vx * 3 / 16, cy - vy * 3 / 16, 6, 21);
	fillDisc(frame, BOB_WORDS, BOB_W, cx + px * 7 / 16, cy + py * 7 / 16, 4, 22); // shoulders
	fillDisc(frame, BOB_WORDS, BOB_W, cx - px * 7 / 16, cy - py * 7 / 16, 4, 22);
	fillStroke(frame, BOB_WORDS, BOB_W,                                           // barrel
	           cx + px * 5 / 16 + vx * 5 / 16,  cy + py * 5 / 16 + vy * 5 / 16,
	           cx + px * 5 / 16 + vx * 14 / 16, cy + py * 5 / 16 + vy * 14 / 16, 2, 4);
	fillDisc(frame, BOB_WORDS, BOB_W, cx + vx * 4 / 16, cy + vy * 4 / 16, 4, 23);  // gear head
	fillDisc(frame, BOB_WORDS, BOB_W, cx + vx * 4 / 16, cy + vy * 4 / 16, 2, 12);
	fillDisc(frame, BOB_WORDS, BOB_W, cx + vx * 4 / 16, cy + vy * 4 / 16, 1, 27);  // lit core
}

// The death animation, shared by both types: the thing comes apart into a brass and rust puff
// that expands and fades. Four frames is enough to read as "that died" without being an animation
// anyone studies, and sharing it is what keeps both types inside BUDGET_ENEMY_BOBS.
static void drawDeath(UBYTE* frame, int step) {
	const int cx = 16, cy = 16;
	const int r  = 4 + step * 4;
	const int colours[ENEMY_DEATH_FRAMES] = { 23, 20, 13, 8 };
	const int c  = colours[step];

	fillDisc(frame, BOB_WORDS, BOB_W, cx, cy, r, c);
	if (step > 0) {
		// Knock a hole through the middle so later frames read as a ring blowing outwards
		// rather than as a disc that simply grows.
		fillDisc(frame, BOB_WORDS, BOB_W, cx, cy, r - 3, 0);
		fillDisc(frame, BOB_WORDS, BOB_W, cx - r / 2, cy - r / 2, 1, c);
		fillDisc(frame, BOB_WORDS, BOB_W, cx + r / 2, cy + r / 2, 1, c);
	}
}

void generateEnemyBobs(UBYTE* sheet) {
	memclr(sheet, ENEMY_SHEET_BYTES);

	for (int d = 0; d < BOB_DIRECTIONS; d++) {
		drawScrapper(sheet + (0 * BOB_DIRECTIONS + d) * BOB_FRAME_BYTES, d);
		drawCogsman (sheet + (1 * BOB_DIRECTIONS + d) * BOB_FRAME_BYTES, d);
	}
	for (int f = 0; f < ENEMY_DEATH_FRAMES; f++)
		drawDeath(sheet + (ENEMY_DEATH_FRAME0 + f) * BOB_FRAME_BYTES, f);
}
