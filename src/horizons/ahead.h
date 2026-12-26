// Land that the player has not seen yet, made ahead of them out of the seed of their own solo world. The game makes it:
// an add-on inside its solo server (addon/) lets it work out the chunks and writes what shows of them, in the format of
// the files of world.c. Both sides only share a folder, which place.c names, and only for solo worlds.
//   request.txt         from here: around which chunk, how far, and a number that is another one each time
//   done.txt            of the add-on: which look they have, then the areas that were made, in earlier sessions too; deleted from here for those to come again
//   progress.txt        from the add-on: areas done, and all there are to do
//   land.txt            from the add-on, for other mods and not read here: the biome around the player, see SHADERS.md
//   v0.<x>.<z>.bin      from the add-on: an area of 8 by 8 chunks, deleted here once it is taken in
#pragma once
#include <stddef.h>

typedef struct {
    int x, z, radius; // in chunks; radius 0: none any more
    int anew;         // what was made before is wanted once more
} AheadWish;

typedef struct {
    int all, done; // areas; 0 while the add-on has not answered
} AheadState;

int ahead_ask(const char *folder, const AheadWish *wish); // 0: not possible, errno tells why
int ahead_asked(const char *folder);                      // now or in an earlier session
int ahead_next(const char *folder, int *x, int *z);       // an area that is ready, or 0
void ahead_file(char *path, size_t size, const char *folder, int x, int z);
AheadState ahead_state(const char *folder);
