#include "player.h"
#include "display.h"
#include "enemy.h"
#include "map.h"

// --- state ----------------------------------------------------------------------------------

struct Player {
	int   x, y;             // world position of the bob top-left, 1/16 pixel
	UBYTE facing;           // 0..7, the direction the gun points
	UBYTE animFrame;
	UBYTE animTimer;
	UBYTE fireTimer;
	UBYTE health;           // in hits, from the class Stamina stat
	UBYTE hazardTimer;      // counts down between ticks of standing in something nasty
	UBYTE deathTimer;       // non-zero while dead
	bool  firePrev;
};

struct Bullet {
	int   x, y;             // 1/16 pixel
	UBYTE dir;
	UBYTE life;
	UBYTE owner;            // BULLET_PLAYER or BULLET_ENEMY
	bool  active;
};

static Player  player;
static Bullet  bullets[MAX_BULLETS];
static bool    stressOn;

static const int MAP_PIXEL_W = MAP_W * TILE_SIZE;
static const int MAP_PIXEL_H = MAP_H * TILE_SIZE;

// --- helpers --------------------------------------------------------------------------------

// The eight-way direction the stick is asking for, or -1 for centred.
static int stickDirection(const PlayerInput* in) {
	if (in->up    && !in->down) {
		if (in->right && !in->left) return 1;
		if (in->left  && !in->right) return 7;
		return 0;
	}
	if (in->down  && !in->up) {
		if (in->right && !in->left) return 3;
		if (in->left  && !in->right) return 5;
		return 4;
	}
	if (in->right && !in->left) return 2;
	if (in->left  && !in->right) return 6;
	return -1;
}

// Both sides fire through here. wx, wy are the shooter's bob top-left in whole world pixels.
bool spawnBulletFrom(int wx, int wy, int dir, UBYTE owner) {
	for (int i = 0; i < MAX_BULLETS; i++) {
		if (bullets[i].active) continue;
		// Out of the barrel, not out of the middle of the bob.
		bullets[i].x = (wx + (BOB_W - BULLET_W) / 2) * FP_ONE + dirX[dir] * 12 * FP_ONE / 16;
		bullets[i].y = (wy + (BOB_H - BULLET_H) / 2) * FP_ONE + dirY[dir] * 12 * FP_ONE / 16;
		bullets[i].dir    = (UBYTE)dir;
		bullets[i].life   = BULLET_LIFE;
		bullets[i].owner  = owner;
		bullets[i].active = true;
		return true;
	}
	// Pool full. The shot is simply lost, which is the right failure: the alternative is stealing
	// someone else's bullet mid-flight.
	return false;
}

// --- interface ------------------------------------------------------------------------------

void entitiesInit(int startWorldX, int startWorldY) {
	player.x         = startWorldX * FP_ONE;
	player.y         = startWorldY * FP_ONE;
	player.facing    = 4;       // facing south, out of the screen
	player.animFrame = 0;
	player.animTimer = 0;
	player.fireTimer = 0;
	player.firePrev  = false;
	player.health    = PLAYER_STAMINA;
	player.hazardTimer = HAZARD_INTERVAL;
	player.deathTimer  = 0;

	for (int i = 0; i < MAX_BULLETS; i++) bullets[i].active = false;

	stressOn = false;
}


// Does the player's box overlap anything a walker cannot cross -- a wall, a shut gate, the deep
// canal -- at this world position?
static bool playerSolidAt(const UBYTE* attrs, int fpX, int fpY) {
	const int x = (fpX >> FP_SHIFT) + PLAYER_BOX_X;
	const int y = (fpY >> FP_SHIFT) + PLAYER_BOX_Y;
	return (attrAtBox(attrs, x, y, PLAYER_BOX_W, PLAYER_BOX_H) & ATTR_BLOCKS_WALK) != 0;
}

// May the player move to this position?
//
// Yes if it is clear -- and also yes if the player is *already* standing in solid ground, which
// is the difference between a wall that stops you and level data that traps you forever. A bad
// spawn or a tile repainted under a standing player would otherwise be an unrecoverable lock,
// because every direction out of a solid tile is itself solid.
static bool playerMayMove(const UBYTE* attrs, int fpX, int fpY, bool stuck) {
	return stuck || !playerSolidAt(attrs, fpX, fpY);
}

// One unit off the bar, unless the player is already down. Returns true if this was the blow
// that did it.
static bool hurtPlayer(int damage) {
	if (player.deathTimer) return false;
	if (player.health > damage) {
		player.health = (UBYTE)(player.health - damage);
		return false;
	}
	player.health    = 0;
	player.deathTimer = PLAYER_DEATH_FRAMES;
	return true;
}

