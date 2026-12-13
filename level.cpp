#include "level.h"
#include "map.h"
#include "display.h"
#include "player.h"

// --- the level table -------------------------------------------------------------------------
//
// Tile coordinates throughout. The route this one asks for, over the placeholder map:
//
//   1. Start in the market square. Node 1 is by St Laurence's arch; it opens the west bridge.
//   2. Cross the canal. The deep channel stops a walker, so a bridge is the only way over.
//   3. Into the mill by its north door. The pipes cut the floor into quarters joined by
//      one-tile gaps; node 2 is in the north-east quarter. It opens the gate in the wall south
//      of the mill, and the middle bridge as a way back.
//   4. Onto the moor. Node 3 is at the mast. It opens a second gate in the wall and the east
//      bridge -- the road home.
//   5. Back north to the exit by the railway, which has been sealed and visible since the start.
//
// That is the Chaos Engine shape: switches that open the way on, and an exit you saw early,
// reached by backtracking through ground you have already cleared.

struct NodeDef   { UBYTE x, y, group; };
struct GateDef   { UBYTE x, y, w, h, group; };
struct PickupDef { UBYTE x, y, kind; };

static const NodeDef levelNodes[] = {
	{  26,  10, 0 },    // the market, under the arch
	{  50,  72, 1 },    // the mill, north-east quarter
	{ 106, 111, 2 },    // the mast
};

static const GateDef levelGates[] = {
	{ 19, 42, 3, 1, 0 },    // west bridge, north end
	{ 36, 94, 2, 1, 1 },    // the wall, below the mill's south door
	{ 57, 54, 3, 1, 1 },    // middle bridge, south end: the way back from the mill
	{ 95, 94, 3, 1, 2 },    // the wall, north of the mast
	{ 95, 54, 3, 1, 2 },    // east bridge, south end: the road home
};

static const PickupDef levelPickups[] = {
	// Market square
	{  17, 11, PICKUP_BRASS }, {  29, 17, PICKUP_BRASS }, {  41, 29, PICKUP_BRASS },
	{  23, 35, PICKUP_CAKE  }, {  60, 20, PICKUP_BRASS }, { 100, 30, PICKUP_CAKE  },
	// Between the canal and the moor wall, outside the mill
	{  70, 60, PICKUP_BRASS }, { 110, 70, PICKUP_BRASS }, {  90, 85, PICKUP_CAKE  },
	// The mill
	{  10, 62, PICKUP_BRASS }, {  50, 66, PICKUP_BRASS }, {  45, 85, PICKUP_CAKE  },
	{  60, 88, PICKUP_BRASS }, {  20, 88, PICKUP_BRASS },
	// The moor
	{  40,100, PICKUP_BRASS }, {  60,115, PICKUP_BRASS }, { 100,100, PICKUP_CAKE  },
	{ 120,120, PICKUP_BRASS },
};

static const int LEVEL_START_X = 11, LEVEL_START_Y = 11;
static const int LEVEL_EXIT_X  = 104, LEVEL_EXIT_Y = 8;

#define COUNT(a) ((int)(sizeof(a) / sizeof((a)[0])))
static_assert(COUNT(levelNodes) <= MAX_NODES, "level has more nodes than MAX_NODES");
static_assert(COUNT(levelGates) <= MAX_GATES, "level has more gates than MAX_GATES");
static_assert(COUNT(levelPickups) <= MAX_PICKUPS, "level has more pickups than MAX_PICKUPS");

// --- state -----------------------------------------------------------------------------------

struct Pickup {
	UBYTE x, y;
	UBYTE under;        // the tile it was put down on, put back when it is taken
	UBYTE kind;
	bool  live;
};

static UBYTE*       mapTiles;
static UBYTE*       mapAttrs;
static const UBYTE* tiles;
static UBYTE*       playfield;

static bool   nodeOn[MAX_NODES];
static int    nodesOn;
static bool   exitOpen;
static Pickup pickups[MAX_PICKUPS];

