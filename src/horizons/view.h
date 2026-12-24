// Chooses the nodes to draw for a camera, finer ones nearby.
#pragma once
#include "horizons/terrain.h"

enum { MAX_DRAWS = 8192, MAX_COMMANDS = MAX_DRAWS * 4, WINDOW = 512 }; // nodes; chunks, twice the longest distance
enum { COMMAND_QUADS = 16000 }; // surfels that one command draws at most: indices of 16 bits reach their corners

typedef struct {
    const float *vp;
    float eye[3];
    int x, z; // origin of the window the shaders work in, in blocks
    int nativeRadius, farRadius, base, all; // base: where blocks give way to groups of eight; all: also what the game draws
    unsigned choice; // number of this one
    float turn;      // how far levels of detail have turned into each other since the one before
    int nodes, commands;
    int kept; // pictures in a row for which it was not chosen anew
    int32_t node[MAX_DRAWS][4]; // see voxel.vert
    GLuint command[MAX_COMMANDS][5]; // of glMultiDrawElementsIndirect: those of near nodes first
    int near;                        // how many of them are
    int boxes;                       // around each of the other nodes, see cull.h
    struct {
        float low[3];
        int first; // command
        float high[3];
        int count;
    } box[MAX_DRAWS];
} View;

extern View view; // the last one chosen

// When the worker holds the nodes, the last view serves again.
void view_choose(const float *scene, int height, int nativeRadius, int farRadius, const HzLooks *looks, int all);
