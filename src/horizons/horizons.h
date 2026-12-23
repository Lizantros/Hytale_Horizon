#pragma once
#include <stddef.h>
#include "horizons/place.h"
// All calls run on the render thread.
#define HZ_SECTORS 32 // directions of native_edge, as in voxel.vert
typedef void (*HzProc)(void);
void hz_setup(HzProc (*get)(const char *), char *(*read)(const char *, size_t *), void (*log)(const char *, ...),
              const char *directory);
void hz_select(int mode);              // 0 off, 1 kept for this visit only, 2 a folder for each world
void hz_place(const HpPlace *place);   // where the player is; before anything of a frame is drawn
// A draw of a terrain mesh (HV_MESH_* of voxels.h) with its vertex array and program bound.
void hz_mesh(int frame, int kind, const float *scene, const float *model, unsigned atlas, int count, size_t offset);
void hz_detail(int percent); // how far each level of detail reaches, 100 for the usual
void hz_water(const float tint[3]); // what the game now gives to water without a color of its own
unsigned hz_render(int frame, const float *scene, int depthUnit, int nearRadius, int farRadius);
int hz_compare(unsigned target, int frame, const float *scene, int w, int h, int nearRadius, int farRadius);
// Where the game's fog may go, as horizonKnown in game.glsl reads it: a buffer texture with a value for each
// chunk, 1 well inside the known land and 0 where none is known, in rows of `side` that repeat.
typedef struct {
    unsigned texture;
    int side;
    float end; // the farthest that is drawn; 0 without distant terrain
} HzFog;
HzFog hz_fog(void);
// What went on since the last call, for the log.
typedef struct {
    int pictures, kept, keptMost; // kept: with the nodes chosen for an earlier one, and how often in a row
    double spent, spentMost;      // seconds of the game's thread, in all and in the worst frame
    int known; // chunks of land around the player
    int used, room, crowded; // MB of terrain on the graphics card, and pictures for which there was no room
    int files, written;      // saved, in MB
    double fileMost;         // seconds for the slowest one; the game does not wait for it
} HzHealth;
HzHealth hz_health(void);
void hz_leave(void); // the game ends: waits until the terrain is saved
