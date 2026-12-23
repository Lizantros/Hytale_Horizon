// Loads the optional part for frame generation and Reflex, decides when frame generation and it runs, and feeds it the frames of the
// game.
#pragma once

int generator_wanted(void);  // by the settings
int generator_reflex(void);  // Reflex can be chosen
int generator_most(void);    // pictures between two frames at most, -1 before it is known, 0 for none
int generator_shown(void);   // pictures on the screen for each frame of the game
const char *generator_status(void);

void generator_swap_interval(int interval); // what the game asked for
void generator_window(void *target, int width, int height, double now); // once a frame, when it is finished
void generator_render_begins(void);
void generator_scene(int width, int height, int depthUnit, unsigned horizon); // the 3D scene is lit
void generator_before_interface(void); // keeps the picture without it
void generator_scene_ends(void);       // the same, in case no interface was drawn
// Shows the finished frame. 0: the game has to do it. `scene`: this frame has one; `allowed` 0 stops.
int generator_present(int scene, int allowed);
