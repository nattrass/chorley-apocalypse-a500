// Chorley Apocalypse - Milestone 5: a level you can start, open up and leave (50Hz)
#define MUSIC

#include "support/gcc8_c_support.h"
#include "game/gamedefs.h"
#include "system.h"
#include "copper.h"
#include "music.h"
#include "tiles.h"
#include "map.h"
#include "display.h"
#include "keyboard.h"
#include "bob.h"
#include "sprites.h"
#include "player.h"
#include "enemy.h"
#include "level.h"

#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/graphics.h>
#include <graphics/gfxbase.h>
#include <graphics/view.h>
#include <exec/execbase.h>
#include <hardware/custom.h>
#include <hardware/dmabits.h>
#include <hardware/intbits.h>

// Global variables
struct ExecBase *SysBase;
volatile struct Custom *custom;
struct DosLibrary *DOSBase;
struct GfxBase *GfxBase;

// Frame counter for profiling
volatile short frameCounter = 0;

#define KEY_T 0x14

__attribute__((always_inline)) inline short MouseLeft() {
	return !((*(volatile UBYTE*)0xbfe001) & 64);
}

static __attribute__((interrupt)) void interruptHandler() {
	// Acknowledge VBL only. ThePlayer owns EXTER for audio-DMA timing.
	custom->intreq = (1 << INTB_VERTB);
	custom->intreq = (1 << INTB_VERTB); // reset vbl req twice for a4000 bug

#ifdef MUSIC
	p61Music();
#endif

	frameCounter++;
}

// Terrain, then the level's objects over it, then the cast. CPU only: the playfield is filled
// separately, because the first time this runs the system has not been taken over yet. Spawns are
// generated after the objects so that none lands on a gate, a node or a pickup.
static void buildLevel(UBYTE* map, UBYTE* attrs, UBYTE* spawns) {
	generateMap(map);
	generateMapAttrs(map, attrs);
	levelStart();
	enemiesInit(spawns, generateEnemySpawns(map, attrs, spawns));
	entitiesInit(levelStartX(), levelStartY());
}

// The camera centred on the player's start, clamped to the map.
static void cameraOnStart(int* camX, int* camY) {
	int x = levelStartX() + BOB_W / 2 - SCREEN_W / 2;
	int y = levelStartY() + BOB_H / 2 - VIEW_H / 2;
	const int maxX = MAP_W * TILE_SIZE - SCREEN_W;
	const int maxY = MAP_H * TILE_SIZE - VIEW_H;
	*camX = x < 0 ? 0 : (x > maxX ? maxX : x);
	*camY = y < 0 ? 0 : (y > maxY ? maxY : y);
}

