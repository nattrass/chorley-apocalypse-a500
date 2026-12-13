#pragma once
#ifndef CHORLEY_LEVEL_H
#define CHORLEY_LEVEL_H

#include "support/gcc8_c_support.h"
#include "game/gamedefs.h"
#include <exec/types.h>

// Level structure: nodes, gates, the exit and pickups, from DESIGN.md section 2.
//
//   Nodes   -- walk onto one to switch it on. Each opens the gates in its group.
//   Gates   -- shut gates are solid. A node's group opens all of them at once.
//   Exit    -- sealed until every node is on. Reaching it once it is open clears the level.
//   Pickups -- Brass, the currency, and Chorley cakes, which restore Stamina.
//
// Every one of them is a map tile. That is the whole design: an object costs the frame nothing
// because it is background, the bob restore already redraws it, and changing one -- a gate opening,
// a cake being eaten -- is a map write plus one tile blit. The map is mutable after generation and
// levelSetTile is the only thing that mutates it, keeping the tile layer, the attribute layer and
// the playfield in step.
//
// What a level contains is a table in level.cpp. Terrain comes from generateMap(); levelStart()
// then lays the objects over it, so the two can change independently.

#define BRASS_PER_PICKUP   10
#define CAKE_STAMINA        3      // a cake restores this many hits, up to the class Stamina
#define MESSAGE_FRAMES    150      // how long a HUD message stays up
#define LEVEL_CLEAR_FRAMES 150     // the pause on the cleared level before the next one starts

enum { PICKUP_BRASS = 0, PICKUP_CAKE = 1 };

// Point the level at the map layers and the playfield. Once, before the first levelStart().
void levelBind(UBYTE* map, UBYTE* attrs, const UBYTE* tileSheet, UBYTE* playfield);

// Lay this level's objects over a freshly generated map and reset its state. Brass is a run-wide
// total and is not reset. CPU only; blits nothing unless the playfield already holds the window.
void levelStart(void);

// Where the player starts, as the world pixel of the bob's top-left.
int levelStartX(void);
int levelStartY(void);

// Change one map tile: map layer, attribute layer and, if it is loaded, the playfield.
void levelSetTile(int tx, int ty, UBYTE tile);

// The player's collision box this frame, in world pixels. Costs one attribute test unless the
// box is on an object. alive gates it, so a body does not collect pickups.
void levelTouch(int boxX, int boxY, int boxW, int boxH, bool alive);

// Once per frame: message and level-clear timers.
void levelTick(void);

// An enemy died here. Leaves Brass on the tile if it is plain floor and the pickup table has room.
void levelDropBrass(int wx, int wy);

int         levelBrass(void);
int         levelNodesOn(void);
int         levelNodesTotal(void);
int         levelNumber(void);
const char* levelMessage(void);   // static string, or 0 for none

// True from the moment the open exit is reached: the world freezes while the HUD says so.
bool levelCleared(void);
// True once the clear pause has run out. The caller rebuilds and calls levelAdvance().
bool levelRestartDue(void);
void levelAdvance(void);

#endif // CHORLEY_LEVEL_H
