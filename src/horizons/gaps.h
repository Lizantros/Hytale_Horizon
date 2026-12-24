// Ground for places that were never recorded, though all the land around them was: the floor of a valley
// that nothing showed, or chunks missed in fast flight. It is a guess, smooth from one side to the other,
// until the game shows the real one. Without it one sees through the land, into the sky below.
// The same for the bottom of lakes that were only seen from above, and for the cliffs down to it.
#pragma once
#include "horizons/voxels.h"

enum { HM_MARGIN = 8 }; // nodes around the area that are looked at as well

// `node` returns a node of the finest level, or NULL. `put` receives all the guessed ground of one.
// The area begins at node (x, z) and is `side` nodes wide.
void hm_fill(int x, int z, int side, const HvNode *(*node)(int x, int y, int z),
             void (*put)(int x, int y, int z, const HvSurfel *ground, int count));
