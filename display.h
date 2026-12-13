#pragma once
#ifndef CHORLEY_DISPLAY_H
#define CHORLEY_DISPLAY_H

#include "support/gcc8_c_support.h"
#include "game/gamedefs.h"
#include <exec/types.h>

// Set the blitter registers every tile blit shares. Must precede any run of blitTile calls.
void tileBlitBegin(void);

// Blit a 16x16 tile (5 planes interleaved) into the double-wide playfield buffer. Assumes
// tileBlitBegin() has run since the last time anything else touched the blitter.
void blitTile(const UBYTE* tileSheet, UBYTE* playfield, int tileIdx, int bufTileX, int bufTileY);

// Fill the initial 22x17 view from map (duplicated at +22 cols)
void initPlayfield(UBYTE* playfield, const UBYTE* tileSheet, const UBYTE* map, int startCamX, int startCamY);

// Update playfield seams when camera moves across tile boundaries
void updateTileSeams(int oldTileX, int oldTileY, int newTileX, int newTileY,
                     const UBYTE* map, const UBYTE* tileSheet, UBYTE* playfield);

// A map tile has changed: if the buffer holds it, blit it into both halves now. If it does not,
// do nothing -- the seam blitter reads the map when the tile scrolls in. Sets up its own blit
// registers, so it can be called anywhere in the frame; it does invalidate tileBlitBegin().
void playfieldPokeTile(const UBYTE* map, const UBYTE* tileSheet, UBYTE* playfield, int c, int r);

// The buffer no longer holds anything worth keeping, e.g. between levels. Pokes are ignored until
// the next initPlayfield.
void playfieldInvalidate(void);

// Buffer x at which the copper starts reading, i.e. the buffer position of screen x 0.
//
// Normally that is just camX within one buffer half, but a bob straddling the left screen edge
// has to be clipped against a whole word of buffer *before* the read start, and when the read
// start lands inside the first tile there is none. The two halves hold identical pixels, so in
// that case the copper reads the far copy instead, which has 384 pixels of room in front of it.
// bobDraw uses the same anchor, and the two must agree or bobs land in the half nobody is
// looking at.
__attribute__((always_inline)) inline int playfieldReadX(int camX) {
	int x = wrapMod(camX, PLAYFIELD_HALF_W);
	if (x < TILE_SIZE) x += PLAYFIELD_HALF_W;
	return x;
}

// Build copper list for current camera position and HUD split. sprChains[] is the sprite chain
// to point each of the eight SPRxPT registers at, from spritesBuild().
USHORT* buildCopperList(USHORT* copList, int camX, int camY, const UBYTE* playfield, const UBYTE* hud,
                        const UWORD* const* sprChains);

// The HUD panel's eight colours, which the copper loads at the split.
extern const UWORD hudPalette[1 << HUD_BITPLANES];

// Render the fixed parts of the 320x48 3-bitplane HUD panel and mark every field for redraw.
void initHUD(UBYTE* hudBuffer);

// The game's own fields: stamina bar, Brass, nodes, level and the message line. Call it every
// frame; a field is redrawn only on the frame its value changes. message is a static string or 0.
void hudUpdate(UBYTE* hudBuffer, int health, int maxHealth, int brass, int nodesOn, int nodesTotal,
               int level, const char* message);

// The profiler readout: bobs blitted, the raster line the frame's work ended on, and the line bob
// drawing began on. The caller holds each at its worst over a window and calls this per window.
void hudSetProfile(UBYTE* hudBuffer, int bobs, int rasterLine, int drawLine);

#endif // CHORLEY_DISPLAY_H
