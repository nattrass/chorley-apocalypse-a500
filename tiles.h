#pragma once
#ifndef CHORLEY_TILES_H
#define CHORLEY_TILES_H

#include "support/gcc8_c_support.h"
#include "game/gamedefs.h"
#include <exec/types.h>

// 32-color palette in OCS format (0x0RGB) according to DESIGN.md
extern const UWORD gamePalette[32];

// Generate the procedural tiles (16x16, 5 bitplanes interleaved). Terrain tiles are numbered
// with high-contrast borders so the map can be read off the screen; object tiles, from
// TILE_FIRST_OBJECT up, are drawn plain so they read as the things they are.
void generateTileSheet(UBYTE* tileSheet);

// The 8x8 glyph for a character, one byte per row, most significant bit leftmost. Lower case
// folds to upper; anything the font lacks comes back as a space.
const UBYTE* fontGlyph(char c);

#endif // CHORLEY_TILES_H
