// The menu and the frame counter. Events come in on one thread, pictures are drawn on another.
#pragma once
#include <stddef.h>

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
// The buttons on pages of the game. Among its settings: one for this menu, and one for each mod that asks for it. Where a
// new world is made: one that tells how much land is made ahead, and leads to that choice.
enum { BUTTONS_NONE, BUTTONS_SETTINGS, BUTTONS_NEW_WORLD };
typedef struct {
    int shown; // BUTTONS_...
    float x, y, scale; // of the left end of their row, see hook/settings_page.h
} MenuButtons;
MenuPicture menu_buttons(const MenuButtons *place); // after menu_draw
// `open` is called on the thread of the events when the button is pressed, and may only take note of it. While
// `is_open` returns 1, the buttons are gone. 0: there is no room. The same name again takes the place of the first.
int menu_register(const char *name, void (*open)(void), int (*is_open)(void));
// A file of the game's interface below its folder Common, for the look of the buttons. The caller frees it.
void menu_game_files(char *(*read)(const char *name, size_t *size));
MenuPicture menu_draw(int width, int height, const MenuFacts *facts, double now);
