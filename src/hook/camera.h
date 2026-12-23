// The game's camera, from its uniform block of scene data. Copies are kept of what the game writes
// there: reading it back would wait for the GPU.
#pragma once
#include "hook/programs.h"

enum { SCENE = 208 }; // floats of uboSceneDataBlock that are kept

// Takes the scene the program draws with. The first draw of a frame can still have the last frame's
// buffer; by the lighting it is the one the terrain was drawn with, so that pass asks `again`.
int camera_read(const Program *program, int again); // 1: the scene is that of this frame
const float *camera_scene(void);
const float *camera_previous(void);
int camera_cut(void); // the view jumped: nothing to generate pictures between
Proc camera_hook(const char *name, Proc found);
