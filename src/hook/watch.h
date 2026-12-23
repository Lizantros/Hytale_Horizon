// Finds out what a player means by a flicker: whether a picture was already black when it was handed
// over, or was lost on its way to the screen. Everything goes to the log.
// `check = 0` turns it off. 1 only times the swaps, as asking OpenGL in every frame can make the game
// wait for its driver. 2 looks at every picture, which costs frames.
#pragma once

void watch_game(int width, int height);  // the frame as the game leaves it
void watch_final(int width, int height); // and with the menu over it
void watch_state_before(void);           // around what the mod does at a swap
void watch_state_after(void);
void watch_swapped(void *window, int ok, double began, double handed, double done, int scene, int terrain, int menu);
void watch_asked(int attribute, int value); // what the game wants of its window
void watch_texture(int unit);            // of the blocks, before they are drawn
void watch_report(void);                 // every few seconds
