// See shade.h.
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "core/clock.h"
#include "horizons/shade.h"
#include "horizons/terrain.h"

// Cells of 8 blocks, 4,096 blocks to each side of the camera. A voxel of a node of level 3 is as large.
enum { CELLS = 1024, CELL = 8, LEVEL = 3 };
enum { BAND = 64 };  // rows made and sent with one picture
enum { REST = 60 };  // pictures between two of them: the sun moves slowly
enum { UNSEEN = 255 };
static const double GATHERING = 0.0003; // seconds for each picture
static const float NOTHING = -1e6f;     // height where no terrain is known

// Rows lie across the way to the sun, more or less: of x, or of z when `turned`.
typedef struct {
    int x, z, turned, up; // origin in blocks; up: the sun is towards the higher rows
    float aside, drop;    // from one row to the next towards the sun: cells to the side, blocks that its ray climbs
} Ground;

static struct {
    enum { IDLE, GATHER, SWEEP } phase;
    Ground ground;
    float *height;  // of the terrain
    uint8_t *level; // of the node that it comes from
    int clean;      // nothing is in them yet
    int bucket, row; // how far each phase is
    float ray[CELLS]; // height of the lowest ray of the sun that passes over all before it
    float band[BAND * CELLS];
    GLuint buffer[2], texture[2]; // shown, and the next one
    HzShade shown;
    int rested;
} shade;

// Empties rows for the next time.
static void clean(int first, int rows)
{
    for (int i = first * CELLS; i < (first + rows) * CELLS; i++)
        shade.height[i] = NOTHING;
    memset(shade.level + first * CELLS, UNSEEN, (size_t)(rows * CELLS));
}

static int prepare(void)
{
    if (shade.height)
        return 1;
    shade.height = malloc(CELLS * CELLS * sizeof *shade.height);
    shade.level = malloc(CELLS * CELLS);
    if (!shade.height || !shade.level) {
        free(shade.height);
        free(shade.level);
        shade.height = NULL;
        return 0;
    }
    gl.CreateBuffers(2, shade.buffer);
    gl.CreateTextures(GL_TEXTURE_BUFFER, 2, shade.texture);
    for (int i = 0; i < 2; i++) {
        gl.NamedBufferStorage(shade.buffer[i], CELLS * CELLS * 4, NULL, GL_DYNAMIC_STORAGE_BIT);
        gl.TextureBuffer(shade.texture[i], GL_R32F, shade.buffer[i]);
    }
    return 1;
}

static void start(const float *eye, const float *sun)
{
    float flat = hypotf(sun[0], sun[2]);
    Ground *g = &shade.ground;
    g->x = (int)floorf(eye[0] / 32) * 32 - CELLS * CELL / 2;
    g->z = (int)floorf(eye[2] / 32) * 32 - CELLS * CELL / 2;
    g->turned = fabsf(sun[2]) < fabsf(sun[0]);
    float along = g->turned ? sun[0] : sun[2], across = g->turned ? sun[2] : sun[0];
    if (flat < 0.001f)
        along = flat = 0.001f, across = 0; // right above
    g->up = along > 0;
    g->aside = across / fabsf(along);
    g->drop = CELL * sun[1] / fabsf(along);
    if (!shade.clean)
        clean(0, CELLS); // the last time it did not get to the end
    shade.clean = 0;
    shade.bucket = shade.row = 0;
    shade.phase = GATHER;
}

