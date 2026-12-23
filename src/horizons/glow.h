// The light of lava on the land around it, for terrain that was recorded before Horizon kept any light. It
// spreads as in the game: one step weaker with each block of air, and not through walls. What the game
// itself draws of a place later replaces it. Plain C, for the worker.
#pragma once
#include "horizons/voxels.h"

enum { HG_REACH = 14 }; // blocks from lava to where its light ends

// The chunk near[13] lit by the lava in it and the 26 around it (x + 3y + 9z), any of them NULL. Returns 0
// without a change: no lava close enough, all lit already, or no memory.
int hg_light(HvNode *out, const HvNode *const near[27]);
