// How much room the terrain takes on the disk.
#pragma once
#include "horizons/horizons.h"

// `here` is the folder of the open world, or NULL; the others are the folders in `all`, and `visit` is that of
// the terrain that is not kept. Never waits: a thread counts, and the last result stands until it is done.
HzDisk disk_use(const char *here, const char *all, const char *visit);
void disk_changed(void); // what was counted is no longer true
