// Which of the lights the game draws stand still. Those of objects are not part of its terrain: they come
// as a list for each frame, with torches in hands, creatures and flying things among them. Only what stays
// where it is may shine on the land that Horizons keeps. No OpenGL.
#pragma once
#include "horizons/horizons.h"

enum { LAMPS = 64 }; // that are kept in mind; those far away make room for new ones
// All lights of a frame, with the eye and the direction it looks in, a few times each second.
void lamps_see(const HzLamp *seen, int count, const float eye[3], const float way[3], double now);
int lamps_steady(HzLamp out[LAMPS]); // how many, brought up to date by the above
void lamps_forget(void);              // another world
