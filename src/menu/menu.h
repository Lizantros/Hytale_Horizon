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
    long long here, all; // bytes on the disk, of this world and of all; negative while not known
    unsigned visit;      // of the open world, 0 for none
    int ahead;           // land made ahead: percent done, AHEAD_WAITS or AHEAD_NOT_HERE
} MenuFacts;
enum { AHEAD_NOT_HERE = -2, AHEAD_WAITS };
int menu_event(const void *event);      // 1: not for the game
int menu_captures(void);                // the menu has the mouse and the keyboard
int menu_compares(void);                // Ctrl+F9: show what is recorded
int menu_hides(void);                   // F9: show the game as it is without the mod, which goes on recording
int menu_measures(void);                // the page that shows the room on the disk is open
int menu_copies(void);                  // once after the player asked for a copy of the log
unsigned menu_clears(void);             // once after the player agreed to clear the terrain: MenuFacts.visit it was asked for
enum { ACT_CLEAR = 100, ACT_COPY };     // apart from SET_*
void menu_did(int act, int well);       // tells the player how it went
void menu_keys(unsigned char *keys, int count); // hides from the game what the menu used
void menu_window(float width, float height);    // the size the pointer is given in
// Draws into its own picture when needed. Returns what to show, premultiplied BGRA, or NULL.
typedef struct {
    const unsigned char *pixels; // NULL: nothing to show
    int x, y, width, height, stride, changed;
    float alpha, shift;
} MenuPicture;
MenuPicture menu_draw(int width, int height, const MenuFacts *facts, double now);
