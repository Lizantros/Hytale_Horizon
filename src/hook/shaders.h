// The few shaders of the game that distant terrain has to change.
#pragma once

enum { SHADER_OTHER, SHADER_TERRAIN, SHADER_LIGHTING, SHADER_SKY, SHADER_CLOUDS, SHADER_QUAD, SHADER_INTERFACE, SHADER_FLUID,
       SHADER_LIGHTS }; // the last is the pass that adds the lights of objects, only read
int shader_kind(const char *source, int vertex);
int shader_mesh(const char *source);                 // HV_MESH_* of a terrain vertex shader, or -1
char *shader_patch(const char *source, int kind, const char *extra); // NULL when nothing fits
char *shader_seams(const char *source);              // reads the blocks' textures without anisotropic filtering, or NULL
