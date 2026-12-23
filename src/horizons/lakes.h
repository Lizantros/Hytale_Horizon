// Fills lakes and rivers whose water was never recorded, from the water beside them.
#pragma once
#include "horizons/voxels.h"

enum { HL_MARGIN = 8, HL_UP = 10 }; // nodes around the area that are looked at as well; nodes in height

// `node` returns a node of the finest level, or NULL. `put` receives the water that one lacks.
// The area begins at node (x, z) and is `side` nodes wide.
void hl_fill(int x, int z, int side, const HvNode *(*node)(int x, int y, int z),
             void (*put)(int x, int y, int z, const HvSurfel *water, int count));
