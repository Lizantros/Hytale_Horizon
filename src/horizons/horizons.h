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
// What the player chose about how it looks. All zero but the detail is the least there is, and costs nothing.
typedef struct {
    int detail; // how far each level of detail reaches, 100 for the usual
    int smooth; // levels of detail melt into each other
    int shadows; // of hills and forests, see hz_shade
} HzLooks;
void hz_looks(const HzLooks *looks);
void hz_water(const float tint[3]); // what the game now gives to water without a color of its own
// Where the sun does not get, near and far. Each map has 1,024 rows of 1,024 floats, one for each 2 or 8 blocks
// from x and z on: the height up to which it is dark there. Rows are of x, or of z when `turned`. All maps lie
// in the buffer `texture`, one after the other.
enum { HZ_NEAR, HZ_FAR, HZ_MAPS };
typedef struct {
    unsigned texture;
    float strength; // 0: there is none
    struct {
        float x, z;
        int turned, place; // which one of the buffer it is; -1 while there is none
    } map[HZ_MAPS];
} HzShade;
HzShade hz_shade(void); // for the last picture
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
    int culled;                   // and for how many the parts behind others were left out, see cull.h
    int chosen;                   // for how many of them the nodes were chosen anew
    double spent, spentMost;      // seconds of the game's thread, in all and in the worst frame
    double card, cardMost; // milliseconds of the graphics card, in all and for the worst picture
    int timed;             // pictures of which that is known
    int known; // chunks of land around the player
    int used, room, crowded; // MB of terrain on the graphics card, and pictures for which there was no room
    int files, written;      // saved, in MB
    double worked;           // seconds of the processor for the worker, in `passed`
    double passed;
    int meshes, alike;       // that the worker got, and how many of them were as before
    double fileMost;         // seconds for the slowest one; the game does not wait for it
} HzHealth;
HzHealth hz_health(void);
float hz_cost(void); // milliseconds of the graphics card for each picture, negative when it is not known
// Room on the disk in bytes, negative while it is not known. Counts in the background as long as it is asked for.
typedef struct {
    long long here, all; // of the open world; of all worlds
} HzDisk;
HzDisk hz_disk(void);
// Land made ahead of the player out of the seed, in lasting solo worlds alone, see ahead.h.
void hz_ahead(int chunks); // so far around the player, 0 for none; in every frame
typedef struct {
    int here;    // possible in the open world
    int answers; // the add-on in the world is at work
    float part;  // that is done, from 0 to 1
} HzAhead;
HzAhead hz_ahead_state(void);
unsigned hz_visit(void); // tells one stay in a world from the next; 0 while no world is open
int hz_clear(void);      // deletes the terrain of the open world, which then starts anew; 0 when none is open
double hz_spent(void); // seconds of the game's thread for terrain since the start
// A light that is not part of the terrain and stands still, at a place in the world. Each color reaches as
// many blocks as it is strong, times 10. The list holds for the open world, until the next one.
typedef struct {
    float at[3], light[3];
} HzLamp;
void hz_lamps(const HzLamp *lamps, int count);
void hz_leave(void); // the game ends: waits until the terrain is saved