static int         brass;           // run-wide, survives levelStart
static int         levelNo = 1;
static const char* message;
static int         messageTimer;
static bool        cleared;
static int         clearTimer;

static void say(const char* m) {
	message      = m;
	messageTimer = MESSAGE_FRAMES;
}

// --- the one way to change the map -----------------------------------------------------------

void levelSetTile(int tx, int ty, UBYTE tile) {
	if (tx < 0 || tx >= MAP_W || ty < 0 || ty >= MAP_H) return;
	const int i = ty * MAP_W + tx;
	mapTiles[i] = tile;
	mapAttrs[i] = tileAttr(tile);
	playfieldPokeTile(mapTiles, tiles, playfield, tx, ty);
}

// Plain floor: nothing on it, nothing it does. The only ground a pickup can be put down on, so a
// pickup never hides a hazard and never sits in a wall.
static bool plainFloor(int tx, int ty) {
	if (tx < 0 || tx >= MAP_W || ty < 0 || ty >= MAP_H) return false;
	const int i = ty * MAP_W + tx;
	return mapAttrs[i] == 0 && mapTiles[i] < TILE_FIRST_OBJECT;
}

static bool putPickup(int tx, int ty, int kind) {
	for (int i = 0; i < MAX_PICKUPS; i++) {
		Pickup* p = &pickups[i];
		if (p->live) continue;
		p->x     = (UBYTE)tx;
		p->y     = (UBYTE)ty;
		p->under = mapTiles[ty * MAP_W + tx];
		p->kind  = (UBYTE)kind;
		p->live  = true;
		levelSetTile(tx, ty, kind == PICKUP_CAKE ? TILE_CAKE : TILE_BRASS);
		return true;
	}
	return false;
}

// --- level start -----------------------------------------------------------------------------

void levelBind(UBYTE* map, UBYTE* attrs, const UBYTE* tileSheet, UBYTE* pf) {
	mapTiles  = map;
	mapAttrs  = attrs;
	tiles     = tileSheet;
	playfield = pf;
}

void levelStart(void) {
	for (int i = 0; i < MAX_NODES; i++)   nodeOn[i] = false;
	for (int i = 0; i < MAX_PICKUPS; i++) pickups[i].live = false;
	nodesOn    = 0;
	exitOpen   = false;
	cleared    = false;
	clearTimer = 0;

	for (int g = 0; g < COUNT(levelGates); g++) {
		const GateDef* d = &levelGates[g];
		for (int y = d->y; y < d->y + d->h; y++)
			for (int x = d->x; x < d->x + d->w; x++)
				levelSetTile(x, y, TILE_GATE_SHUT);
	}
	for (int n = 0; n < COUNT(levelNodes); n++)
		levelSetTile(levelNodes[n].x, levelNodes[n].y, TILE_NODE_OFF);
	levelSetTile(LEVEL_EXIT_X, LEVEL_EXIT_Y, TILE_EXIT_SEALED);

	// The table's positions are where a pickup is wanted, not a promise the ground there is plain:
	// the map underneath is procedural and changes. Take the nearest plain tile within two, so an
	// edit to the terrain moves a pickup slightly rather than dropping it into a wall.
	for (int p = 0; p < COUNT(levelPickups); p++) {
		const PickupDef* d = &levelPickups[p];
		bool placed = false;
		for (int r = 0; r <= 2 && !placed; r++)
			for (int dy = -r; dy <= r && !placed; dy++)
				for (int dx = -r; dx <= r && !placed; dx++) {
					if (dx != -r && dx != r && dy != -r && dy != r) continue;   // ring r only
					if (plainFloor(d->x + dx, d->y + dy))
						placed = putPickup(d->x + dx, d->y + dy, d->kind);
				}
		if (!placed) KPrintF("level: no floor for pickup %ld at (%ld,%ld)\n", (long)p, (long)d->x, (long)d->y);
	}

	say("FIND THE NODES");
}

