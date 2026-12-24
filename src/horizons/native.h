// What the game itself draws of its terrain in this frame, and how far that reaches.
#pragma once
#include "horizons/terrain.h"

void native_begin(void); // a new frame
void native_reset(void); // another world
void native_add(const int chunk[3], int kind, const float corner[3]); // HV_MESH_*; its corner seen from the camera
int native_bit(int x, int y, int z); // place of a chunk in the mask, which repeats every 64
int native_has(int x, int y, int z, const float eye[3]);
int native_has_models(int x, int y, int z); // such as leaves; the game leaves them out far away
void native_bare(float distance); // from here on the game draws trees without their leaves; 0: nowhere
void native_upload(void);
// Whether something that was drawn at the last note is not any more, so that distant terrain has to take its place.
void native_note(void);
int native_lost(void);

// The game's terrain turns into the distant one before it ends, so that nobody sees it end.
void native_update_edge(float nearRadius);
const float *native_edge(void); // for each direction, HZ_SECTORS
int native_inside(float distance); // before the turn, in every direction