void entitiesUpdate(const PlayerInput* in, const UBYTE* attrs, short frame) {
	(void)frame;

	// Dead: the bullets already in the air still fly, but nothing else happens until the player
	// is put back on their feet. Lives and continues are M7; for now death costs the walk back.
	if (player.deathTimer) {
		if (--player.deathTimer == 0) {
			player.health      = PLAYER_STAMINA;
			player.hazardTimer = HAZARD_INTERVAL;
		}
	}
	const bool alive = (player.deathTimer == 0);

	const int moveDir = alive ? stickDirection(in) : -1;

	// Fire direction is latched on the press and held there for as long as the button is: that
	// is the Chaos Engine feel, walk one way while shooting another. With the button up the gun
	// simply follows the walk.
	if (in->fire) {
		if (!player.firePrev && moveDir >= 0) player.facing = (UBYTE)moveDir;
	} else if (moveDir >= 0) {
		player.facing = (UBYTE)moveDir;
	}
	player.firePrev = in->fire;

	if (moveDir >= 0) {
		const int step = PLAYER_SPEED * FP_ONE;
		const bool stuck = playerSolidAt(attrs, player.x, player.y);

		// One axis at a time, each reverted on its own. Moving both and reverting both would
		// stop you dead on any diagonal into a wall; testing them separately means the blocked
		// component is dropped and the free one still happens, which is what makes a diagonal
		// slide along a wall instead of sticking to it.
		const int newX = player.x + dirX[moveDir] * step / 16;
		if (playerMayMove(attrs, newX, player.y, stuck)) player.x = newX;

		const int newY = player.y + dirY[moveDir] * step / 16;
		if (playerMayMove(attrs, player.x, newY, stuck)) player.y = newY;

		if (++player.animTimer >= PLAYER_ANIM_RATE) {
			player.animTimer = 0;
			player.animFrame ^= 1;
		}
	} else {
		player.animTimer = 0;
		player.animFrame = 0;
	}

	// Map edges. The border tiles are solid so the walk test already stops you, but the clamp
	// stays as the backstop that keeps a coordinate in range whatever the level data says.
	const int maxX = (MAP_PIXEL_W - BOB_W) * FP_ONE;
	const int maxY = (MAP_PIXEL_H - BOB_H) * FP_ONE;
	if (player.x < 0) player.x = 0; else if (player.x > maxX) player.x = maxX;
	if (player.y < 0) player.y = 0; else if (player.y > maxY) player.y = maxY;

	// Standing in the canal or on a steam vent costs a unit on a timer. M3 made hazards visible;
	// this is where they start mattering. Water and hazard tick at the same rate -- what separates
	// them is that water is also where the Bog Hounds come from, which is a World 4 problem.
	if (alive) {
		const UBYTE ground = attrAtBox(attrs, (player.x >> FP_SHIFT) + PLAYER_BOX_X,
		                                      (player.y >> FP_SHIFT) + PLAYER_BOX_Y,
		                                      PLAYER_BOX_W, PLAYER_BOX_H);
		if (ground & (ATTR_WATER | ATTR_HAZARD)) {
			if (--player.hazardTimer == 0) {
				player.hazardTimer = HAZARD_INTERVAL;
				hurtPlayer(1);
			}
		} else {
			player.hazardTimer = HAZARD_INTERVAL;
		}
	}

	if (alive && in->fire && player.fireTimer == 0) {
		spawnBulletFrom(player.x >> FP_SHIFT, player.y >> FP_SHIFT, player.facing, BULLET_PLAYER);
		player.fireTimer = FIRE_INTERVAL;
	}
	if (player.fireTimer) player.fireTimer--;

	for (int i = 0; i < MAX_BULLETS; i++) {
		if (!bullets[i].active) continue;
		const int d = bullets[i].dir;
		bullets[i].x += dirX[d] * (BULLET_SPEED * FP_ONE) / 16;
		bullets[i].y += dirY[d] * (BULLET_SPEED * FP_ONE) / 16;

		const int px = bullets[i].x >> FP_SHIFT;
		const int py = bullets[i].y >> FP_SHIFT;

		// Walls stop shots. Water and hazards do not -- you can shoot across the canal.
		const UBYTE hit = attrAtBox(attrs, px + BULLET_BOX_X, py + BULLET_BOX_Y,
		                            BULLET_BOX_W, BULLET_BOX_H);

		if (--bullets[i].life == 0 || (hit & ATTR_SOLID) ||
		    px < -BULLET_W || px > MAP_PIXEL_W || py < -BULLET_H || py > MAP_PIXEL_H) {
			bullets[i].active = false;
			continue;
		}

		// Damage, in whichever direction this bullet is going. The owner bit is the whole of the
		// friend-or-foe test: a Scrapper's shot passes through the Cogsman standing next to it.
		const int bx = px + BULLET_BOX_X, by = py + BULLET_BOX_Y;
		if (bullets[i].owner == BULLET_PLAYER) {
			if (enemiesHit(bx, by, BULLET_BOX_W, BULLET_BOX_H, 1)) bullets[i].active = false;
		} else if (alive) {
			const int hx = (player.x >> FP_SHIFT) + PLAYER_BOX_X;
			const int hy = (player.y >> FP_SHIFT) + PLAYER_BOX_Y;
			if (bx + BULLET_BOX_W > hx && bx < hx + PLAYER_BOX_W &&
			    by + BULLET_BOX_H > hy && by < hy + PLAYER_BOX_H) {
				bullets[i].active = false;
				hurtPlayer(1);
			}
		}
	}
}

