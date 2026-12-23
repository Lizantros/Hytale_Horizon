// The game's block textures, copied a page at a time for the worker, which takes the colors from them.
#pragma once
#include "horizons/terrain.h"

int atlas_read(GLuint texture); // once a frame. 1: they changed, everything has to be recorded anew
int atlas_ready(void);
void atlas_hurry(void);  // look again soon: a mesh had blocks without textures
void atlas_forget(void); // the game fills the same texture with the blocks of the next world or server
