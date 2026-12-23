// See visit.h.
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include "core/clock.h"
#include "horizons/atlas.h"
#include "horizons/compare.h"
#include "horizons/native.h"
#include "horizons/pool.h"
#include "horizons/reach.h"
#include "horizons/recorder.h"
#include "horizons/visit.h"

static HpPlace place;
static char directory[4096];
static char candidate[HW_CANDIDATES][4200]; // folders this world may have

void visit_setup(const char *path) { snprintf(directory, sizeof directory, "%s", path); }

// The folder of the world the player is in. Where the dimension has no name, several folders share
// one: a new one is begun, and left for the right one as soon as the terrain is recognised.
static void open_world(const char *known)
{
    char root[4200], path[4200];
    if (hz.mode == 1 || !place.known) {
        snprintf(path, sizeof path, "%s/../horizons-1", directory);
        hw_start(path, 1, NULL, 0, hz.log);
        return;
    }
    snprintf(root, sizeof root, "%.3900s/../horizons", directory);
    mkdir(root, 0755);
    int count = 0;
    if (known)
        snprintf(path, sizeof path, "%s", known);
    else if (!place.vague)
        snprintf(path, sizeof path, "%.3990s/%s", root, place.name);
    else
        for (int i = 1;; i++) {
            snprintf(path, sizeof path, "%.3990s/%s.%d", root, place.name, i);
            struct stat info;
            if (stat(path, &info))
                break;
            // The latest ones, when there are too many.
            memcpy(candidate[count % HW_CANDIDATES], path, sizeof path);
            count++;
        }
    unsigned mark = 5381; // tells worlds apart without the names of worlds, players and servers
    for (const char *c = strrchr(path, '/') + 1; *c; c++)
        mark = mark * 33 ^ (unsigned char)*c;
    hz.log("horizons: %s %08x", known ? "recognised" : "world", mark);
    hw_start(path, 0, candidate, count < HW_CANDIDATES ? count : HW_CANDIDATES, hz.log);
}

static void restart(const char *known)
{
    double from = seconds();
    hw_stop(known != NULL);
    if (seconds() - from > 0.02)
        hz.log("horizons: the game waited %.0f ms for the terrain of the last world to be saved", (seconds() - from) * 1000);
    pool_reclaim();
    recorder_reset();
    native_reset();
    reach_reset();
    compare_forget();
    hz.rendered = -1;
    hz.started = 0;
    if (!hz.mode || hz.away)
        return;
    if (!known)
        atlas_forget();
    open_world(known);
    hz.started = 1;
}

void visit_start(void) { restart(NULL); }

void visit_recognise(void)
{
    int match = hw_match();
    if (match >= 0)
        restart(candidate[match]);
}

void hz_select(int mode)
{
    if (mode == hz.mode)
        return;
    hz.mode = mode;
    if (hz.available != 1)
        return;
    visit_start();
}

void hz_place(const HpPlace *now)
{
    // Without the game's log nothing tells the worlds apart, and nothing may be kept.
    int away = now->known && !now->ready;
    if (hz.away == away && place.known == now->known && (away || place.visit == now->visit))
        return;
    hz.away = away;
    place = *now;
    if (hz.available == 1 && hz.mode)
        visit_start();
}
