// See reach.h.
#include <math.h>
#include <string.h>
#include "core/clock.h"
#include "horizons/reach.h"
#include "horizons/view.h"

enum { WORDS = WINDOW / 32, CELLS = WINDOW * WINDOW };
enum { AGAIN = 8 }; // pictures until the known land is gathered again
static const double OPENING = 1.5; // seconds until the fog is gone from new land

static struct {
    uint32_t known[WINDOW][WORDS]; // chunks of the window
    int x, z, count;               // chunk at its corner
    int looked;                    // picture in which they were gathered
    // Repeating every WINDOW chunks, so that a value stays in its place when the window moves.
    uint8_t target[CELLS], shown[CELLS];
    uint32_t corners[CELLS]; // each with those to the south, east and southeast: the shader needs all four
    int settled;
    double eased;
    GLuint buffer, texture;
} reach;

static void gather(uint32_t known[WINDOW][WORDS], int x0, int z0)
{
    for (HwNode *n = hw_nodes(HW_TOP); n; n = n->next)
        for (int z = 0; z < 32; z++)
            for (int x = 0; n->columns[z] && x < 32; x++) {
                int cx = n->x * 32 + x - x0, cz = n->z * 32 + z - z0;
                if (n->columns[z] >> x & 1 && cx >= 0 && cz >= 0 && cx < WINDOW && cz < WINDOW)
                    known[cz][cx >> 5] |= 1u << (cx & 31);
            }
}

// Adds the eight neighbours of each chunk that is set.
static void widen(uint32_t to[WINDOW][WORDS], uint32_t from[WINDOW][WORDS])
{
    static uint32_t row[WINDOW][WORDS];
    for (int z = 0; z < WINDOW; z++)
        for (int i = 0; i < WORDS; i++) {
            uint32_t w = from[z][i];
            row[z][i] = w | w << 1 | w >> 1 | (i ? from[z][i - 1] >> 31 : 0) | (i < WORDS - 1 ? from[z][i + 1] << 31 : 0);
        }
    for (int z = 0; z < WINDOW; z++)
        for (int i = 0; i < WORDS; i++)
            to[z][i] = row[z][i] | (z ? row[z - 1][i] : 0) | (z < WINDOW - 1 ? row[z + 1][i] : 0);
}

// Takes away the chunks at the edge.
static void narrow(uint32_t to[WINDOW][WORDS], uint32_t from[WINDOW][WORDS])
{
    static uint32_t other[WINDOW][WORDS];
    for (int z = 0; z < WINDOW; z++)
        for (int i = 0; i < WORDS; i++)
            other[z][i] = ~from[z][i];
    widen(to, other);
    for (int z = 0; z < WINDOW; z++)
        for (int i = 0; i < WORDS; i++)
            to[z][i] = ~to[z][i];
}

// The fog comes in over the last two chunks of the land. Gaps of one or two chunks are no end.
static void measure(void)
{
    static uint32_t land[WINDOW][WORDS], within[WINDOW][WORDS], inside[WINDOW][WORDS];
    static const uint8_t open[4] = {0, 64, 191, 255}; // for how many of the three a chunk is in
    widen(inside, reach.known);
    narrow(land, inside);
    narrow(within, land);
    narrow(inside, within);
    for (int z = 0; z < WINDOW; z++) {
        uint8_t *row = reach.target + ((z + reach.z) & (WINDOW - 1)) * WINDOW;
        for (int x = 0; x < WINDOW; x++) {
            int i = x >> 5, bit = x & 31;
            row[(x + reach.x) & (WINDOW - 1)] = open[(land[z][i] >> bit & 1) + (within[z][i] >> bit & 1) + (inside[z][i] >> bit & 1)];
        }
    }
}

