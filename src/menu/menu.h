// The menu and the frame counter. Events come in on one thread, pictures are drawn on another.
#pragma once

typedef struct {
    float fps, low, ms; // of the game
    int shown;          // pictures on the screen for each frame of the game
    int generated;      // the most that can be generated, -1 before it is known, 0 for none
    int reflex;         // can be chosen
    const char *status, *world;
    int hidden; // distant terrain, with F9
    float cost; // of distant terrain: milliseconds of the graphics card for each frame, negative when not known
    int detail; // of distant terrain now, in percent
} MenuFacts;
int menu_event(const void *event);      // 1: not for the game
int menu_captures(void);                // the menu has the mouse and the keyboard
int menu_compares(void);                // Ctrl+F9: show what is recorded
int menu_hides(void);                   // F9: show the game as it is without the mod, which goes on recording
void menu_keys(unsigned char *keys, int count); // hides from the game what the menu used
void menu_window(float width, float height);    // the size the pointer is given in
// Draws into its own picture when needed. Returns what to show, premultiplied BGRA, or NULL.
typedef struct {
    const unsigned char *pixels; // NULL: nothing to show
    int x, y, width, height, stride, changed;
    float alpha, shift;
} MenuPicture;
MenuPicture menu_draw(int width, int height, const MenuFacts *facts, double now);
