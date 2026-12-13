#include "display.h"
#include "copper.h"
#include "sprites.h"
#include "tiles.h"
#include "map.h"
#include "system.h"
#include <hardware/custom.h>

extern volatile struct Custom *custom;


// Every tile blit in the game is the same blit: same minterm, same masks, same modulos, same
// size. Only the two pointers change. Writing all nine registers per tile was costing more than
// the 160 blitter cycles the transfer itself takes, so the invariants are hoisted into a setup
// call made once per run of tiles and the inner blit writes only what varies.
//
// The registers stay valid until something else blits. bobDraw clobbers them, so any run of tile
// blits has to be preceded by its own tileBlitBegin() -- see the callers in this file and
// restoreNextPending() in bob.cpp.
void tileBlitBegin(void) {
	WaitBlt();
	custom->bltcon0 = 0x09f0; // A_TO_D | DEST | SRCA
	custom->bltcon1 = 0;
	custom->bltafwm = 0xffff;
	custom->bltalwm = 0xffff;
	custom->bltamod = 0;
	custom->bltdmod = PLAYFIELD_ROW_BYTES - 2;
}

void blitTile(const UBYTE* tileSheet, UBYTE* playfield, int tileIdx, int bufTileX, int bufTileY) {
	const UBYTE* src = tileSheet + tileIdx * TILE_BYTES;
	UBYTE* dst = playfield + (bufTileY * TILE_SIZE * PLAYFIELD_LINE_BYTES) + (bufTileX * (TILE_SIZE / 8));

	WaitBlt();
	custom->bltapt = (APTR)src;
	custom->bltdpt = (APTR)dst;
	custom->bltsize = ((TILE_SIZE * BITPLANES) << 6) | (TILE_SIZE / 16);
}

// The buffer invariant: map column c always lives in buffer slot c % BUF_COLS and map row r in
// slot r % BUF_ROWS, which is what puts world pixel x at buffer pixel x % PLAYFIELD_HALF_W and
// lets the copper scroll by moving the bitplane pointers alone. Every column is written twice,
// BUF_COLS apart, so the display window never straddles the end of the buffer.
static void blitMapTile(const UBYTE* map, const UBYTE* tileSheet, UBYTE* playfield, int c, int r) {
	const int tile = getMapTile(map, c, r);
	const int bc   = wrapMod(c, BUF_COLS);
	const int br   = wrapMod(r, BUF_ROWS);
	blitTile(tileSheet, playfield, tile, bc, br);
	blitTile(tileSheet, playfield, tile, bc + BUF_COLS, br);
}

// The map window the buffer actually holds, as of the last fill or seam blit. It is tracked here
// rather than derived from the camera because the camera moves before the seams catch up with it:
// only these two numbers say for certain which map tiles have a home in the buffer right now.
static int  loadedC0, loadedR0;
static bool loadedValid;

void initPlayfield(UBYTE* playfield, const UBYTE* tileSheet, const UBYTE* map, int startCamX, int startCamY) {
	const int c0 = (startCamX / TILE_SIZE) - BUF_ANCHOR;
	const int r0 = (startCamY / TILE_SIZE) - BUF_ANCHOR;

	tileBlitBegin();
	for (int r = r0; r < r0 + BUF_ROWS; r++)
		for (int c = c0; c < c0 + BUF_COLS; c++)
			blitMapTile(map, tileSheet, playfield, c, r);

	loadedC0    = c0;
	loadedR0    = r0;
	loadedValid = true;
}

void playfieldInvalidate(void) { loadedValid = false; }

void playfieldPokeTile(const UBYTE* map, const UBYTE* tileSheet, UBYTE* playfield, int c, int r) {
	// Outside the window there is nothing to update: the seam blitter reads the map when that
	// tile next scrolls in, so the change is picked up then for free.
	if (!loadedValid) return;
	if (c < loadedC0 || c >= loadedC0 + BUF_COLS) return;
	if (r < loadedR0 || r >= loadedR0 + BUF_ROWS) return;
	tileBlitBegin();
	blitMapTile(map, tileSheet, playfield, c, r);
}

