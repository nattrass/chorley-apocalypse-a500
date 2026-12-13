#pragma once
#ifndef CHORLEY_PLAYER_H
#define CHORLEY_PLAYER_H

#include "support/gcc8_c_support.h"
#include "game/gamedefs.h"
#include "bob.h"
#include "sprites.h"
#include <exec/types.h>

// The player, the bullet pool and the camera. Positions are world pixels in 1/16ths, which is
// enough to keep an eight-way walk from drifting: the diagonals move 11/16 of the straight
// speed on each axis, and rounding that every frame in whole pixels would visibly bias.

#define FP_SHIFT        4                       // 1/16 pixel fixed point
#define FP_ONE          (1 << FP_SHIFT)

#define PLAYER_SPEED    4                       // Mill-Hand Speed stat: literal pixels/frame
#define PLAYER_ANIM_RATE 6                      // frames per walk frame

// Bullet speed, rate and lifetime are performance parameters as much as feel parameters, and
// these three numbers were set by measurement rather than taste.
//
// How many bullets are on screen at once is (screen width) / (speed x interval). At the M2 values
// of speed 6 and interval 4 that is 320/24, so thirteen -- and a sideways stream puts every one of
// them in the same sprite row band, so eleven of the thirteen fall back to being bobs. Measured:
// BOBS:17 and 632 raster lines against a 296 line budget, which is twelve frames a second.
//
// Speed 9 and interval 8 give 320/72, so four or five on screen, of which the two sprite channels
// carry most. Faster shots also read better on a 50Hz screen than slow ones. Lifetime only has to
// cover the screen diagonal: at speed 9, 40 frames is 360 pixels, which is further than anything
// can be and still be visible.
#define BULLET_SPEED    9                       // pixels/frame
#define BULLET_LIFE     40                      // frames

// Collision tests where a bullet *is*, once per frame. A bullet that crossed a whole tile in one
// step could start one side of a wall and end the other without ever being tested inside it, so
// the step has to stay shorter than a tile. Raising BULLET_SPEED past 15 means sweeping the step
// instead of sampling its end, which is a good deal more work than this assert is.
static_assert(BULLET_SPEED < TILE_SIZE, "a bullet step must be shorter than a tile or it tunnels through walls");
#define FIRE_INTERVAL   8                       // frames between shots while fire is held

// Camera dead zone: the player can move this far from centre before the camera follows, so
// small steps and the walk animation do not shake the whole screen.
#define DEADZONE_W      80
#define DEADZONE_H      56

// Both sides fire into the same pool. An owner bit is all it takes to stop a Scrapper shooting
// its neighbour, and it keeps one pool, one sprite multiplexer and one draw path rather than two.
#define BULLET_PLAYER   0
#define BULLET_ENEMY    1

// The Mill-Hand's Stamina from DESIGN.md section 5. Stamina is the health bar in hits: seven
// units, one per hit, so the Navvy's nine and the Weaver's three are the same scale.
#define PLAYER_STAMINA  7

// Standing in water or on a steam vent costs a unit this often. M3 made hazards visible; this is
// where they start mattering.
#define HAZARD_INTERVAL 25

// Frames the player lies dead before being put back on their feet. Lives and continues are M7;
// until then death costs you the walk back.
#define PLAYER_DEATH_FRAMES 50

struct PlayerInput {
	bool up, down, left, right, fire;
};

void entitiesInit(int startWorldX, int startWorldY);

// Step 2: move the player, latch the fire direction, run the bullets. attrs is the collision
// layer: solid stops the player and kills bullets, everything else is reported, not enforced.
void entitiesUpdate(const PlayerInput* in, const UBYTE* attrs, short frame);

// Health in hits, out of PLAYER_STAMINA. playerAlive() is false through the death pause.
UBYTE playerHealth();
bool  playerAlive();

// Restore up to this many hits, capped at the class Stamina. Returns false, changing nothing, if
// the player is dead or already full -- which is how a cake knows to stay on the floor.
bool playerHeal(int units);

// Put a bullet in the shared pool. wx, wy are the shooter's bob top-left in world pixels.
// Returns false if the pool is full, in which case the shot is simply lost.
bool spawnBulletFrom(int wx, int wy, int dir, UBYTE owner);

// Step 2b: follow the player, dead zone first, then clamped to the map.
void cameraFollow(int* camX, int* camY);

// Step 3b: collect the live bullets for the sprite multiplexer. Returns how many were written.
int entitiesBullets(SpriteEnt* out);

// Step 4: draw everything, recording what to restore next frame. bulletPlaced[i] comes back from
// spritesBuild and marks the bullets a sprite channel already carries, which cost the blitter
// nothing and must not also be blitted. Returns the number of bobs actually blitted, which is
// the number the profiler should be told about.
int entitiesDraw(const RenderCtx* ctx, const UBYTE* playerSheet, const UBYTE* bulletSheet,
                 const UBYTE* bulletPlaced, short frame);

void entitiesToggleStress();
bool entitiesStressOn();

int playerX();          // world pixels, top-left of the bob
int playerY();

#endif // CHORLEY_PLAYER_H
