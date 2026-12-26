// The add-on that makes land ahead (addon/, src/horizons/ahead.h) runs inside the server of the player's own solo
// worlds. When they choose land ahead, this puts it among the mods of the game and switches it on in each solo world
// they open or create. Never for servers of others: those have no settings on this computer.
#pragma once

void addon_follow(void); // in every frame
// Another mod wants land.txt (addon/src/horizon/ahead/Whereabouts.java), which tells the biome around the player. The
// add-on then comes into solo worlds without land ahead as well, where it makes no land.
void addon_for_companion(void);
// The settings of a world with the add-on switched on, for the caller to free. NULL when there is nothing to do:
// what cannot be understood is left alone, and once the add-on was `offered` to the world, so is the player's own choice
// in the game's list of mods. Before that an "off" there need not be theirs.
char *addon_switch_on(const char *config, int offered);
