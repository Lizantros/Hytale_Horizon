// The game's shader programs: which of them draw terrain, light it or draw the interface, and the
// uniforms they were last given. Changes the shaders that distant terrain needs changed.
#pragma once
#include "hook/gl.h"

enum { HORIZON_UNIT = 32, SHADE_UNIT = 40, FOG_UNIT = 41 }; // texture units of distant terrain; the game and gl41.c use others

typedef struct {
    int kind, mesh; // SHADER_*, HV_MESH_* or -1
    int model, texture, depth, horizon, valid, fog, fogAt, looks, shade, shadeAt, cascades, tint, diving; // uniform locations
    int lights; // the list of lights that belong to objects, see lights.c
    int textureUnit, depthUnit, lightUnit, fogFrame, block, lightBlock;
    float matrix[16];
    int moved; // matrix holds something
} Program;

Program *programs_current(void); // the one in use, NULL for those that do not matter here
GLuint programs_current_id(void);
int programs_cascades(void); // of the game's shadows, 0 while that is not known
Proc programs_hook(const char *name, Proc found);
