// What the parts of distant terrain on the render thread share. Each part keeps the rest to itself.
#pragma once
#include "gl/gl41.h"
#include "horizons/gpu.h"
#include "horizons/world.h"

enum { MASK = 64, MASK_HIGH = 32 }; // chunks around the camera, and upwards; see native.h
#define FADE 0.7f // of the way to the end of the game's terrain, where it begins to turn into the distant one

// Buffers that shaders read.
enum { SURFELS, NATIVE, NONE, NODES, COMMANDS, CORNERS, BUFFERS };

extern struct HzShared {
    int available;     // 1 ready, -1 not on this computer
    int mode;          // of hz_select
    int away;          // between two worlds
    int started;       // the world is open
    int closing;       // the one before is still being saved, nothing is recorded or drawn
    int frame;         // of the last mesh, or the last picture without any
    int rendered;      // frame of the last picture
    int plain;         // OpenGL 4.1 alone, through gl41.c
    int oldGLSL;
    GLuint buffer[BUFFERS], vao;
    GLuint color; // the picture: see horizons/voxel.frag
    int width, height;
    double spent;  // in this frame, by the game's thread, in seconds
    HzHealth health;
    int eager;     // for tests: nothing waits for long
    int hidden;    // parts behind others: 0 as it is faster, 1 always left out, -1 always drawn. For tests
    void (*log)(const char *, ...);
    char *(*read)(const char *, size_t *);
} hz;