// The highest ground of each cell, from the finest node that knows it.
static void gather_node(const HwNode *n)
{
    const Ground *g = &shade.ground;
    int size = 1 << (n->level - LEVEL), first = n->data.count[HV_XN] + n->data.count[HV_XP] + n->data.count[HV_YN];
    for (int i = first; i < first + n->data.count[HV_YP]; i++) {
        const HvSurfel *s = &n->data.surfels[i];
        int x = (n->x * 32 + hv_x(s)) * size - g->x / CELL, z = (n->z * 32 + hv_z(s)) * size - g->z / CELL;
        if (x < 0 || z < 0 || x + size > CELLS || z + size > CELLS)
            continue;
        float top = ((float)(n->y * 32 + hv_y(s) + 1) - (float)hv_lowered(s) / 255) * (float)(1 << n->level);
        int row = g->turned ? x : z, column = g->turned ? z : x;
        for (int a = row; a < row + size; a++)
            for (int at = a * CELLS + column; at < a * CELLS + column + size; at++)
                if (n->level < shade.level[at] || (n->level == shade.level[at] && top > shade.height[at])) {
                    shade.level[at] = (uint8_t)n->level;
                    shade.height[at] = top;
                }
    }
}

static void gather(void)
{
    if (!hw_try_lock())
        return;
    for (double end = seconds() + GATHERING; shade.bucket < HW_BUCKETS && seconds() < end; shade.bucket++)
        for (const HwNode *n = hw_bucket(shade.bucket); n; n = n->hashNext)
            if (n->level >= LEVEL)
                gather_node(n);
    hw_unlock();
    if (shade.bucket < HW_BUCKETS)
        return;
    for (int i = 0; i < CELLS; i++)
        shade.ray[i] = NOTHING;
    shade.phase = SWEEP;
}

// From the row nearest to the sun away from it: the lowest ray that passes a cell also passed the one before.
static void sweep(void)
{
    const Ground *g = &shade.ground;
    int first = g->up ? CELLS - shade.row - BAND : shade.row, whole = (int)floorf(g->aside);
    float part = g->aside - (float)whole, before[CELLS + 3];
    for (int i = 0; i < BAND; i++) {
        int row = g->up ? BAND - 1 - i : i;
        const float *height = shade.height + (first + row) * CELLS;
        float *dark = shade.band + row * CELLS;
        before[0] = before[CELLS + 1] = before[CELLS + 2] = NOTHING; // outside
        memcpy(before + 1, shade.ray, sizeof shade.ray);
        const float *from = before + 1 + whole; // whole is -1, 0 or 1
        for (int x = 0; x < CELLS; x++) {
            dark[x] = from[x] + (from[x + 1] - from[x]) * part - g->drop;
            shade.ray[x] = dark[x] > height[x] ? dark[x] : height[x];
        }
    }
    gl.NamedBufferSubData(shade.buffer[1], first * CELLS * 4, sizeof shade.band, shade.band);
    clean(first, BAND);
    if ((shade.row += BAND) < CELLS)
        return;
    shade.clean = 1;
    GLuint buffer = shade.buffer[0], texture = shade.texture[0];
    shade.buffer[0] = shade.buffer[1], shade.texture[0] = shade.texture[1];
    shade.buffer[1] = buffer, shade.texture[1] = texture;
    shade.shown = (HzShade){.texture = shade.texture[0], .x = (float)g->x, .z = (float)g->z, .turned = g->turned};
    shade.phase = IDLE;
    shade.rested = 0;
}

void shade_update(const float *scene, int on)
{
    const float *eye = scene + 132, *sun = scene + 168;
    float length = sqrtf(sun[0] * sun[0] + sun[1] * sun[1] + sun[2] * sun[2]), height = length > 0 ? sun[1] / length : 0;
    shade.shown.strength = 0;
    if (!on || height < 0.03f || !prepare()) { // off, or night
        shade.phase = IDLE;
        shade.rested = REST;
        return;
    }
    if (shade.phase == GATHER)
        gather();
    else if (shade.phase == SWEEP)
        sweep();
    else if (!shade.shown.texture || ++shade.rested > REST)
        start(eye, (float[3]){sun[0] / length, height, sun[2] / length});
    if (shade.shown.texture)
        shade.shown.strength = fminf((height - 0.03f) / 0.09f, 1); // they come with the light of the morning
}

void shade_forget(void)
{
    shade.shown = (HzShade){0};
    shade.phase = IDLE;
}

HzShade hz_shade(void) { return hz.available == 1 && hz.mode && hz.started ? shade.shown : (HzShade){0}; }
