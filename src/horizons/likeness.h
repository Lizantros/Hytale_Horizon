// How like land made ahead (ahead.h) is to the same land once the game has drawn it. Block textures and tints are
// read in two ways, by the add-on and from the graphics card, and the log tells where they disagree.
#pragma once
#include "horizons/voxels.h"

// Whether the add-on made this (addon/src/horizon/ahead/Surface.java) and the game never drew it.
int hk_made_ahead(const HvNode *data);
// Before the surfaces from one kind of mesh, `mesh`, are replaced by what the game has drawn.
void hk_note(const HvNode *ahead, const HvNode *drawn, int mesh);
// Writes what was found since the last time to the log, once there is enough of it.
void hk_tell(void (*log)(const char *format, ...));
