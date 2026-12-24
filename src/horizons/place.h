// Horizons: which world the player is in, read from the log Hytale writes while it runs.
#pragma once

typedef struct {
    int known;      // the log was found and tells
    int ready;      // in a world, not on the way to one
    int vague;      // the dimension has no name here (servers) or a passing one (instances)
    unsigned visit; // changes with every world joined
    char name[160]; // a folder name of its own for the world
    char before[160];  // the one that earlier versions gave it, when that was another; or empty
    char ahead[1200];  // the folder for land made ahead, see ahead.h: only for lasting worlds of the player's own, or empty
} HpPlace;

void hp_open(const char *path); // a log to follow instead of the game's; for tests
// Tells of each solo world that is about to be opened, before its server starts: the path of its settings. On another
// thread.
void hp_on_opening(void (*tell)(const char *config));
const HpPlace *hp_poll(void);   // reads what is new; call once a frame