void cameraFollow(int* camX, int* camY) {
	const int cx = (player.x >> FP_SHIFT) + BOB_W / 2;
	const int cy = (player.y >> FP_SHIFT) + BOB_H / 2;

	const int left  = SCREEN_W / 2 - DEADZONE_W / 2;
	const int right = SCREEN_W / 2 + DEADZONE_W / 2;
	const int top   = VIEW_H   / 2 - DEADZONE_H / 2;
	const int bot   = VIEW_H   / 2 + DEADZONE_H / 2;

	int x = *camX, y = *camY;
	if (cx - x < left)  x = cx - left;
	if (cx - x > right) x = cx - right;
	if (cy - y < top)   y = cy - top;
	if (cy - y > bot)   y = cy - bot;

	const int maxCamX = MAP_PIXEL_W - SCREEN_W;
	const int maxCamY = MAP_PIXEL_H - VIEW_H;
	if (x < 0) x = 0; else if (x > maxCamX) x = maxCamX;
	if (y < 0) y = 0; else if (y > maxCamY) y = maxCamY;

	*camX = x;
	*camY = y;
}

// Nothing off screen is worth a blit, and bobDraw would clip it away anyway.
__attribute__((always_inline)) static inline bool onScreen(const RenderCtx* ctx, int wx, int wy, int w, int h) {
	return wx + w > ctx->camX && wx < ctx->camX + SCREEN_W &&
	       wy + h > ctx->camY && wy < ctx->camY + VIEW_H;
}

int entitiesDraw(const RenderCtx* ctx, const UBYTE* playerSheet, const UBYTE* bulletSheet,
                 const UBYTE* bulletPlaced, short frame) {
	int count = 0;

	// Stress grid first, so it sits under everything that matters.
	if (stressOn) {
		for (int i = 0; i < STRESS_BOBS; i++) {
			const int col = i % 6;
			const int row = i / 6;
			// A triangle wave per bob, phase-shifted, so every one of them moves every frame and
			// the restore path gets the same work it would from a room full of enemies.
			const int t   = (frame + i * 7) & 63;
			const int osc = ((t < 32) ? t : 63 - t) / 2 - 8;

			const int wx = ctx->camX + 6 + col * 50 + osc;
			const int wy = ctx->camY + 4 + row * 46 - osc;
			if (!onScreen(ctx, wx, wy, BOB_W, BOB_H)) continue;

			const UBYTE* f = playerSheet + ((i & 7) * BOB_ANIM_FRAMES + (t >> 5)) * BOB_FRAME_BYTES;
			if (bobDrawTracked(ctx, f, BOB_WORDS, BOB_H, wx, wy)) count++;
		}
	}

	// Bullets are collected in the same order by entitiesBullets, so the nth active bullet here
	// is the nth entry the sprite builder reported on.
	int slot = 0;
	for (int i = 0; i < MAX_BULLETS; i++) {
		if (!bullets[i].active) continue;
		const int placed = bulletPlaced[slot++];
		if (placed) continue;              // a sprite channel is carrying it
		const int wx = bullets[i].x >> FP_SHIFT;
		const int wy = bullets[i].y >> FP_SHIFT;
		if (!onScreen(ctx, wx, wy, BULLET_W, BULLET_H)) continue;

		const UBYTE* f = bulletSheet + bullets[i].dir * BULLET_FRAME_BYTES;
		if (bobDrawTracked(ctx, f, BULLET_WORDS, BULLET_H, wx, wy)) count++;
	}

	// The player last, so nothing is ever drawn over them.
	if (player.deathTimer == 0 || (player.deathTimer & 4)) {
		const int wx = player.x >> FP_SHIFT;
		const int wy = player.y >> FP_SHIFT;
		const UBYTE* f = playerSheet + (player.facing * BOB_ANIM_FRAMES + player.animFrame) * BOB_FRAME_BYTES;
		if (bobDrawTracked(ctx, f, BOB_WORDS, BOB_H, wx, wy)) count++;
	}

	return count;
}

int entitiesBullets(SpriteEnt* out) {
	int n = 0;
	for (int i = 0; i < MAX_BULLETS; i++) {
		if (!bullets[i].active) continue;
		out[n].x   = (short)(bullets[i].x >> FP_SHIFT);
		out[n].y   = (short)(bullets[i].y >> FP_SHIFT);
		out[n].dir = bullets[i].dir;
		n++;
	}
	return n;
}

void entitiesToggleStress() { stressOn = !stressOn; }
bool entitiesStressOn()     { return stressOn; }

UBYTE playerHealth()  { return player.health; }
bool  playerAlive()   { return player.deathTimer == 0; }

bool playerHeal(int units) {
	if (player.deathTimer || player.health >= PLAYER_STAMINA) return false;
	int h = player.health + units;
	if (h > PLAYER_STAMINA) h = PLAYER_STAMINA;
	player.health = (UBYTE)h;
	return true;
}

int playerX() { return player.x >> FP_SHIFT; }
int playerY() { return player.y >> FP_SHIFT; }
