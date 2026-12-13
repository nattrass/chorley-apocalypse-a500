#include "map.h"

void generateMap(UBYTE* map) {
	// Base layer: Cobblestone pavement across entire map
	for (int y = 0; y < MAP_H; y++) {
		for (int x = 0; x < MAP_W; x++) {
			map[y * MAP_W + x] = ((x + y) & 1) ? 0 : 1;
		}
	}

	// 1. Outer boundary walls (solid perimeter)
	for (int i = 0; i < MAP_W; i++) {
		map[0 * MAP_W + i] = 4; // Top wall
		map[1 * MAP_W + i] = 2;
		map[(MAP_H - 2) * MAP_W + i] = 2;
		map[(MAP_H - 1) * MAP_W + i] = 4; // Bottom wall
	}
	for (int i = 0; i < MAP_H; i++) {
		map[i * MAP_W + 0] = 4; // Left wall
		map[i * MAP_W + 1] = 2;
		map[i * MAP_W + (MAP_W - 2)] = 2;
		map[i * MAP_W + (MAP_W - 1)] = 4; // Right wall
	}

	// 2. Zone 1: Flat Iron Market Square (Rows 4..38, Cols 4..50)
	// Stalls arranged in market rows
	for (int row = 8; row <= 34; row += 6) {
		for (int col = 8; col <= 46; col += 6) {
			// 2x2 Market stall cluster
			map[row * MAP_W + col] = 8;
			map[row * MAP_W + (col + 1)] = 9;
			map[(row + 1) * MAP_W + col] = 8;
			map[(row + 1) * MAP_W + (col + 1)] = 9;

			// Hazard markings around stalls
			map[(row - 1) * MAP_W + col] = 14;
			map[(row + 2) * MAP_W + col] = 14;
		}
	}
	// St Laurence parish archway & stone monument in plaza
	map[6 * MAP_W + 26] = 26; map[6 * MAP_W + 27] = 27;
	map[7 * MAP_W + 26] = 4;  map[7 * MAP_W + 27] = 4;
	map[8 * MAP_W + 26] = 5;  map[8 * MAP_W + 27] = 5;
	// Nodes, gates, the exit and pickups are not terrain: levelStart() places them over this.

	// 3. Zone 2: Leeds & Liverpool Canal (Rows 42..54 across width)
	//
	// The canal is the level's first barrier. Its margins are shallow -- a hazard you can step into
	// -- and the channel down the middle is deep, which stops a walker and lets a bullet through.
	// So the only way across on foot is a bridge, and every bridge has a gate.
	for (int y = 42; y <= 54; y++) {
		for (int x = 2; x < MAP_W - 2; x++) {
			if (y == 42 || y == 54) {
				map[y * MAP_W + x] = 5; // Stone canal wall / towpath edge
			} else if (y == 43 || y == 53) {
				map[y * MAP_W + x] = 12; // Towpath grass
			} else if (y == 44 || y == 52) {
				map[y * MAP_W + x] = 10; // Shallow margin
			} else {
				map[y * MAP_W + x] = TILE_DEEP_WATER; // The channel
			}
		}
	}

	// Canal Bridges at Cols 18..24, Cols 56..62, Cols 94..100
	const int bridgeCols[3] = { 20, 58, 96 };
	for (int b = 0; b < 3; b++) {
		int bc = bridgeCols[b];
		for (int y = 42; y <= 54; y++) {
			for (int x = bc - 2; x <= bc + 2; x++) {
				if (x == bc - 2 || x == bc + 2) {
					// 15, not 14: the parapet is the only thing between the deck and the canal,
					// so it has to be solid. 14 is ground paint and you walk straight over it.
					map[y * MAP_W + x] = 15; // Bridge parapet
				} else {
					map[y * MAP_W + x] = 6; // Metal bridge decking
				}
			}
		}
	}

	// 4. Zone 3: Botany Bay Mill & Boiler Complex (Rows 58..92, Cols 4..68)
	// Outer Mill Walls
	for (int x = 6; x <= 66; x++) {
		map[58 * MAP_W + x] = (x % 5 == 0) ? 3 : 2; // North mill wall
		map[92 * MAP_W + x] = 2;                     // South mill wall
	}
	for (int y = 58; y <= 92; y++) {
		map[y * MAP_W + 6] = 2;                      // West mill wall
		map[y * MAP_W + 66] = (y % 6 == 0) ? 3 : 2; // East mill wall
	}

	// Mill Interior: Metal plate flooring
	for (int y = 59; y < 92; y++) {
		for (int x = 7; x < 66; x++) {
			map[y * MAP_W + x] = ((x + y) & 2) ? 6 : 7;
		}
	}

	// Boiler house & machinery rooms inside mill
	for (int x = 12; x <= 28; x += 4) {
		for (int y = 64; y <= 76; y += 4) {
			map[y * MAP_W + x] = 21; // Riveted boiler
			map[y * MAP_W + (x + 1)] = 16; // Brass engine
			map[(y + 1) * MAP_W + x] = 17; // Cogs
			map[(y + 1) * MAP_W + (x + 1)] = 22; // Steam vent
		}
	}

	// Steam Pipe Network running through mill
	for (int x = 8; x <= 64; x++) {
		map[80 * MAP_W + x] = 18; // Horizontal pipe
	}
	for (int y = 60; y <= 90; y++) {
		map[y * MAP_W + 36] = 19; // Vertical pipe
	}
	map[80 * MAP_W + 36] = 20; // Pipe junction

	// Mill doors and entrances
	map[58 * MAP_W + 20] = 6; map[58 * MAP_W + 21] = 6; // North entrance
	map[92 * MAP_W + 36] = 6; map[92 * MAP_W + 37] = 6; // South exit

	// 5. Zone 4: Vertical Railway Corridor (Cols 76..86, Rows 4..124)
	// The railway bridge over the canal is down, so the line stops at the water on both sides
	// rather than being a fourth, ungated crossing.
	for (int y = 4; y < 124; y++) {
		if (y >= 42 && y <= 54) continue;
		for (int x = 76; x <= 86; x++) {
			map[y * MAP_W + x] = 23; // Ballast gravel
		}
		map[y * MAP_W + 79] = 25; // Track 1
		map[y * MAP_W + 83] = 25; // Track 2
	}

	// The second barrier: a wall right across the map between the mill and the moor, railway
	// included. Its openings are gates, placed by the level.
	for (int x = 2; x < MAP_W - 2; x++) {
		map[94 * MAP_W + x] = 2;
	}

	// 6. Zone 5: Moor & Winter Hill Approach (Rows 95..124, Cols 4..124)
	for (int y = 95; y < 124; y++) {
		for (int x = 4; x < 124; x++) {
			if (x >= 76 && x <= 86) continue; // Keep railway clear

			int noise = (x * 19 + y * 37) & 7;
			if (noise < 3) {
				map[y * MAP_W + x] = 12; // Towpath turf / heather
			} else if (noise < 6) {
				map[y * MAP_W + x] = 13; // Dark bog mud
			} else {
				// Shallow, not the deep tile: this noise lines its values up along diagonals,
				// and as walls they would cut the moor into strips nobody could cross.
				map[y * MAP_W + x] = 10; // Standing bog water pool
			}
		}
	}

	// Winter Hill Transmitter Mast Base & Broadcast Signal Grid (Rows 105..118, Cols 95..118)
	for (int y = 105; y <= 118; y++) {
		for (int x = 95; x <= 118; x++) {
			map[y * MAP_W + x] = ((x + y) & 1) ? 28 : 29; // Glowing broadcast circuit floor
		}
	}
	// Mast Pillars
	map[105 * MAP_W + 95] = 4;
	map[105 * MAP_W + 118] = 4;
	map[118 * MAP_W + 95] = 4;
	map[118 * MAP_W + 118] = 4;
}

