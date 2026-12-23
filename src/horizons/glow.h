// Light that the game does not record in its terrain, or that Horizon did not keep.
//
// That of lava on the land around it, for terrain from before there was any light in it. It
// spreads as in the game: one step weaker with each block of air, and not through walls. What the game
// itself draws of a place later replaces it. Plain C, for the worker.
#pragma once
#include "horizons/horizons.h"
#include "horizons/voxels.h"

enum { HG_REACH = 14 }; // blocks from lava to where its light ends

// The chunk near[13] lit by the lava in it and the 26 around it (x + 3y + 9z), any of them NULL. Returns 0
// without a change: no lava close enough, all lit already, or no memory.
int hg_light(HvNode *out, const HvNode *const near[27]);

// The light of objects on the chunk at x, y, z, as far as the game lets it reach: through walls, as there.
// Returns how many of the surfels changed.
int hg_lamps(HvNode *node, int x, int y, int z, const HzLamp *lamps, int count);
float hg_reach(const HzLamp *lamp); // in blocks
