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

void initPlayfield(UBYTE* playfield, const UBYTE* tileSheet, const UBYTE* map, int startCamX, int startCamY) {
	const int c0 = (startCamX / TILE_SIZE) - BUF_ANCHOR;
	const int r0 = (startCamY / TILE_SIZE) - BUF_ANCHOR;

	tileBlitBegin();
	for (int r = r0; r < r0 + BUF_ROWS; r++)
		for (int c = c0; c < c0 + BUF_COLS; c++)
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

	// End copper list
	*copPtr++ = 0xffff;
	*copPtr++ = 0xfffe;

	return copPtr;
}

#define HUD_LINE_BYTES ((SCREEN_W / 8) * HUD_BITPLANES)

// drawTextPlanar only touches the pixels a glyph sets, so a shorter number would leave the tail
// of the last one behind. Anything redrawn every frame gets its box cleared first.
static void clearHudBox(UBYTE* hudBuffer, int x, int y, int w, int h) {
	for (int row = y; row < y + h; row++) {
		UBYTE* linePtr = hudBuffer + row * HUD_LINE_BYTES;
		for (int px = x; px < x + w; px++) {
			const int   byteOff = px >> 3;
			const UBYTE mask    = (UBYTE)(1 << (7 - (px & 7)));
			for (int p = 0; p < HUD_BITPLANES; p++)
				linePtr[p * (SCREEN_W / 8) + byteOff] &= (UBYTE)~mask;
		}
	}
}

static void formatNumber(char* out, int value, int digits) {
	for (int i = digits - 1; i >= 0; i--) {
		out[i] = (char)('0' + (value % 10));
		value /= 10;
	}
	out[digits] = 0;
}

void initHUD(UBYTE* hudBuffer) {
	memclr(hudBuffer, HUD_BYTES);

	// 1. Metallic top border
	for (int y = 0; y < 3; y++) {
		UBYTE* row = hudBuffer + y * HUD_LINE_BYTES;
		for (int b = 0; b < (SCREEN_W / 8); b++) {
			row[0 * (SCREEN_W / 8) + b] = 0xff;
			row[1 * (SCREEN_W / 8) + b] = (y < 2) ? 0xff : 0x00;
			row[2 * (SCREEN_W / 8) + b] = (y == 0) ? 0xff : 0x00;
		}
	}

	// 2. Side borders
	for (int y = 3; y < HUD_H; y++) {
		UBYTE* row = hudBuffer + y * HUD_LINE_BYTES;
		row[0]  |= 0x80;
		row[39] |= 0x01;
	}

	// 3. Fixed text. Eight pixels per character and drawTextPlanar clips nothing, so an n
	// character field has to start at or before 320 - 8n, and no row may start past y = 40.
	drawTextPlanar(hudBuffer, HUD_LINE_BYTES, HUD_BITPLANES,   8,  8, "CHORLEY APOCALYPSE", 7);
	drawTextPlanar(hudBuffer, HUD_LINE_BYTES, HUD_BITPLANES, 168,  8, "M4: FOE", 5);
	drawTextPlanar(hudBuffer, HUD_LINE_BYTES, HUD_BITPLANES, 232,  8, "GROUND:", 7);
	drawTextPlanar(hudBuffer, HUD_LINE_BYTES, HUD_BITPLANES,   8, 20, "HEALTH:", 7);
	drawTextPlanar(hudBuffer, HUD_LINE_BYTES, HUD_BITPLANES,   8, 32, "T:STRESS ESC:EXIT", 6);
	drawTextPlanar(hudBuffer, HUD_LINE_BYTES, HUD_BITPLANES, 152, 20, "FOE:", 7);
	drawTextPlanar(hudBuffer, HUD_LINE_BYTES, HUD_BITPLANES, 208, 20, "BOBS:", 7);
	drawTextPlanar(hudBuffer, HUD_LINE_BYTES, HUD_BITPLANES, 208, 32, "LINE:", 7);
	drawTextPlanar(hudBuffer, HUD_LINE_BYTES, HUD_BITPLANES, 152, 32, "DRW:", 7);
}

void hudSetCounters(UBYTE* hudBuffer, int bobs, int rasterLine, UBYTE ground,
                    int health, int enemies, int drawLine) {
	char digits[6];

	if (bobs > 99) bobs = 99;
	clearHudBox(hudBuffer, 248, 20, 24, 8);
	formatNumber(digits, bobs, 2);
	drawTextPlanar(hudBuffer, HUD_LINE_BYTES, HUD_BITPLANES, 248, 20, digits, 7);

	// The line bob drawing began on. Everything above it on screen was painted by the raster
	// while the bobs were erased, so this number is literally how much of the screen flickers.
	if (drawLine > 999) drawLine = 999;
	clearHudBox(hudBuffer, 184, 32, 24, 8);
	formatNumber(digits, drawLine, 3);
	drawTextPlanar(hudBuffer, HUD_LINE_BYTES, HUD_BITPLANES, 184, 32, digits, 7);

	if (rasterLine > 9999) rasterLine = 9999;
	clearHudBox(hudBuffer, 248, 32, 40, 8);
	formatNumber(digits, rasterLine, 4);
	drawTextPlanar(hudBuffer, HUD_LINE_BYTES, HUD_BITPLANES, 248, 32, digits, 7);

	// Health as a bar of blocks rather than a number: at seven units you read a bar instantly
	// and have to think about a digit. Drawn in the danger colour once it is down to two.
	{
		char bar[PLAYER_STAMINA_MAX + 1];
		int  h = health;
		if (h < 0) h = 0; else if (h > PLAYER_STAMINA_MAX) h = PLAYER_STAMINA_MAX;
		for (int i = 0; i < PLAYER_STAMINA_MAX; i++) bar[i] = (i < h) ? '#' : '.';
		bar[PLAYER_STAMINA_MAX] = 0;
		clearHudBox(hudBuffer, 64, 20, PLAYER_STAMINA_MAX * 8, 8);
		drawTextPlanar(hudBuffer, HUD_LINE_BYTES, HUD_BITPLANES, 64, 20, bar, (h <= 2) ? 5 : 3);
	}

	if (enemies > 9) enemies = 9;
	clearHudBox(hudBuffer, 184, 20, 8, 8);
	formatNumber(digits, enemies, 1);
	drawTextPlanar(hudBuffer, HUD_LINE_BYTES, HUD_BITPLANES, 184, 20, digits, 7);

	// Solid / Water / Hazard / Trigger, each letter lit only where its bit is set.
	char g[5];
	g[0] = (ground & ATTR_SOLID)   ? 'S' : '-';
	g[1] = (ground & ATTR_WATER)   ? 'W' : '-';
	g[2] = (ground & ATTR_HAZARD)  ? 'H' : '-';
	g[3] = (ground & ATTR_TRIGGER) ? 'T' : '-';
	g[4] = 0;
	clearHudBox(hudBuffer, 288, 8, 32, 8);
	drawTextPlanar(hudBuffer, HUD_LINE_BYTES, HUD_BITPLANES, 288, 8, g,
	               (ground & ATTR_HAZARD) ? 5 : 7);
}
