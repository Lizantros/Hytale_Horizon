// Where the land around the camera is known, which is where the game's fog may go: see hz_fog.
#pragma once

void reach_update(void); // for the chosen view, while the nodes are locked
void reach_reset(void);
int reach_known(void); // chunks of land around the camera
