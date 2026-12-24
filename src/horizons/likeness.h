// How like land made ahead (ahead.h) is to the same land once the game has drawn it. Block textures and tints are
// read in two ways, by the add-on and from the graphics card, and the log tells where they disagree.
#pragma once
#include "horizons/voxels.h"

// Whether the add-on made this (addon/src/horizon/ahead/Surface.java) and the game never drew it.
int hk_made_ahead(const HvNode *data);
// Whether its water has no color yet, as the first version of the add-on left it: gray, where the place should tint it.
int hk_gray_water(const HvNode *data);
// Keeps only what comes from that kind of mesh. Returns how many surfaces are left.
int hk_only(HvNode *data, int mesh);
// Before the surfaces from one kind of mesh, `mesh`, are replaced by what the game has drawn.
void hk_note(const HvNode *ahead, const HvNode *drawn, int mesh);
// Writes what was found since the last time to the log, once there is enough of it.
void hk_tell(void (*log)(const char *format, ...));
