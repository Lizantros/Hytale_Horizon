// See visit.h.
#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "core/clock.h"
#include "core/log.h"
#include "horizons/atlas.h"
#include "horizons/compare.h"
#include "horizons/disk.h"
#include "horizons/native.h"
#include "horizons/pool.h"
#include "horizons/reach.h"
#include "horizons/recorder.h"
#include "horizons/shade.h"
#include "horizons/visit.h"

static HpPlace place;
static char directory[4096];
static char candidate[HW_CANDIDATES][4200]; // folders this world may have

void visit_setup(const char *path) { snprintf(directory, sizeof directory, "%s", path); }

// Solo worlds on Windows had one folder for their first session and another one for all later ones. The later one is
// kept for good, and the first one stays beside it.
static void take_over(const char *root, const char *path)
{
    char before[4200], first[4300];
    struct stat info;
    snprintf(before, sizeof before, "%.3990s/%s", root, place.before);
    if (!place.before[0] || stat(before, &info))
        return;
    snprintf(first, sizeof first, "%s.first", path);
    if (!stat(path, &info) && rename(path, first))
        hz.log(PROBLEM "horizons: cannot put the terrain of the first session aside: %s", strerror(errno));
    else if (rename(before, path))
        hz.log(PROBLEM "horizons: cannot take over the terrain of an earlier version: %s", strerror(errno));
}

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
    if (mkdir(root, 0755) && errno != EEXIST)
        hz.log(PROBLEM "horizons: no folder for the worlds: %s", strerror(errno));
    int count = 0;
    if (known)
        snprintf(path, sizeof path, "%s", known);
    else if (!place.vague)
        snprintf(path, sizeof path, "%.3990s/%s", root, place.name), take_over(root, path);
    else {
        // A world that was cleared leaves a gap, and there are others behind it.
        char other[4200];
        for (int i = 1, gaps = 0; gaps < 32; i++) {
            snprintf(other, sizeof other, "%.3990s/%s.%d", root, place.name, i);
            struct stat info;
            if (stat(other, &info)) {
                if (!gaps++)
                    memcpy(path, other, sizeof path);
                continue;
            }
            // The latest ones, when there are too many.
            memcpy(candidate[count % HW_CANDIDATES], other, sizeof other);
            count++;
        }
    }
    unsigned mark = 5381; // tells worlds apart without the names of worlds, players and servers
    for (const char *c = strrchr(path, '/') + 1; *c; c++)
        mark = mark * 33 ^ (unsigned char)*c;
    hz.log("horizons: %s %08x", known ? "recognised" : "world", mark);
    hw_start(path, 0, candidate, count < HW_CANDIDATES ? count : HW_CANDIDATES, hz.log);
}

static char next[4200]; // folder of the world to open, when it is known
static double since;

// Saving can take long on a slow disk. The game goes on meanwhile, without distant terrain.
static void restart(const char *known, int discard)
{
    snprintf(next, sizeof next, "%s", known ? known : "");
    if (!hz.closing)
        since = seconds();
    hz.closing = 1;
    hz.started = 0;
    int closed = hw_close(discard);
    for (double from = seconds(); !closed && seconds() - from < 0.004;) { // mostly there is little to save
        usleep(500);
        closed = hw_close(discard);
    }
    if (closed)
        visit_continue();
}

void visit_continue(void)
{
    if (!hw_close(0))
        return;
    hz.closing = 0;
    if (seconds() - since > 0.05)
        hz.log("horizons: closing the last world took %.1f s", seconds() - since);
    const char *known = *next ? next : NULL;
    pool_reclaim();
    recorder_reset();
    native_reset();
    reach_reset();
    compare_forget();
    shade_forget();
    disk_changed();
    hz.rendered = -1;
    hz.started = 0;
    if (!hz.mode || hz.away)
        return;
    if (!known)
        atlas_forget();
    open_world(known);
    hz.started = 1;
}

// The last minute would be lost otherwise. Should the game go on after all, the world opens again.
void hz_leave(void)
{
    if (hz.available != 1 || !hz.mode)
        return;
    *next = 0;
    since = seconds();
    hw_stop(0);
    hz.closing = 1;
    hz.started = 0;
}

void visit_start(void) { restart(NULL, 0); }

unsigned hz_visit(void) { return hz.available == 1 && hz.started && !hz.closing ? place.visit + 1 : 0; }

void hz_lamps(const HzLamp *lamps, int count)
{
    if (hz_visit())
        hw_lamps(lamps, count);
}

int hz_clear(void)
{
    if (!hz_visit())
        return 0;
    hz.log("horizons: the player clears the terrain of this world");
    restart(NULL, 1);
    return 1;
}

HzDisk hz_disk(void)
{
    char all[4200], visit[4200];
    snprintf(all, sizeof all, "%s/../horizons", directory);
    snprintf(visit, sizeof visit, "%s/../horizons-1", directory);
    return disk_use(hz_visit() ? hw_path() : NULL, all, visit);
}

void visit_recognise(void)
{
    int match = hw_match();
    if (match >= 0)
        restart(candidate[match], 1);
}

void hz_ahead(int chunks)
{
    if (hz_visit()) // what is forgotten after a visit would have to be made again for each one
        hw_ahead(place.ahead, hz.mode == 2 ? chunks : 0);
}

HzAhead hz_ahead_state(void)
{
    if (!hz_visit() || !place.ahead[0] || hz.mode != 2)
        return (HzAhead){0};
    AheadState state = hw_ahead_state();
    return (HzAhead){.here = 1, .answers = state.all > 0, .part = state.all ? (float)state.done / (float)state.all : 0};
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
    if (hz.closing)
        visit_continue();
    // Without the game's log nothing tells the worlds apart, and nothing may be kept.
    int away = now->known && !now->ready;
    if (hz.away == away && place.known == now->known && (away || place.visit == now->visit))
        return;
    hz.away = away;
    place = *now;
    if (hz.available == 1 && hz.mode)
        visit_start();
}
