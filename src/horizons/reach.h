// How far the terrain is known around the camera, which is where the fog ends: see hz_reach.
#pragma once

void reach_update(void); // for the chosen view, while the nodes are locked
void reach_soften(float *end); // HZ_SECTORS of them
void reach_reset(void);
