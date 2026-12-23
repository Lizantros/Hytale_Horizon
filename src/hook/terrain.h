// Lets Horizons see the terrain the game draws, and puts distant terrain into the game's lighting.
#pragma once
#include "hook/gl.h"

int terrain_lit(void);            // this frame has a scene
const char *terrain_world(void);  // name of the folder for the world, empty when in none
void terrain_detail(int percent); // from now on, 100 for the usual
int terrain_drawn(void);          // and distant terrain
int terrain_dropped(void);        // since the last call: frames that lost their distant terrain
int terrain_compare(int width, int height); // draws the compare view over the frame, when it is on
Proc terrain_hook(const char *name, Proc found);
