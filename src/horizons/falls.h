// Horizons: the sides of falling water and lava.
#pragma once
#include "horizons/voxels.h"

// For land recorded when only their tops were kept: adds them to the nodes from (x, z) on, `side` by `side` of them, at the finest level. `node` returns NULL
// for what is not known. `put` gets the faces to add to a node; the neighbours of the area must be there too.
void hs_fill(int x, int z, int side, const HvNode *(*node)(int x, int y, int z),
             void (*put)(int x, int y, int z, const HvSurfel *sides, int count));

// Where the land that the game has loaded ends, the water of its last chunks ends in a wall, down to the bottom of the
// lake. The node without such walls: what looks into other water, or into a chunk that was never seen, is no fall.
// Returns 0 when it has none, and `out` stays empty.
int hs_curtains(HvNode *out, const HvNode *in, int x, int y, int z, const HvNode *(*node)(int x, int y, int z));
