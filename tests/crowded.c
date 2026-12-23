// The render thread must not wait for the worker, not even when the game keeps every core busy.
// Usage: crowded <new folder>
#include "../src/horizons/world.h"
#include <assert.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

enum { SIDE = 24, BATCHES = 6, EACH = 48 };
static HvVertex vertex[32 * 32 * 4];
static uint32_t indices[32 * 32 * 6];
static volatile int over;

static double seconds(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (double)t.tv_sec + (double)t.tv_nsec / 1e9;
}

static void say(const char *format, ...)
{
    va_list values;
    va_start(values, format);
    vprintf(format, values);
    va_end(values);
    putchar('\n');
}

static void *game(void *unused)
{
    (void)unused;
    for (volatile unsigned i = 0; !over;) i++;
    return NULL;
}

static int cores(void)
{
#ifdef _WIN32
    SYSTEM_INFO info;
    GetSystemInfo(&info);
    return (int)info.dwNumberOfProcessors;
#else
    return (int)sysconf(_SC_NPROCESSORS_ONLN);
#endif
}

static void ground(void)
{
    for (int i = 0; i < 32 * 32; i++) {
        int x = i & 31, z = i >> 5;
        for (int k = 0; k < 4; k++)
            vertex[i * 4 + k] = (HvVertex){.position = {(int16_t)((x + (k == 1 || k == 2)) * 512), (int16_t)((8 + (x * 7 + z * 5) % 9) * 512), (int16_t)((z + (k >= 2)) * 512)},
                                           .uv = {(uint16_t)((k == 1 || k == 2) * 32), (uint16_t)((k >= 2) * 32), 0, 0},
                                           .normal = 128 | 255 << 8 | 128 << 16, .tint = 0xffffff, .light = 0xff000000u};
        static const int order[6] = {0, 1, 2, 0, 2, 3};
        for (int k = 0; k < 6; k++) indices[i * 6 + k] = (uint32_t)(i * 4 + order[k]);
    }
}

int main(int argc, char **argv)
{
    static uint8_t green[32 * 32 * 4];
    HvAtlas atlas;
    pthread_t busy[256];
    int pending[BATCHES] = {0}, next = 0, crowd = cores() * 2, frames = 0, missed = 0, sent = 0;
    if (argc != 2) return 2;
    for (int i = 0; i < 32 * 32; i++) green[i * 4 + 1] = green[i * 4 + 3] = 255;
    assert(hv_atlas(&atlas, green, 32, 32, 1));
    ground();
    if (crowd > 256) crowd = 256;
    for (int i = 0; i < crowd; i++) assert(!pthread_create(&busy[i], NULL, game, NULL));
    hw_start(argv[1], 1, NULL, 0, say);
    hw_atlas(atlas);
    double start = seconds(), seen = start, longestView = 0, longestSubmit = 0;
    while (seconds() - start < 15) {
        frames++;
        hw_focus(SIDE * 16, SIDE * 16, 192, 2048, 200);
        for (int b = 0; b < BATCHES; b++) {
            if (__atomic_load_n(&pending[b], __ATOMIC_ACQUIRE)) continue;
            pending[b] = EACH;
            for (int i = 0; i < EACH; i++, next++) {
                HwJob job = {.x = next % SIDE, .y = 3, .z = next / SIDE % SIDE, .mesh = {vertex, indices, 32 * 32 * 4, 32 * 32 * 6}, .pending = &pending[b]};
                double before = seconds();
                hw_submit(&job);
                double took = seconds() - before;
                if (took > longestSubmit) longestSubmit = took;
                sent++;
            }
            break;
        }
        double now = seconds();
        if (hw_try_lock()) {
            hw_unlock();
            seen = now;
        } else
            missed++;
        if (now - seen > longestView) longestView = now - seen;
        usleep(4000);
    }
    over = 1;
    for (int i = 0; i < crowd; i++) pthread_join(busy[i], NULL);
    printf("%d busy threads, %d frames, %d meshes: %d frames without the nodes, for %.0f ms at most; %.0f ms at most to hand over one mesh\n",
           crowd, frames, sent, missed, longestView * 1000, longestSubmit * 1000);
    hw_stop(1);
    return 0;
}