// --- collision layer --------------------------------------------------------------------------

// What each tile index *is*, in collision terms. Indexed by tile number; the comments are the
// tile names from tiles.cpp and the two have to stay in step.
//
// Two judgement calls worth knowing about:
//
//   - The market stalls (8, 9) are solid. They are waist-high clutter in the art, but a top-down
//     game reads anything you cannot walk through as a wall, and stalls you can walk through stop
//     the market square being a space at all.
//   - Hazard stripes (14) are paint, not a barrier: they mark the ground around the stalls. The
//     canal bridge parapets needed something you actually cannot cross, so those use 15, which is
//     solid as well as hazardous.
static const UBYTE tileAttrs[TILE_COUNT_USED] = {
	0,                            //  0 Cobblestone 1
	0,                            //  1 Cobblestone 2
	ATTR_SOLID,                   //  2 Red Brick Wall
	ATTR_SOLID,                   //  3 Dark Brick with Vent
	ATTR_SOLID,                   //  4 Stone Pillar / Ashlar Wall
	0,                            //  5 Stone Flagstones
	0,                            //  6 Diamond Metal Plate
	0,                            //  7 Metal Floor Grate
	ATTR_SOLID,                   //  8 Market Stall Wood Planking
	ATTR_SOLID,                   //  9 Dark Weathered Wood
	ATTR_WATER | ATTR_HAZARD,     // 10 Canal Water 1
	ATTR_WATER | ATTR_HAZARD | ATTR_LOW, // 11 Deep Canal Water -- cannot be waded, can be shot over
	0,                            // 12 Towpath Grass
	0,                            // 13 Moor Mud / Bog
	ATTR_HAZARD,                  // 14 Hazard Stripes -- paint on the ground
	ATTR_SOLID | ATTR_HAZARD,     // 15 Warning Border -- the canal bridge parapet
	ATTR_SOLID,                   // 16 Polished Brass Panel
	ATTR_SOLID | ATTR_HAZARD,     // 17 Cogs / Clockwork Gears
	ATTR_SOLID,                   // 18 Horizontal Steam Pipe
	ATTR_SOLID,                   // 19 Vertical Steam Pipe
	ATTR_SOLID,                   // 20 Pipe Cross Junction
	ATTR_SOLID,                   // 21 Riveted Boiler Iron
	ATTR_HAZARD,                  // 22 Steam Vent Grate -- walkable, and it will hurt
	0,                            // 23 Railway Ballast
	0,                            // 24 Horizontal Railway Track
	0,                            // 25 Vertical Railway Track
	ATTR_SOLID,                   // 26 Stone Arch Left
	ATTR_SOLID,                   // 27 Stone Arch Right
	0,                            // 28 Winter Hill Cyan Broadcast Circuit
	0,                            // 29 Winter Hill Magenta Broadcast Signal
	// Objects. Only a node that is off is a trigger: a node that is on has done its job, and
	// standing on it again should do nothing.
	ATTR_TRIGGER,                 // 30 Node, off
	0,                            // 31 Node, on
	ATTR_SOLID,                   // 32 Gate, shut
	0,                            // 33 Gate, open -- the slot it dropped into
	ATTR_EXIT,                    // 34 Exit, sealed -- touching it says why it will not open
	ATTR_EXIT,                    // 35 Exit, open
	ATTR_PICKUP,                  // 36 Brass
	ATTR_PICKUP,                  // 37 Chorley cake
};

UBYTE tileAttr(UBYTE t) {
	return (t < TILE_COUNT_USED) ? tileAttrs[t] : 0;
}

void generateMapAttrs(const UBYTE* map, UBYTE* attrs) {
	for (int i = 0; i < MAP_W * MAP_H; i++) attrs[i] = tileAttr(map[i]);
}
