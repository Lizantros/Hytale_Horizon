// Copies the meshes the game draws from its buffers on the GPU, and hands them to the worker. The
// meshes come through hz_mesh.
#pragma once
#include "horizons/terrain.h"

int recorder_setup(void);
void recorder_idle(int frame); // a frame in which the game draws no terrain
void recorder_reset(void);     // another world: what is being copied belongs to the last one