void updateTileSeams(int oldTileX, int oldTileY, int newTileX, int newTileY,
                     const UBYTE* map, const UBYTE* tileSheet, UBYTE* playfield) {
	// Loaded window before and after the move. Anything in the new window that was not in the
	// old one has to be blitted in; its slot is currently holding the column or row that just
	// dropped off the far side.
	const int c0 = newTileX - BUF_ANCHOR, r0 = newTileY - BUF_ANCHOR;
	const int oldC0 = oldTileX - BUF_ANCHOR, oldR0 = oldTileY - BUF_ANCHOR;

	tileBlitBegin();

	if (newTileX != oldTileX) {
		int first, last;
		if (newTileX > oldTileX) { first = oldC0 + BUF_COLS; last = c0 + BUF_COLS - 1; }
		else                     { first = c0;               last = oldC0 - 1; }
		if (last - first >= BUF_COLS) first = last - BUF_COLS + 1;  // jumped clear of the window

		for (int c = first; c <= last; c++)
			for (int r = r0; r < r0 + BUF_ROWS; r++)
				blitMapTile(map, tileSheet, playfield, c, r);
	}

	if (newTileY != oldTileY) {
		int first, last;
		if (newTileY > oldTileY) { first = oldR0 + BUF_ROWS; last = r0 + BUF_ROWS - 1; }
		else                     { first = r0;               last = oldR0 - 1; }
		if (last - first >= BUF_ROWS) first = last - BUF_ROWS + 1;

		for (int r = first; r <= last; r++)
			for (int c = c0; c < c0 + BUF_COLS; c++)
				blitMapTile(map, tileSheet, playfield, c, r);
	}

	loadedC0 = c0;
	loadedR0 = r0;
}

USHORT* buildCopperList(USHORT* copList, int camX, int camY, const UBYTE* playfield, const UBYTE* hud,
                        const UWORD* const* sprChains) {
	USHORT* copPtr = copList;

	int bufX = playfieldReadX(camX);
	int bufY = wrapMod(camY, PLAYFIELD_H);
	int wordOffset = (bufX / 16) * 2;
	int subX = 15 - (camX & 15);
	UWORD bplcon1_val = subX | (subX << 4);

	copPtr = screenScanDefault(copPtr);

	// Sprite pointers. Rebuilt every frame because the chains are rebuilt every frame; channels
	// with no bullets on them get a bare terminator and fetch nothing.
	for (int s = 0; s < SPR_TOTAL; s++) {
		const ULONG addr = (ULONG)sprChains[s];
		*copPtr++ = offsetof(struct Custom, sprpt[0]) + s * sizeof(APTR);
		*copPtr++ = (UWORD)(addr >> 16);
		*copPtr++ = offsetof(struct Custom, sprpt[0]) + s * sizeof(APTR) + 2;
		*copPtr++ = (UWORD)addr;
	}

	// 32 Colors from gamePalette
	for (int i = 0; i < 32; i++) {
		copPtr = copSetColor(copPtr, i, gamePalette[i]);
	}

	// Playfield display registers
	*copPtr++ = offsetof(struct Custom, bplcon0);
	*copPtr++ = (0 << 10)/*dual pf*/ | (1 << 9)/*color*/ | (BITPLANES << 12);
	*copPtr++ = offsetof(struct Custom, bplcon1);
	*copPtr++ = bplcon1_val;
	*copPtr++ = offsetof(struct Custom, bplcon2);
	*copPtr++ = 1 << 6;

	// Bitplane modulos (interleaved 5 planes on the double-wide buffer)
	*copPtr++ = offsetof(struct Custom, bpl1mod);
	*copPtr++ = PLAYFIELD_MODULO;
	*copPtr++ = offsetof(struct Custom, bpl2mod);
	*copPtr++ = PLAYFIELD_MODULO;

	// Top of playfield bitplane pointers
	const UBYTE* planes[BITPLANES];
	for (int p = 0; p < BITPLANES; p++) {
		planes[p] = playfield + (bufY * PLAYFIELD_LINE_BYTES) + (p * PLAYFIELD_ROW_BYTES) + wordOffset;
	}
	copPtr = copSetPlanes(0, copPtr, planes, BITPLANES);

	// Vertical wrap via copper: if the visible view extends past the bottom of the buffer
	if (bufY + VIEW_H > PLAYFIELD_H) {
		int wrapLine = 44 + (PLAYFIELD_H - bufY);
		copPtr = copWaitY(copPtr, wrapLine);
		const UBYTE* wrapPlanes[BITPLANES];
		for (int p = 0; p < BITPLANES; p++) {
			wrapPlanes[p] = playfield + (p * PLAYFIELD_ROW_BYTES) + wordOffset;
		}
		copPtr = copSetPlanes(0, copPtr, wrapPlanes, BITPLANES);
	}

	// HUD Split at line 252 (Y = 44 + 208 = 252 = 0xFC)
	copPtr = copWaitY(copPtr, 252);
	*copPtr++ = offsetof(struct Custom, bplcon0);
	*copPtr++ = (0 << 10) | (1 << 9) | (HUD_BITPLANES << 12); // 3 planes for HUD (8 colors)
	*copPtr++ = offsetof(struct Custom, bplcon1);
	*copPtr++ = 0; // no horizontal scroll for HUD
	*copPtr++ = offsetof(struct Custom, bpl1mod);
	*copPtr++ = (SCREEN_W / 8) * (HUD_BITPLANES - 1); // 40 * 2 = 80 bytes
	*copPtr++ = offsetof(struct Custom, bpl2mod);
	*copPtr++ = (SCREEN_W / 8) * (HUD_BITPLANES - 1);

	const UBYTE* hudPlanes[HUD_BITPLANES];
	for (int p = 0; p < HUD_BITPLANES; p++) {
		hudPlanes[p] = hud + (p * (SCREEN_W / 8));
	}
	copPtr = copSetPlanes(0, copPtr, hudPlanes, HUD_BITPLANES);

	// The panel's own eight colours. Three planes read registers 0-7, which the playfield spends
	// on greys; swapping them here costs seven copper moves and gives the panel brass, red and
	// green without taking a single entry from the playfield. Colour 0 is shared and left alone,
	// and the panel's top two rows are blank, so these land while nothing visible uses them. The
	// list sets all 32 again at the top of the next frame.
	for (int i = 1; i < (1 << HUD_BITPLANES); i++)
		copPtr = copSetColor(copPtr, i, hudPalette[i]);

	// End copper list
	*copPtr++ = 0xffff;
	*copPtr++ = 0xfffe;

	return copPtr;
}

