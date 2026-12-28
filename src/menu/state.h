// The state of the menu, shared by the thread of the events and the one that draws: both hold the lock.
// All positions are in units of a screen 1,080 high; `scale` makes pixels of them.
#pragma once
#include <pthread.h>
#include <stdint.h>
#include "menu/menu.h"
#include "menu/rows.h"

enum { MENU_W = 800, MENU_H = 640, TOP = 24, RAIL = 62, RADIUS = 31, STEP = 118, PANEL = 136, PANEL_W = 636, PANEL_H = 548,
       HELP_LINES = 3, ROWS = TOP + 92, ROW = 50, FACT_ROW = 36, CONTROL_W = 240, FOOT = TOP + 396, CLOSE = PANEL + PANEL_W - 38, KEYBAR = TOP + PANEL_H + 12 };

enum { HIT_NONE, HIT_CLOSE, HIT_PAGE, HIT_ROW, HIT_LESS, HIT_MORE };
typedef struct {
    int part, index;
} Hit;
extern struct Menu {
    // The buttons, see buttons.c.
    MenuButtons place;
    int over, pressed, renewed; // which one, from 1; renewed: to be drawn again

    int open, lent, compares, hides, page, selected[PAGES], dirty, most, reflex; // most, reflex: see MenuFacts; lent: Ctrl gives the controls back to the game
    int asking, sure;   // whether to clear the terrain; the keyboard is at the button that does it
    int copies, did, well; // copies: see menu_copies; did: the ACT_* that was last done, or 0
    unsigned visit, clears; // see MenuFacts and menu_clears
    float windowW, windowH, x, y;                       // of the window; the pointer in it
    int width, height;                                  // the window in pixels
    double scale, left, top;                            // of the menu, in pixels
    Hit hover;
    uint8_t keys[512], buttons[32]; // pressed for the menu: the game sees neither press nor release
} menu;
extern pthread_mutex_t menuLock;

int first_row(int page);
int chosen_row(int page); // the one the keyboard is at
int row_index(int which); // position of the value among those of the setting, at most the last one that can be had
int row_last(int which);
int row_shown(int row);   // on this computer, with the parts of the mod that are installed
int row_top(int row);     // of the panel, among those shown on its page
int row_high(int row);
int page_shown(int page);
int button_at(float x, float y); // in the window, from 1, or 0; also none while a mod shows its own menu
void button_press(int button);
void open_menu(int open);
void menu_select(int which); // goes to a setting
void menu_settle(void);   // leaves pages and rows that are no longer shown
double rail_y(int page);  // middle of the button of a page
