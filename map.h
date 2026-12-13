#pragma once
#ifndef CHORLEY_MAP_H
#define CHORLEY_MAP_H

#include "support/gcc8_c_support.h"
#include "game/gamedefs.h"
#include <exec/types.h>

// Procedural 128x128 map generator representing post-apocalyptic Chorley
void generateMap(UBYTE* map);

// The collision layer, derived from the tile layer through a table of what each tile *is*.
//
// Keeping it a derivation rather than a second hand-authored layer means the art and the
// collision cannot drift apart, which they would the first time a tile got repainted. When real
// levels arrive the table stays and the tile layer stops being procedural; nothing else changes.
void generateMapAttrs(const UBYTE* map, UBYTE* attrs);

// The attribute byte a tile index carries. The map changes after generation -- gates open,
// pickups are taken -- and every change goes through this, so the table stays the only place
// that says what a tile is.
UBYTE tileAttr(UBYTE t);

// Attributes of the tile at (tx, ty). Off the map reads as solid, so nothing can walk or shoot
// its way out of the world even if the border tiles are ever changed.
__attribute__((always_inline)) inline UBYTE getMapAttr(const UBYTE* attrs, int tx, int ty) {
	if (tx < 0 || tx >= MAP_W || ty < 0 || ty >= MAP_H) return ATTR_SOLID;
	return attrs[ty * MAP_W + tx];
}

// Attributes under a world pixel.
__attribute__((always_inline)) inline UBYTE attrAtPixel(const UBYTE* attrs, int wx, int wy) {
	return getMapAttr(attrs, wx >> 4, wy >> 4);
}

// The OR of the attributes under an axis-aligned box of world pixels. Boxes are at most one tile
// across in each axis (static_assert in gamedefs.h), so the four corners cover every tile the box
// touches and this is exact rather than a sample.
__attribute__((always_inline)) inline UBYTE attrAtBox(const UBYTE* attrs, int x, int y, int w, int h) {
	const int x1 = x + w - 1, y1 = y + h - 1;
	return (UBYTE)(attrAtPixel(attrs, x,  y)
	             | attrAtPixel(attrs, x1, y)
	             | attrAtPixel(attrs, x,  y1)
	             | attrAtPixel(attrs, x1, y1));
}

// Get tile index at (tx, ty) with boundary safety
__attribute__((always_inline)) inline UBYTE getMapTile(const UBYTE* map, int tx, int ty) {
	if (tx < 0) tx = 0;
	else if (tx >= MAP_W) tx = MAP_W - 1;
	if (ty < 0) ty = 0;
	else if (ty >= MAP_H) ty = MAP_H - 1;
	return map[ty * MAP_W + tx];
}

#endif // CHORLEY_MAP_H
