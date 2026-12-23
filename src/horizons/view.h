// Chooses the nodes to draw for a camera, finer ones nearby.
#pragma once
#include "horizons/terrain.h"

enum { MAX_DRAWS = 8192, WINDOW = 256 }; // nodes; chunks

typedef struct {
    const float *vp;
    float eye[3];
    int x, z; // origin of the window the shaders work in, in blocks
    int nativeRadius, farRadius, base, all; // base: where blocks give way to groups of eight; all: also what the game draws
    int nodes, commands;
    int kept; // pictures in a row for which it was not chosen anew
    int32_t node[MAX_DRAWS][4];
    GLuint command[MAX_DRAWS * 4][4];
} View;

extern View view; // the last one chosen

// When the worker holds the nodes, the last view serves again.
void view_choose(const float *scene, int height, int nativeRadius, int farRadius, int detail, int all);
