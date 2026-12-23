// Draws the chosen view of distant terrain into a picture of its own, hz.color.
#pragma once
#include "horizons/terrain.h"

// A negative depthUnit draws all of it, not only what fills the sky of the scene.
void renderer_draw(const float *scene, int depthUnit);
int renderer_setup(void);
