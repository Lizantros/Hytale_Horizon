// Horizons: the sides of falling water and lava, for land recorded when only their tops were kept.
#pragma once
#include "horizons/voxels.h"

// Adds them to the nodes from (x, z) on, `side` by `side` of them, at the finest level. `node` returns NULL
// for what is not known. `put` gets the faces to add to a node; the neighbours of the area must be there too.
void hf_fill(int x, int z, int side, const HvNode *(*node)(int x, int y, int z),
             void (*put)(int x, int y, int z, const HvSurfel *sides, int count));
