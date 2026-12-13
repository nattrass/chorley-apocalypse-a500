#pragma once
#ifndef CHORLEY_ENEMY_H
#define CHORLEY_ENEMY_H

#include "support/gcc8_c_support.h"
#include "game/gamedefs.h"
#include "bob.h"
#include <exec/types.h>

// The enemy pool and the two World 1 types, from DESIGN.md section 7.
//
//   Scrapper -- humans with jury-rigged guns. Fast, weak, everywhere.
//   Cogsman  -- clockwork automata that wind down and restart.
//
// The state machine is idle -> chase -> shoot -> die, plus one state that only the Cogsman
// enters. "Winds down and restart" is the whole character of the type: it stops dead every few
// seconds, stands there, and then starts again. That single behaviour is what makes it read as
// clockwork rather than as a slower Scrapper, and it costs one timer.
//
// Enemies are streamed from the spawn table rather than all being live at once. A spawn wakes
// when it comes near the screen and the enemy is returned to the pool when it gets well clear
// of it, which is what makes walking into a room mean something.

enum EnemyState {
	ENEMY_IDLE = 0,     // hasn't seen the player
	ENEMY_CHASE,        // closing
	ENEMY_SHOOT,        // in range, standing and firing
	ENEMY_WINDING,      // Cogsman only: stopped, about to restart
	ENEMY_DYING,        // playing out the death frames
};

// Per-type constants. Speeds are pixels per frame like the class Speed stat; health is in hits,
// the same unit as the player's Stamina.
struct EnemyKind {
	UBYTE speed;        // pixels/frame while chasing
	UBYTE health;       // hits to kill
	UBYTE fireInterval; // frames between shots
	UBYTE aggroTiles;   // how far it notices the player
	UBYTE rangeTiles;   // how close before it stops to shoot
	UBYTE windPeriod;   // frames between wind-downs; 0 for types that never wind down
	UBYTE windLength;   // how long it stands there
};

extern const EnemyKind enemyKinds[ENEMY_TYPES];

// Build the spawn table from the map. Walkable ground only, spread on a coarse grid so that
// clusters stay inside what the frame can draw. Returns the number of spawns written.
int generateEnemySpawns(const UBYTE* map, const UBYTE* attrs, UBYTE* spawns);

// Procedural placeholder art: ENEMY_SHEET_FRAMES of 32x32, both types' eight facings followed
// by the shared death animation.
void generateEnemyBobs(UBYTE* sheet);

void enemiesInit(const UBYTE* spawns, int spawnCount);

// Wake spawns near the camera, run the state machine, move and shoot. Enemies fire into the
// shared bullet pool with owner BULLET_ENEMY.
void enemiesUpdate(const UBYTE* attrs, int camX, int camY, int playerWX, int playerWY,
                   bool playerAlive, short frame);

// Draw every live enemy that is on screen, registering each in the shared draw list. Returns
// how many were actually blitted.
int enemiesDraw(const RenderCtx* ctx, const UBYTE* enemySheet);

// Damage the first live enemy whose body overlaps this box. Returns true if one was hit, which
// is the caller's cue to consume the bullet. A kill drops Brass and spends the enemy's spawn for
// the rest of the level.
bool enemiesHit(int wx, int wy, int w, int h, int damage);

#endif // CHORLEY_ENEMY_H
