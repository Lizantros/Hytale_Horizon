// The surfels of nodes in one large buffer on the GPU.
#pragma once
#include "horizons/terrain.h"

enum { POOL = 20 << 20, GRAIN = 64 }; // surfels in all; in the smallest part

void pool_setup(int size);
void pool_reclaim(void);      // parts of nodes that are gone
void pool_begin(void);        // a new picture: some nodes may be uploaded again
int pool_resident(HwNode *n); // whether the node can be drawn; asks for it otherwise
int pool_busy(void);          // whether nodes were uploaded for the last picture: there may be more
void pool_health(HzHealth *health); // how full it is
void pool_evict(void);        // what has not been used for long, sooner when there was no room
