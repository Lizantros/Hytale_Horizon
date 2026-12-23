// Shadows that hills and mountains cast on distant land. For each place it keeps the height up to which
// something towards the sun leaves it in the dark, made on the processor from the coarse nodes, a little
// with each picture. So a pixel only has to compare its height with one number.
#pragma once
#include "horizons/horizons.h"

// With the scene of the picture. `on`: the player wants them; without, nothing is done.
void shade_update(const float *scene, int on);
void shade_forget(void); // what there is belongs to another world
