// The few shaders of the game that distant terrain has to change.
#pragma once

enum { SHADER_OTHER, SHADER_TERRAIN, SHADER_LIGHTING, SHADER_SKY, SHADER_CLOUDS, SHADER_QUAD, SHADER_INTERFACE, SHADER_FLUID,
       SHADER_LIGHTS, SHADER_GUEST }; // LIGHTS is the pass that adds the lights of objects, only read
#define HORIZON_INTERFACE 1 // the newest that files/horizons/interface.glsl offers
int shader_kind(const char *source, int vertex);
int shader_mesh(const char *source);                 // HV_MESH_* of a terrain vertex shader, or -1
char *shader_patch(const char *source, int kind, const char *extra); // NULL when nothing fits
int shader_simplify(char *patched);                   // for one that does not compile: 1 when there is another way
int shader_cascades(const char *source);              // how many the game's shadows have, when this one draws them, or 0
char *shader_seams(const char *source);              // reads the blocks' textures without anisotropic filtering, or NULL
// Shaders of other mods ask for the interface with a line "#pragma horizon 1".
int shader_asks(const char *source); // for which one, 0 when it does not
char *shader_guest(const char *source, int vertex, const char *extra); // with the interface in place of that line