int main() {
	SysBase = *((struct ExecBase**)4UL);
	custom = (struct Custom*)0xdff000;

	GfxBase = (struct GfxBase *)OpenLibrary((CONST_STRPTR)"graphics.library", 0);
	if (!GfxBase) Exit(0);

	DOSBase = (struct DosLibrary*)OpenLibrary((CONST_STRPTR)"dos.library", 0);
	if (!DOSBase) Exit(0);

	// The start position belongs to the level now: see level.cpp.
	int camX, camY;
	cameraOnStart(&camX, &camY);
	int lastTileX = camX / TILE_SIZE;
	int lastTileY = camY / TILE_SIZE;

	// Pointers for dynamically allocated buffers in Chip & Slow RAM
	UBYTE* playfieldBuffer = NULL;
	UBYTE* tileSheet = NULL;
	UBYTE* hudBuffer = NULL;
	UBYTE* playerSheet = NULL;
	UBYTE* bulletSheet = NULL;
	UWORD* spriteSheet = NULL;
	UWORD* spriteChains = NULL;
	USHORT* copperLists[2] = { NULL, NULL };
	UBYTE* mapData = NULL;
	UBYTE* mapAttrs = NULL;
	UBYTE* enemySheet = NULL;
	UBYTE* enemySpawns = NULL;

	warpmode(1);

	// 1. Allocate Chip RAM buffers. Everything the blitter or copper touches lives here.
	playfieldBuffer = (UBYTE*)AllocMem(PLAYFIELD_BYTES, MEMF_CHIP | MEMF_CLEAR);
	tileSheet       = (UBYTE*)AllocMem(TILESHEET_BYTES, MEMF_CHIP | MEMF_CLEAR);
	hudBuffer       = (UBYTE*)AllocMem(HUD_BYTES, MEMF_CHIP | MEMF_CLEAR);
	playerSheet     = (UBYTE*)AllocMem(CLASS_BOB_BYTES, MEMF_CHIP | MEMF_CLEAR);
	bulletSheet     = (UBYTE*)AllocMem(BULLET_SHEET_BYTES, MEMF_CHIP | MEMF_CLEAR);
	spriteSheet     = (UWORD*)AllocMem(SPR_SHEET_BYTES, MEMF_CHIP | MEMF_CLEAR);
	spriteChains    = (UWORD*)AllocMem(SPR_BUFFER_BYTES, MEMF_CHIP | MEMF_CLEAR);
	enemySheet      = (UBYTE*)AllocMem(ENEMY_SHEET_BYTES, MEMF_CHIP | MEMF_CLEAR);
	copperLists[0]  = (USHORT*)AllocMem(1024, MEMF_CHIP | MEMF_CLEAR);
	copperLists[1]  = (USHORT*)AllocMem(1024, MEMF_CHIP | MEMF_CLEAR);

	// 2. Allocate Slow/Fast RAM for the 128x128 map. Neither layer is touched by a custom chip,
	// so neither has to be chip RAM -- which matters, because together they are 32KB.
	mapData  = (UBYTE*)AllocMem(MAP_BYTES, MEMF_PUBLIC | MEMF_CLEAR);
	mapAttrs = (UBYTE*)AllocMem(MAP_BYTES, MEMF_PUBLIC | MEMF_CLEAR);
	// Spawn points are map data and nothing but the CPU reads them, so they live out here too.
	enemySpawns = (UBYTE*)AllocMem(MAX_SPAWNS * 3, MEMF_PUBLIC | MEMF_CLEAR);

	if (!playfieldBuffer || !tileSheet || !hudBuffer || !playerSheet || !bulletSheet ||
	    !spriteSheet || !spriteChains || !copperLists[0] || !copperLists[1] ||
	    !mapData || !mapAttrs || !enemySheet || !enemySpawns) {
		KPrintF("Memory allocation failed!\n");
		warpmode(0);
		Exit(0);
	}

	// 3. Procedural asset and map generation during warpmode (CPU only)
	generateTileSheet(tileSheet);
	levelBind(mapData, mapAttrs, tileSheet, playfieldBuffer);
	buildLevel(mapData, mapAttrs, enemySpawns);
	generatePlayerBobs(playerSheet);
	generateBulletBobs(bulletSheet);
	generateBulletSprites(spriteSheet);
	generateEnemyBobs(enemySheet);
	initHUD(hudBuffer);

#ifdef MUSIC
	if (p61Init(module) != 0) {
		KPrintF("p61Init failed!\n");
	}
#endif

	warpmode(0);

	// 4. Take over system from AmigaOS
	TakeSystem();
	WaitVbl();
	initKeyboard();

	// Enable Blitter DMA so initPlayfield can blit
	custom->dmacon = DMAF_SETCLR | DMAF_MASTER | DMAF_BLITTER;

	// 5. Blitter initialization (fill initial double-wide playfield view)
	RenderCtx ctx;
	ctx.playfield = playfieldBuffer;
	ctx.tileSheet = tileSheet;
	ctx.map       = mapData;
	ctx.camX      = camX;
	ctx.camY      = camY;

	initPlayfield(playfieldBuffer, tileSheet, mapData, camX, camY);

	// Sprite chains, empty to start with: spritesBuild always writes all eight pointers, so the
	// unused channels get a bare terminator rather than whatever the OS left in SPRxPT.
	SpriteEnt    bulletEnts[MAX_BULLETS];
	UBYTE        bulletPlaced[MAX_BULLETS];
	const UWORD* sprChains[SPR_TOTAL];
	spritesBuild(spriteChains, spriteSheet, bulletEnts, 0, sprChains, bulletPlaced, camX, camY);

	// Build initial copper lists
	buildCopperList(copperLists[0], camX, camY, playfieldBuffer, hudBuffer, sprChains);
	buildCopperList(copperLists[1], camX, camY, playfieldBuffer, hudBuffer, sprChains);

	debug_register_bitmap(playfieldBuffer, "playfield.bpl", PLAYFIELD_W, PLAYFIELD_H, BITPLANES, debug_resource_bitmap_interleaved);
	debug_register_palette(gamePalette, "playfield.pal", 32, 0);
	debug_register_copperlist(copperLists[0], "copper1", 1024, 0);
	// Width is the stored width, guard word included, or the debugger skews every row.
	debug_register_bitmap(playerSheet, "player.bpl", BOB_WORDS * 16,
	                      BOB_H * BOB_DIRECTIONS * BOB_ANIM_FRAMES, BITPLANES,
	                      debug_resource_bitmap_interleaved | debug_resource_bitmap_masked);

	// Initialize Copper and Raster DMA
	int copperIdx = 0;
	custom->cop1lc = (ULONG)copperLists[copperIdx];
	custom->copjmp1 = 0x7fff; // start copper
	custom->dmacon = DMAF_SETCLR | DMAF_MASTER | DMAF_RASTER | DMAF_COPPER | DMAF_BLITTER | DMAF_SPRITE;

	// Install VBL interrupt handler
	SetInterruptHandler((APTR)interruptHandler);
#ifdef MUSIC
	custom->intena = INTF_SETCLR | INTF_INTEN | INTF_VERTB | INTF_EXTER;
#else
	custom->intena = INTF_SETCLR | INTF_INTEN | INTF_VERTB;
#endif

	custom->intreq = 1 << INTB_VERTB;

	bool stressKeyPrev = false;
	int  liveBobs = 0;
	int  spriteBullets = 0;
	int  peakLine = 0;
	int  peakBobs = 0;
	int  hudTick  = 0;   // HUD refresh cadence: loop iterations, not VBLs
	int  peakDraw = 0;

	// 6. Main 50Hz Game Loop
	while (!MouseLeft() && !keyEscPressed()) {
		// Between levels. The cleared level has sat on screen for its pause; build the next one
		// from scratch and refill the playfield. This takes many frames and the screen shows it
		// being redrawn -- a fade wants the title-screen work in M6. It runs before the frame sync
		// so the profiler's frame starts clean afterwards.
		if (levelRestartDue()) {
			warpmode(1);
			playfieldInvalidate();
			levelAdvance();
			buildLevel(mapData, mapAttrs, enemySpawns);
			cameraOnStart(&camX, &camY);
			initPlayfield(playfieldBuffer, tileSheet, mapData, camX, camY);
			bobReset();
			lastTileX = camX / TILE_SIZE;
			lastTileY = camY / TILE_SIZE;
			ctx.camX  = camX;
			ctx.camY  = camY;
			warpmode(0);
		}

		// Sync to the top of the frame, above the display window, and stay ahead of the beam.
		// The playfield is single-buffered, so every bob blit from here on is racing the raster
		// down the screen -- that race is what the M2 gate is judging.
		WaitLine(0x10);
		const short fStart = frameCounter;   // paired with fEnd below, to unwrap the line measure

		// 6a. Hand last frame's rects to the draw phase, which pays them off one at a time as it
		// draws. Nothing is erased here: on a single-buffered playfield erasing everything up front
		// is what makes the whole cast strobe.
		bobFrameBegin();

		// 6b. Input
		pollKeyboard();

		UWORD joy = custom->joy1dat;
		PlayerInput in;
		in.right = ((joy & 0x0002) != 0)                  || keyRightHeld();
		in.left  = ((joy & 0x0200) != 0)                  || keyLeftHeld();
		in.down  = ((((joy >> 1) ^ joy) & 0x0001) != 0)   || keyDownHeld();
		in.up    = ((((joy >> 1) ^ joy) & 0x0100) != 0)   || keyUpHeld();
		in.fire  = !((*(volatile UBYTE*)0xbfe001) & 0x80) || keyFireHeld();

		const bool stressKey = isKeyDown(KEY_T);
		if (stressKey && !stressKeyPrev) entitiesToggleStress();
		stressKeyPrev = stressKey;

		// 6c. Move the world, then let the player touch what they are standing on. A cleared level
		// freezes where it stands -- enemies and bullets included -- until the next one is built.
		// Anything the level changes on the map is blitted into the playfield here, before the
		// draw phase, so the bobs go down on top of it.
		if (!levelCleared()) {
			entitiesUpdate(&in, mapAttrs, frameCounter);
			enemiesUpdate(mapAttrs, camX, camY, playerX(), playerY(), playerAlive(), frameCounter);
			levelTouch(playerX() + PLAYER_BOX_X, playerY() + PLAYER_BOX_Y,
			           PLAYER_BOX_W, PLAYER_BOX_H, playerAlive());
		}
		levelTick();
		cameraFollow(&camX, &camY);
		ctx.camX = camX;
		ctx.camY = camY;

		// 6d2. Hand the live bullets to the sprite multiplexer. Whatever it places costs the
		// blitter nothing; what it cannot place falls through to a bob below.
		const int nBullets = entitiesBullets(bulletEnts);
		spriteBullets = spritesBuild(spriteChains, spriteSheet, bulletEnts, nBullets,
		                             sprChains, bulletPlaced, camX, camY);

		// 6e. Restore and draw, interleaved. Each bob puts one of last frame's rects back before
		// drawing itself, so a bob is missing from the screen only for its own redraw.
		const int drawStart = (int)((*(volatile ULONG*)0xdff004 >> 8) & 511);
		if (drawStart > peakDraw) peakDraw = drawStart;
		liveBobs  = enemiesDraw(&ctx, enemySheet);
		liveBobs += entitiesDraw(&ctx, playerSheet, bulletSheet, bulletPlaced, frameCounter);
		bobFrameEnd(&ctx);

		// 6f. Blit whatever tile columns and rows the camera just uncovered.
		//
		// This runs *after* the bobs, not before them. It is ~56 raster lines of blitting and it
		// used to sit between the top of the frame and the first bob, which is time the raster
		// spends painting a screen the bobs are not in yet. The column it fills is the one the
		// camera has just uncovered, which the window's margin keeps off screen, so filling it
		// after the bobs costs nothing visible -- and a bob that did overlap it would be off the
		// edge of the display anyway.
		const int curTileX = camX / TILE_SIZE;
		const int curTileY = camY / TILE_SIZE;
		if (curTileX != lastTileX || curTileY != lastTileY) {
			updateTileSeams(lastTileX, lastTileY, curTileX, curTileY, mapData, tileSheet, playfieldBuffer);
			lastTileX = curTileX;
			lastTileY = curTileY;
		}

		// 6g. Hand the new camera position to the copper
		copperIdx ^= 1;
		buildCopperList(copperLists[copperIdx], camX, camY, playfieldBuffer, hudBuffer, sprChains);
		custom->cop1lc = (ULONG)copperLists[copperIdx];

		// 6h. The HUD's game fields. Redrawn only on the frame a value changes, and inside the
		// measured part of the frame so what a redraw costs shows up in LINE.
		hudUpdate(hudBuffer, playerHealth(), PLAYER_STAMINA, levelBrass(),
		          levelNodesOn(), levelNodesTotal(), levelNumber(), levelMessage());

		// How far down the frame all of that got, blitter included. Past 312 is a dropped frame.
		// Sampled every frame and held at the worst of the last 16, because a peak that only
		// happens on a tile crossing is exactly the one worth seeing, and a number that changed
		// every frame could not be read anyway.
		WaitBlt();
		// vposr wraps at 313, so a frame that overruns the VBL reads back as a *small* line number
		// and looks fast -- 24 bobs measured 062 before this, when the truth was 1316. Count the
		// VBLs the frame crossed and unwrap, so the number keeps meaning what it says it means.
		const short fEnd = frameCounter;
		int rasterLine = (int)((*(volatile ULONG*)0xdff004 >> 8) & 511);
		rasterLine += 313 * (int)(short)(fEnd - fStart);
		if (rasterLine > peakLine) peakLine = rasterLine;
		if (liveBobs > peakBobs)  peakBobs = liveBobs;
		if ((++hudTick & 15) == 0) {
			hudSetProfile(hudBuffer, peakBobs, peakLine, peakDraw);
			peakLine = 0;
			peakBobs = 0;
			peakDraw = 0;
		}
	}

	// 7. Cleanup and exit cleanly
#ifdef MUSIC
	p61End();
#endif

	FreeMem(playfieldBuffer, PLAYFIELD_BYTES);
	FreeMem(tileSheet, TILESHEET_BYTES);
	FreeMem(hudBuffer, HUD_BYTES);
	FreeMem(playerSheet, CLASS_BOB_BYTES);
	FreeMem(bulletSheet, BULLET_SHEET_BYTES);
	FreeMem(spriteSheet, SPR_SHEET_BYTES);
	FreeMem(spriteChains, SPR_BUFFER_BYTES);
	FreeMem(copperLists[0], 1024);
	FreeMem(copperLists[1], 1024);
	FreeMem(mapData, MAP_BYTES);
	FreeMem(mapAttrs, MAP_BYTES);
	FreeMem(enemySheet, ENEMY_SHEET_BYTES);
	FreeMem(enemySpawns, MAX_SPAWNS * 3);

	FreeSystem();

	CloseLibrary((struct Library*)DOSBase);
	CloseLibrary((struct Library*)GfxBase);

	return 0;
}