// --- the HUD panel ---------------------------------------------------------------------------
//
// 320x48, three planes, below the copper split. Everything on it is drawn in whole bytes: every
// field starts on an 8 pixel boundary and is a whole number of characters wide, so a glyph row
// is one byte per plane and drawing a field also paints its background. That makes a redraw cheap
// enough to do the frame a value changes rather than on a timer -- a 26 character message is
// about 600 byte writes -- and it removes the separate clear pass the old per-pixel text needed.

#define HUD_PLANE_BYTES (SCREEN_W / 8)
#define HUD_LINE_BYTES  (HUD_PLANE_BYTES * HUD_BITPLANES)

enum {
	HUDC_BG = 0,        // shared with the playfield's colour 0, so the split cannot show
	HUDC_PANEL,         // empty bar cells
	HUDC_EDGE_DARK,
	HUDC_EDGE,          // labels and the light border
	HUDC_BRASS,
	HUDC_DANGER,
	HUDC_HEALTH,
	HUDC_TEXT,
};

const UWORD hudPalette[1 << HUD_BITPLANES] = {
	0x0112,             // 0  = gamePalette[0]
	0x0334,             // 1  empty cell
	0x0445,             // 2  dark edge, instrument labels
	0x0889,             // 3  light edge, labels
	0x0ba3,             // 4  brass
	0x0c33,             // 5  danger red
	0x06a4,             // 6  stamina green
	0x0eee,             // 7  text
};

// Field positions: x in bytes (8 pixel columns), y in pixels. Byte 0 and byte 39 carry the side
// borders, so text lives in bytes 1..38.
#define HUD_ROW_A        8
#define HUD_ROW_B       20
#define HUD_ROW_C       34

#define HUD_CLASS_X      1      // row A
#define HUD_NODES_X     15      // row A, "NODES n/n"
#define HUD_BRASS_X     29      // row A, "BRASS nnnn"
#define HUD_BAR_X        1      // row B, one byte per stamina cell
#define HUD_MSG_X       12      // row B
#define HUD_MSG_CHARS   26
#define HUD_LEVEL_X      1      // row C, "LEVEL nn"
#define HUD_PROF_X      14      // row C, "LINE nnnn DRW nnn BOBS nn"