int levelStartX(void) { return LEVEL_START_X * TILE_SIZE; }
int levelStartY(void) { return LEVEL_START_Y * TILE_SIZE; }

// --- touching things -------------------------------------------------------------------------

static void switchNode(int n) {
	nodeOn[n] = true;
	nodesOn++;
	levelSetTile(levelNodes[n].x, levelNodes[n].y, TILE_NODE_ON);

	for (int g = 0; g < COUNT(levelGates); g++) {
		const GateDef* d = &levelGates[g];
		if (d->group != levelNodes[n].group) continue;
		for (int y = d->y; y < d->y + d->h; y++)
			for (int x = d->x; x < d->x + d->w; x++)
				levelSetTile(x, y, TILE_GATE_OPEN);
	}

	if (nodesOn >= COUNT(levelNodes)) {
		exitOpen = true;
		levelSetTile(LEVEL_EXIT_X, LEVEL_EXIT_Y, TILE_EXIT_OPEN);
		say("ALL NODES ON - EXIT OPEN");
	} else {
		say("NODE ON - A GATE OPENS");
	}
}

static void touchTile(int tx, int ty) {
	const UBYTE a = getMapAttr(mapAttrs, tx, ty);

	if (a & ATTR_TRIGGER) {
		for (int n = 0; n < COUNT(levelNodes); n++)
			if (!nodeOn[n] && levelNodes[n].x == tx && levelNodes[n].y == ty) switchNode(n);
	}

	if (a & ATTR_PICKUP) {
		for (int i = 0; i < MAX_PICKUPS; i++) {
			Pickup* p = &pickups[i];
			if (!p->live || p->x != tx || p->y != ty) continue;
			if (p->kind == PICKUP_CAKE) {
				// A cake you do not need stays where it is, for later. Walking over it at full
				// Stamina and losing it would punish exactly the player who is doing well.
				if (!playerHeal(CAKE_STAMINA)) break;
				say("CHORLEY CAKE");
			} else {
				brass += BRASS_PER_PICKUP;
			}
			p->live = false;
			levelSetTile(tx, ty, p->under);
			break;
		}
	}

	if (a & ATTR_EXIT) {
		if (exitOpen) {
			cleared    = true;
			clearTimer = LEVEL_CLEAR_FRAMES;
			message    = "LEVEL CLEAR";
			messageTimer = 0;               // stays up until the next level replaces it
		} else {
			say("EXIT SEALED - FIND NODES");
		}
	}
}

void levelTouch(int boxX, int boxY, int boxW, int boxH, bool alive) {
	if (cleared || !alive) return;
	if (!(attrAtBox(mapAttrs, boxX, boxY, boxW, boxH) & ATTR_OBJECT)) return;

	// The box is at most a tile each way (asserted in gamedefs.h), so it covers one to four tiles.
	const int tx0 = boxX >> 4, tx1 = (boxX + boxW - 1) >> 4;
	const int ty0 = boxY >> 4, ty1 = (boxY + boxH - 1) >> 4;
	for (int ty = ty0; ty <= ty1; ty++)
		for (int tx = tx0; tx <= tx1; tx++)
			touchTile(tx, ty);
}

void levelDropBrass(int wx, int wy) {
	const int tx = wx >> 4, ty = wy >> 4;
	if (plainFloor(tx, ty)) putPickup(tx, ty, PICKUP_BRASS);
}

// --- timers and readouts ---------------------------------------------------------------------

void levelTick(void) {
	if (messageTimer && --messageTimer == 0) message = 0;
	if (clearTimer) clearTimer--;
}

bool levelCleared(void)    { return cleared; }
bool levelRestartDue(void) { return cleared && clearTimer == 0; }
void levelAdvance(void)    { levelNo++; }

int         levelBrass(void)      { return brass; }
int         levelNodesOn(void)    { return nodesOn; }
int         levelNodesTotal(void) { return COUNT(levelNodes); }
int         levelNumber(void)     { return levelNo; }
const char* levelMessage(void)    { return message; }