// The rows from `first` on, each of which also has the corners of the one after it.
static void upload(int first, int rows)
{
    for (int z = first; z < first + rows; z++) {
        const uint8_t *a = reach.shown + z * WINDOW, *b = reach.shown + ((z + 1) & (WINDOW - 1)) * WINDOW;
        for (int x = 0; x < WINDOW; x++) {
            int east = (x + 1) & (WINDOW - 1);
            reach.corners[z * WINDOW + x] = a[x] | (uint32_t)b[x] << 8 | (uint32_t)a[east] << 16 | (uint32_t)b[east] << 24;
        }
    }
    const int size = WINDOW * (int)sizeof *reach.corners;
    gl.NamedBufferSubData(reach.buffer, first * size, rows * size, reach.corners + first * WINDOW);
}

int reach_step(double *eased, double now)
{
    const double pause = 0.25, passed = now - *eased;
    int step = (int)(fmin(passed, pause) / OPENING * 255);
    // What is left of the time counts for the next one, or the fog would open slower with many frames.
    *eased = passed > pause ? now : *eased + step * OPENING / 255;
    return step;
}

// By time and not by frame, so that new land does not pop out of the fog.
static void ease(void)
{
    int step = reach.settled ? 0 : reach_step(&reach.eased, seconds());
    if (!step)
        return;
    static uint8_t moved[WINDOW]; // the rows to send
    memset(moved, 0, sizeof moved);
    reach.settled = 1;
    for (int z = 0; z < WINDOW; z++) {
        uint8_t *shown = reach.shown + z * WINDOW;
        const uint8_t *target = reach.target + z * WINDOW;
        if (!memcmp(shown, target, WINDOW))
            continue; // most of them: new land is seen in one place
        for (int x = 0; x < WINDOW; x++) {
            int gap = target[x] - shown[x], change = gap > step ? step : gap < -step ? -step : gap;
            shown[x] = (uint8_t)(shown[x] + change);
        }
        moved[z] = moved[(z - 1) & (WINDOW - 1)] = 1;
        reach.settled = 0;
    }
    for (int z = 0; z < WINDOW; z++) {
        int first = z;
        while (z < WINDOW && moved[z])
            z++;
        if (z > first)
            upload(first, z - first);
    }
}

void reach_update(void)
{
    if (!reach.texture) {
        gl.CreateBuffers(1, &reach.buffer);
        gl.NamedBufferStorage(reach.buffer, sizeof reach.corners, reach.corners, GL_DYNAMIC_STORAGE_BIT);
        gl.CreateTextures(GL_TEXTURE_BUFFER, 1, &reach.texture);
        gl.TextureBuffer(reach.texture, GL_RGBA8, reach.buffer);
    }
    // Not every picture comes here, so their numbers may well never be a multiple of anything.
    if (hz.rendered - reach.looked >= AGAIN) {
        reach.looked = hz.rendered;
        static uint32_t known[WINDOW][WORDS];
        int x = view.x / 32, z = view.z / 32;
        memset(known, 0, sizeof known);
        gather(known, x, z);
        if (x != reach.x || z != reach.z || memcmp(known, reach.known, sizeof known)) {
            memcpy(reach.known, known, sizeof known);
            reach.x = x;
            reach.z = z;
            reach.count = 0;
            for (int i = 0; i < CELLS; i++)
                reach.count += known[i / WINDOW][i % WINDOW >> 5] >> (i & 31) & 1;
            measure();
            if (reach.settled)
                reach.eased = seconds();
            reach.settled = 0;
        }
    }
    ease();
}

void reach_reset(void)
{
    memset(reach.known, 0, sizeof reach.known);
    memset(reach.target, 0, sizeof reach.target);
    memset(reach.shown, 0, sizeof reach.shown);
    reach.count = reach.settled = 0;
    reach.looked = -AGAIN;
    if (reach.buffer)
        upload(0, WINDOW);
}

int reach_known(void) { return reach.count; }

HzFog hz_fog(void)
{
    int on = hz.mode && hz.started && hz.available == 1 && reach.texture;
    return on ? (HzFog){.texture = reach.texture, .side = WINDOW, .end = (float)view.farRadius} : (HzFog){.texture = reach.texture, .side = WINDOW};
}