static_assert(HUD_MSG_X + HUD_MSG_CHARS <= HUD_PLANE_BYTES - 1, "HUD message runs into the border");
static_assert(HUD_BAR_X + PLAYER_STAMINA_MAX < HUD_MSG_X, "HUD stamina bar runs into the message");

static void hudText(UBYTE* hud, int xb, int y, const char* s, int color) {
	for (; *s; s++, xb++) {
		const UBYTE* g = fontGlyph(*s);
		UBYTE* line = hud + y * HUD_LINE_BYTES + xb;
		for (int row = 0; row < 8; row++, line += HUD_LINE_BYTES) {
			const UBYTE bits = g[row];
			for (int p = 0; p < HUD_BITPLANES; p++)
				line[p * HUD_PLANE_BYTES] = ((color >> p) & 1) ? bits : 0;
		}
	}
}

// Decimal by repeated subtraction. The 68000 has no 32-bit divide, so `% 10` is a library call per
// digit; this is a handful of subtractions. value must already fit in digits.
static void formatNumber(char* out, int value, int digits) {
	static const short pow10[] = { 1, 10, 100, 1000, 10000 };
	for (int i = 0; i < digits; i++) {
		const int p = pow10[digits - 1 - i];
		char c = '0';
		while (value >= p) { value -= p; c++; }
		out[i] = c;
	}
	out[digits] = 0;
}

static int clampTo(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }

// What is on the panel now, so hudUpdate redraws a field only when it has changed. -1 forces a draw.
static int         shownHealth, shownMax, shownBrass, shownNodes, shownNodesTotal, shownLevel;
static const char* shownMessage;
static bool        shownAnyMessage;

void initHUD(UBYTE* hudBuffer) {
	memclr(hudBuffer, HUD_BYTES);

	// Rows 0-1 stay blank: the copper changes colours 1-7 during the first line of the panel.
	// Then a light rule over a dark one, and dark sides down to the bottom.
	for (int b = 0; b < HUD_PLANE_BYTES; b++) {
		UBYTE* row2 = hudBuffer + 2 * HUD_LINE_BYTES + b;
		UBYTE* row3 = hudBuffer + 3 * HUD_LINE_BYTES + b;
		for (int p = 0; p < HUD_BITPLANES; p++) {
			row2[p * HUD_PLANE_BYTES] = ((HUDC_EDGE      >> p) & 1) ? 0xff : 0x00;
			row3[p * HUD_PLANE_BYTES] = ((HUDC_EDGE_DARK >> p) & 1) ? 0xff : 0x00;
		}
	}
	for (int y = 4; y < HUD_H; y++) {
		UBYTE* row = hudBuffer + y * HUD_LINE_BYTES;
		for (int p = 0; p < HUD_BITPLANES; p++) {
			if (!((HUDC_EDGE_DARK >> p) & 1)) continue;
			row[p * HUD_PLANE_BYTES + 0]                   |= 0x80;
			row[p * HUD_PLANE_BYTES + HUD_PLANE_BYTES - 1] |= 0x01;
		}
	}

	// Fixed text. One class until M7.
	hudText(hudBuffer, HUD_CLASS_X,     HUD_ROW_A, "MILL-HAND", HUDC_BRASS);
	hudText(hudBuffer, HUD_NODES_X,     HUD_ROW_A, "NODES", HUDC_EDGE);
	hudText(hudBuffer, HUD_BRASS_X,     HUD_ROW_A, "BRASS", HUDC_EDGE);
	hudText(hudBuffer, HUD_LEVEL_X,     HUD_ROW_C, "LEVEL", HUDC_EDGE);

	// The profiler readout. Dimmer than the game's own fields, because it is instrumentation.
	hudText(hudBuffer, HUD_PROF_X,      HUD_ROW_C, "LINE", HUDC_EDGE_DARK);
	hudText(hudBuffer, HUD_PROF_X + 10, HUD_ROW_C, "DRW",  HUDC_EDGE_DARK);
	hudText(hudBuffer, HUD_PROF_X + 18, HUD_ROW_C, "BOBS", HUDC_EDGE_DARK);

	shownHealth = shownMax = shownBrass = shownNodes = shownNodesTotal = shownLevel = -1;
	shownMessage    = 0;
	shownAnyMessage = true;     // force the first draw to blank the message field
}

