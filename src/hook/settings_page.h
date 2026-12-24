// Finds two pages of the game on the screen, for the buttons there (menu_buttons in menu.h): its settings, and the one where
// a new solo world is made.
//
// The game draws its interface with one shader (Batcher2D), from quads in the space of the window. The page always has
// two thin lines, above and below its tabs, and two buttons at the lower right: that is what tells it from others, in
// any language. Everything on it has a fixed size in units, `scale` pixels each. From the game's Settings.ui:
//   the lines are 2 high and 46 apart; what is below them is 920 wide, in the middle of the window
//   the row of buttons ends 50 above the lower edge of the window, and is 44 high
// The page for a new world has two lines of 1319 x 2 in the middle, 579 apart, above and below the three kinds of world.
// The button to create it stands 85 below the second one, with room to the right of it (WorldCreation.ui).
// Nothing of this is read while the mouse belongs to the game, so it costs nothing while one plays.
#pragma once
#include "hook/programs.h"

enum { PAGE_NONE, PAGE_SETTINGS, PAGE_NEW_WORLD }; // the same as in menu.h
typedef struct {
    int shown;   // PAGE_...
    float x, y;  // the left end of the row of buttons, in pixels from the upper left corner of the window
    float scale;
} SettingsPage;
SettingsPage settings_page(void); // as it was a moment ago
// Before the game draws a part of its interface: with indices of that type, or without any, from vertex `indices` on.
void settings_page_draw(GLsizei count, GLenum type, const void *indices);
void settings_page_frame(int width, int height); // once a frame, at its end: the window in pixels

typedef struct {
    float x0, y0, x1, y1; // in pixels
} Quad;
int settings_page_from(const Quad *quad, int count, int width, int height, SettingsPage *page); // 0 when it is not among them
