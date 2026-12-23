// Brings a recorded world up to date as the mod does, and tells how long that and quitting take. It writes
// to the folder: give it a copy. Usage: renew <folder of a world> [seconds after which to quit]
#include <assert.h>
#include <stdarg.h>
#include "../src/horizons/world.c"

static double begun;
static void say(const char *format, ...)
{
    va_list values;
    va_start(values, format);
    printf("%6.1f s ", seconds() - begun);
    vprintf(format, values);
    va_end(values);
    putchar('\n');
}

int main(int argc, char **argv)
{
    static uint8_t green[32 * 32 * 4];
    HvAtlas atlas;
    float x = 0, z = 0;
    int files = 0;
    if (argc < 2) return 2;
    setvbuf(stdout, NULL, _IONBF, 0);
    begun = seconds();
    DIR *d = opendir(argv[1]);
    if (!d) return 2;
    for (struct dirent *e; (e = readdir(d));) { // the player stands in the middle
        int a, b;
        if (sscanf(e->d_name, "v0.%d.%d.bin", &a, &b) != 2) continue;
        x += (float)a * 256 + 128, z += (float)b * 256 + 128;
        files++;
    }
    closedir(d);
    if (!files) return 2;
    memset(green, 255, sizeof green);
    assert(hv_atlas(&atlas, green, 32, 32, 1));
    hw_start(argv[1], 0, NULL, 0, say);
    hw_atlas(atlas);
    x /= (float)files, z /= (float)files;
    hw_focus(x, z, 224, 2048, 237);
    double limit = argc > 2 ? atof(argv[2]) : 3600, idle = seconds(), told = idle, held = 0;
    while (seconds() - begun < limit && seconds() - idle < 3) {
        usleep(20000);
        double from = seconds();
        hw_lock();
        held = fmax(held, seconds() - from);
        int busy = hw.busy || hw.jobCount, left = hw.outdatedCount, wait = hw.wood.count + hw.bare.count, coarse = rebuilds(), saved = hw.saved.files;
        hw_unlock();
        double now = seconds();
        if (busy) idle = now;
        if (now - told > 10) {
            say("%d files left, %d chunks wait for leaves, %d coarser nodes, %d files saved, nodes held for %.0f ms at most", left, wait, coarse, saved, held * 1000);
            told = now;
            held = 0;
        }
    }
    int count[HW_LEVELS] = {0}, own = 0, grown = 0, kinds = hw.kinds;
    hw_lock();
    for (int level = 0; level < HW_LEVELS; level++)
        for (HwNode *n = hw_nodes(level); n; n = n->next) {
            count[level]++;
            own += !level && n->childMask & HW_OWN;
            grown += !level && n->childMask & HW_GROWN;
        }
    hw_unlock();
    say("%s; in memory: %d %d %d %d %d %d nodes, %d chunks with leaves of the game, %d with others; %d kinds of trees",
        seconds() - idle >= 3 ? "up to date" : "quitting in the middle", count[0], count[1], count[2], count[3], count[4], count[5], own, grown, kinds);
    double quit = seconds();
    hw_stop(0);
    say("quitting took %.1f s, %d files saved in all", seconds() - quit, hw.saved.files);
    return 0;
}