void hudUpdate(UBYTE* hudBuffer, int health, int maxHealth, int brass, int nodesOn, int nodesTotal,
               int level, const char* message) {
	char digits[6];

	if (health != shownHealth || maxHealth != shownMax) {
		shownHealth = health;
		shownMax    = maxHealth;
		// One byte per cell: seven pixels lit and a one pixel gap. Cells past the class's Stamina
		// are not drawn at all, so the Weaver's bar is visibly short rather than mostly empty.
		// Red at two or below, which is when a player needs to be told without reading it.
		const int fill = (health <= 2) ? HUDC_DANGER : HUDC_HEALTH;
		for (int i = 0; i < PLAYER_STAMINA_MAX; i++) {
			const int c = (i >= maxHealth) ? HUDC_BG : ((i < health) ? fill : HUDC_PANEL);
			UBYTE* line = hudBuffer + HUD_ROW_B * HUD_LINE_BYTES + HUD_BAR_X + i;
			for (int row = 0; row < 7; row++, line += HUD_LINE_BYTES)
				for (int p = 0; p < HUD_BITPLANES; p++)
					line[p * HUD_PLANE_BYTES] = ((c >> p) & 1) ? 0xfe : 0x00;
		}
	}

	if (brass != shownBrass) {
		shownBrass = brass;
		formatNumber(digits, clampTo(brass, 0, 9999), 4);
		hudText(hudBuffer, HUD_BRASS_X + 6, HUD_ROW_A, digits, HUDC_BRASS);
	}

	if (nodesOn != shownNodes || nodesTotal != shownNodesTotal) {
		shownNodes      = nodesOn;
		shownNodesTotal = nodesTotal;
		char n[4] = { (char)('0' + clampTo(nodesOn, 0, 9)), '/', (char)('0' + clampTo(nodesTotal, 0, 9)), 0 };
		hudText(hudBuffer, HUD_NODES_X + 6, HUD_ROW_A, n,
		        (nodesOn >= nodesTotal) ? HUDC_HEALTH : HUDC_TEXT);
	}

	if (level != shownLevel) {
		shownLevel = level;
		formatNumber(digits, clampTo(level, 0, 99), 2);
		hudText(hudBuffer, HUD_LEVEL_X + 6, HUD_ROW_C, digits, HUDC_TEXT);
	}

	// Messages are static strings, so the pointer is the identity: the same message repeated by
	// standing on the sealed exit costs nothing after the first frame.
	if (message != shownMessage || (!message && shownAnyMessage)) {
		shownMessage    = message;
		shownAnyMessage = (message != 0);
		char line[HUD_MSG_CHARS + 1];
		int  i = 0;
		if (message) for (; message[i] && i < HUD_MSG_CHARS; i++) line[i] = message[i];
		for (; i < HUD_MSG_CHARS; i++) line[i] = ' ';
		line[HUD_MSG_CHARS] = 0;
		hudText(hudBuffer, HUD_MSG_X, HUD_ROW_B, line, HUDC_TEXT);
	}
}

void hudSetProfile(UBYTE* hudBuffer, int bobs, int rasterLine, int drawLine) {
	char digits[6];

	// How far down the frame the work got. Past 312 is a dropped frame.
	formatNumber(digits, clampTo(rasterLine, 0, 9999), 4);
	hudText(hudBuffer, HUD_PROF_X + 5, HUD_ROW_C, digits, HUDC_EDGE);

	// The line bob drawing began on. Everything above it on screen was painted by the raster
	// while the bobs were erased, so this number is literally how much of the screen flickers.
	formatNumber(digits, clampTo(drawLine, 0, 999), 3);
	hudText(hudBuffer, HUD_PROF_X + 14, HUD_ROW_C, digits, HUDC_EDGE);

	formatNumber(digits, clampTo(bobs, 0, 99), 2);
	hudText(hudBuffer, HUD_PROF_X + 23, HUD_ROW_C, digits, HUDC_EDGE);
}
