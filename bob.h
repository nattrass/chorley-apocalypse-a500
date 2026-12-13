#pragma once
#ifndef CHORLEY_BOB_H
#define CHORLEY_BOB_H

#include "support/gcc8_c_support.h"
#include "game/gamedefs.h"
#include <exec/types.h>

// Bob drawing over the scrolling playfield.
//
// The playfield is single-buffered and scrolls under the bobs, so "restore behind" cannot mean
// "put back the pixels that were there" from a saved copy: the buffer is indexed by *world*
// position (map column c always lives in buffer slot c % BUF_COLS), so the background under a
// bob is fully described by the map tiles it covered. Restoring is therefore re-blitting those
// tiles from the tile sheet -- no scratch chip RAM, no ordering constraints between overlapping
// bobs, and immune to the seam blitter having rewritten the area in between.
//
// The frame order that makes it work is:
//
//   1. restore every rect drawn last frame          (playfield is pure background again)
//   2. move entities and the camera
//   3. blit the tile seams for the new camera
//   4. draw every bob, recording the rect it covered
//
// Step 1 before step 3 because a restore must not put stale tiles back over a fresh seam.

struct RenderCtx {
	UBYTE*       playfield;
	const UBYTE* tileSheet;
	const UBYTE* map;
	int          camX, camY;
};

// The tile rect a bob covered, in map coordinates plus the buffer half it was drawn in.
// Recorded by bobDraw, consumed by bobRestore on the next frame.
struct BobRect {
	short mapC0, mapR0;
	UBYTE bufC0;        // buffer tile column of mapC0: picks which of the two duplicate halves
	UBYTE nc, nr;
};

// Draw one bob frame with its mask, cookie-cut, at world pixel (wx, wy). Clips to the buffer's
// loaded window and splits across the vertical wrap. Returns false if nothing was drawn, in
// which case rec is not filled in.
bool bobDraw(const RenderCtx* ctx, const UBYTE* frame, int srcWords, int h, int wx, int wy, BobRect* rec);

// Put the background back by re-blitting the map tiles the rect covered. Blits through
// blitTile, so the caller must have run tileBlitBegin() since anything else last used the
// blitter -- bobRestoreAll() does it once for the whole run.
void bobRestore(const RenderCtx* ctx, const BobRect* rec);

// The frame's draw list.
//
// Every bob drawn in a frame records the tile rect it covered, and the next frame puts those
// tiles back before anything moves. The list is shared rather than per-subsystem because the
// restore has to happen in one run -- one tileBlitBegin() for the lot -- and because nothing
// about a rect says which subsystem drew it. The player, the bullets that missed a sprite
// channel, the enemies and the stress grid all register here.
//
//   bobFrameBegin()   starts a frame: this frame's list becomes empty, last frame's is queued
//   bobDrawTracked()  puts one queued rect back, then draws and records -- the only way to draw
//   bobFrameEnd()     puts back whatever is still queued
//
// The restores are spread through the draw phase rather than done in a block before it, because
// on a single-buffered playfield an erased bob is really gone from the screen. See bob.cpp.
//
// Sized for the worst frame: the player, the whole bullet pool, every enemy, and the stress grid.
#define MAX_DRAWN (1 + MAX_BULLETS + MAX_ENEMIES + STRESS_BOBS)

void bobFrameBegin(void);
bool bobDrawTracked(const RenderCtx* ctx, const UBYTE* frame, int srcWords, int h, int wx, int wy);
void bobFrameEnd(const RenderCtx* ctx);
int  bobDrawnCount(void);

// Forget every recorded rect, for when the playfield is about to be refilled from scratch and
// there is nothing left to restore.
void bobReset(void);

// Procedural drawing primitives, shared by every generator in the project. Startup only --
// they are per-pixel CPU work and belong inside warpmode(), never in a frame.
// Colour 0 is transparent: it clears the bob's mask bit rather than writing black.
void fillDisc(UBYTE* frame, int words, int size, int cx, int cy, int r, int color);
void fillStroke(UBYTE* frame, int words, int size, int x0, int y0, int x1, int y1, int r, int color);

// Procedural placeholder art, generated at startup inside warpmode().
void generatePlayerBobs(UBYTE* sheet);   // CLASS_BOB_BYTES: 8 directions x 2 anim frames, 32x32
void generateBulletBobs(UBYTE* sheet);   // BULLET_SHEET_BYTES: 8 directions, 16x16

// Unit vectors for the 8 facings, in 1/16 pixel. 0 = north, then clockwise.
extern const short dirX[BOB_DIRECTIONS];
extern const short dirY[BOB_DIRECTIONS];

#endif // CHORLEY_BOB_H
