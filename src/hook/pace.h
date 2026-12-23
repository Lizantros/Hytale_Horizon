// Lowers the detail of distant terrain while the game is slower than the player wants, and gives it
// back when there is time for it.
#pragma once

// Once for each frame. `target`: frames per second, 0 to leave the detail alone; `most`: the detail that
// the player chose, never exceeded; `cost`: milliseconds that distant terrain takes of the graphics card
// for each frame, negative when not known. Returns the detail to use.
int pace_detail(int target, int most, float cost, double now);
