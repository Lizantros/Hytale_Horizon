// Reads the list of lights that the game gives its lighting, those that belong to objects and creatures,
// and tells Horizons of the ones that stand still (lamps.h).
#pragma once
#include "hook/programs.h"

void lights_drawn(const Program *program); // the pass that adds them is about to be drawn
void lights_scene(const float *scene);     // the camera of this frame, once it is certain
