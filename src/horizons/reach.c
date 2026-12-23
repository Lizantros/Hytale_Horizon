// See reach.h.
#include <math.h>
#include <string.h>
#include "core/clock.h"
#include "horizons/reach.h"
#include "horizons/view.h"

enum { WORDS = WINDOW / 32, CELLS = WINDOW * WINDOW };
static const double OPENING = 1.5; // seconds until the fog is gone from new land

static struct {
    uint32_t known[WINDOW][WORDS]; // chunks of the window
    int x, z, count;               // chunk at its corner
    // Repeating every WINDOW chunks, so that a value stays in its place when the window moves.
    uint8_t target[CELLS], shown[CELLS];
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

// Land is open from two and a half chunks before its end. Gaps of one or two chunks are no end.
static void measure(void)
{
    static uint32_t open[WINDOW][WORDS], wide[WINDOW][WORDS];
    widen(wide, reach.known);
    for (int z = 0; z < WINDOW; z++)
        for (int i = 0; i < WORDS; i++)
            wide[z][i] = ~wide[z][i];
    widen(open, wide);
    static float far[WINDOW + 2][WINDOW + 2]; // chunks to the next unknown one, with a margin of those
    for (int z = 0; z < WINDOW; z++)
        for (int x = 0; x < WINDOW; x++)
            far[z + 1][x + 1] = open[z][x >> 5] >> (x & 31) & 1 ? 0 : 9;
    for (int back = 0; back < 2; back++)
        for (int i = 0; i < CELLS; i++) {
            int at = back ? CELLS - 1 - i : i, s = back ? 1 : -1;
            float *f = &far[at / WINDOW + 1][at % WINDOW + 1], *row = f + s * (WINDOW + 2);
            float straight = fminf(f[s], row[0]) + 1, across = fminf(row[-1], row[1]) + 1.414f;
            *f = fminf(*f, fminf(straight, across));
        }
    for (int z = 0; z < WINDOW; z++)
        for (int x = 0; x < WINDOW; x++)
            reach.target[((z + reach.z) & (WINDOW - 1)) * WINDOW + ((x + reach.x) & (WINDOW - 1))] =
                (uint8_t)(fminf(fmaxf((far[z + 1][x + 1] - 0.5f) / 2, 0), 1) * 255);
}

// By time and not by frame, so that new land does not pop out of the fog.
static void ease(void)
{
    double now = seconds(), passed = fmin(now - reach.eased, 0.25);
    int step = (int)(passed / OPENING * 255);
    if (reach.settled || !step)
        return;
    reach.eased = now;
    int moved = 0;
    for (int i = 0; i < CELLS; i++) {
        int gap = reach.target[i] - reach.shown[i], change = gap > step ? step : gap < -step ? -step : gap;
        reach.shown[i] = (uint8_t)(reach.shown[i] + change);
        moved |= change;
    }
    reach.settled = !moved;
    if (moved)
        gl.NamedBufferSubData(reach.buffer, 0, CELLS, reach.shown);
}

void reach_update(void)
{
    if (!reach.texture) {
        gl.CreateBuffers(1, &reach.buffer);
        gl.NamedBufferStorage(reach.buffer, CELLS, reach.shown, GL_DYNAMIC_STORAGE_BIT);
        gl.CreateTextures(GL_TEXTURE_BUFFER, 1, &reach.texture);
        gl.TextureBuffer(reach.texture, GL_R8, reach.buffer);
    }
    if (hz.rendered % 8 == 0) {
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
    if (reach.buffer)
        gl.NamedBufferSubData(reach.buffer, 0, CELLS, reach.shown);
}

int reach_known(void) { return reach.count; }

HzFog hz_fog(void)
{
    int on = hz.mode && hz.started && hz.available == 1 && reach.texture;
    return on ? (HzFog){.texture = reach.texture, .side = WINDOW, .end = (float)view.farRadius} : (HzFog){.texture = reach.texture, .side = WINDOW};
}
