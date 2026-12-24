// See packs.h.
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "core/files.h"
#include "hook/packs.h"

typedef struct {
    int read;
    char *text;
} Lines;

static char *file(const char *name)
{
    char *text = read_file(name, NULL);
    if (!text) log_line(PROBLEM "missing files/%s", name);
    return text;
}

// Takes the texts. NULL when one of them is missing.
static char *join(const char *before, char *game, char *interface, const char *between, char *after)
{
    char *all = NULL;
    if (game && interface && after) {
        size_t size = strlen(before) + strlen(game) + strlen(interface) + strlen(between) + strlen(after) + 2;
        if ((all = malloc(size))) snprintf(all, size, "%s%s%s%s\n", before, game, interface, between);
        if (all) strcat(all, after);
    }
    free(game);
    free(interface);
    free(after);
    return all;
}

const char *packs_usual(void)
{
    static Lines usual;
    if (!usual.read++) usual.text = file("horizons/game.glsl");
    return usual.text;
}

const char *packs_interface(void)
{
    static Lines both;
    if (!both.read++) both.text = join("", file("horizons/game.glsl"), file("horizons/interface.glsl"), "", strdup(""));
    return both.text;
}

const char *packs_land(void)
{
    static Lines land;
    if (land.read++) return land.text;
    char *pack = read_pack("land.glsl");
    if (!pack) return NULL;
    // Messages of the driver then name lines of the pack, as those of text 9.
    land.text = join("#define HORIZON_PACK\n", file("horizons/game.glsl"), file("horizons/interface.glsl"), "#line 1 9", pack);
    if (land.text) log_line("shader pack: land.glsl is used");
    return land.text;
}
