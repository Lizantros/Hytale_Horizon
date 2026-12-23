// Leaves for trees whose leaves were never seen. The game draws its farthest chunks without them, so
// land at the edge of a journey would keep bare trunks. How the crown of a tree lies around its wood is
// learned from the trees that were seen whole, for each color of wood; dead trees stay bare. Plain C, for
// the worker.
#pragma once
#include "horizons/voxels.h"

enum { HC_REACH = 4 }; // blocks from the wood to the farthest leaf

void hc_forget(void);
// A chunk with all its meshes. Returns how many kinds of trees are known well enough by now.
int hc_learn(const HvNode *node);
// A bit for each of the 27 chunks around and at this one (x + 3y + 9z) that leaves of its wood could reach, for
// the kinds of trees that are known, without the first `since` of them.
int hc_reaches(const HvNode *node, int since);
// The chunk near[13] with leaves, out of the wood in it and the 26 around it (x + 3y + 9z), any of them
// NULL. Returns 0 without a change: no leaves, or no memory.
int hc_grow(HvNode *out, const HvNode *const near[27]);
