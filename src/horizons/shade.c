// See shade.h.
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "core/clock.h"
#include "core/log.h"
#include "horizons/shade.h"
#include "horizons/terrain.h"

// A cell is as large as a voxel of a node of this level: 2 blocks near the camera, and 8 for the 4,096 blocks
// to each side of it.
enum { CELLS = 1024 };
static const int LEVEL[HZ_MAPS] = {[HZ_NEAR] = 1, [HZ_FAR] = 3};
enum { BAND = 32 };  // rows made and sent with one picture
enum { DENSE = 96 }; // coverage from which leaves cast a shadow
enum { UNSEEN = 255 };
static const double GATHERING = 0.0001; // seconds for each picture
static const double REST = 2;           // seconds between two maps: the sun moves slowly
static const float NOTHING = -1e6f;     // height where no terrain is known

// Rows lie across the way to the sun, more or less: of x, or of z when `turned`.
typedef struct {
    int level, x, z, turned, up; // origin in blocks; up: the sun is towards the higher rows
    float aside, drop;    // from one row to the next towards the sun: cells to the side, blocks that its ray climbs
} Ground;

static struct {
    enum { IDLE, GATHER, SWEEP } phase;
    int which; // of the maps is made
    Ground ground;
    float *height;  // of the terrain
    uint8_t *level; // of the node that it comes from
    int clean;      // nothing is in them yet
    int bucket, row; // how far each phase is
    float ray[CELLS]; // height of the lowest ray of the sun that passes over all before it
    float band[BAND * CELLS];
    GLuint buffer, texture; // two places for each map: the one shown, and the next one
    HzShade shown;
    double rested; // when the last one was done
    int refused; // not on this computer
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
    if (shade.height || shade.refused)
        return !shade.refused;
    GLint most = 0;
    gl.GetIntegerv(GL_MAX_TEXTURE_BUFFER_SIZE, &most);
    if (most < 2 * HZ_MAPS * CELLS * CELLS) {
        hz.log(PROBLEM "horizons: no shadows, this driver reads only %d cells of a buffer", most);
        shade.refused = 1;
        return 0;
    }
    shade.height = malloc(CELLS * CELLS * sizeof *shade.height);
    shade.level = malloc(CELLS * CELLS);
    if (!shade.height || !shade.level) {
        free(shade.height);
        free(shade.level);
        shade.height = NULL;
        return 0;
    }
    gl.CreateBuffers(1, &shade.buffer);
    gl.CreateTextures(GL_TEXTURE_BUFFER, 1, &shade.texture);
    gl.NamedBufferStorage(shade.buffer, 2 * HZ_MAPS * CELLS * CELLS * 4, NULL, GL_DYNAMIC_STORAGE_BIT);
    gl.TextureBuffer(shade.texture, GL_R32F, shade.buffer);
    shade_forget();
    return 1;
}

static void start(const float *eye, const float *sun)
{
    float flat = hypotf(sun[0], sun[2]);
    Ground *g = &shade.ground;
    g->level = LEVEL[shade.which];
    g->x = (int)floorf(eye[0] / 32) * 32 - (CELLS << g->level) / 2;
    g->z = (int)floorf(eye[2] / 32) * 32 - (CELLS << g->level) / 2;
    g->turned = fabsf(sun[2]) < fabsf(sun[0]);
    float along = g->turned ? sun[0] : sun[2], across = g->turned ? sun[2] : sun[0];
    if (flat < 0.001f)
        along = flat = 0.001f, across = 0; // right above
    g->up = along > 0;
    g->aside = across / fabsf(along);
    g->drop = (float)(1 << g->level) * sun[1] / fabsf(along);
    if (!shade.clean)
        clean(0, CELLS); // the last time it did not get to the end
    shade.clean = 0;
    shade.bucket = shade.row = 0;
    shade.phase = GATHER;
}

// How much of its voxel something fills that stops the sun, from the bottom: ground and crowns do. 0 for the rest.
static float filled(const HvSurfel *s, int finest)
{
    if (hv_kind(s) == HV_YP)
        return 1 - (float)hv_sunk(s, finest) / 255;
    uint32_t normal = s->place >> 22, coverage = s->color >> 24;
    return normal == HV_POST || normal == HV_LOW || coverage < DENSE ? 0 : (float)coverage / 255;
}

// The highest place of each cell, from the finest node that knows it.
static void gather_node(const HwNode *n)
{
    const Ground *g = &shade.ground;
    int size = 1 << (n->level - g->level), x0 = n->x * 32 * size - (g->x >> g->level), z0 = n->z * 32 * size - (g->z >> g->level);
    if (x0 >= CELLS || z0 >= CELLS || x0 + 32 * size <= 0 || z0 + 32 * size <= 0)
        return;
    int first = n->data.count[HV_XN] + n->data.count[HV_XP] + n->data.count[HV_YN];
    int sides = n->data.count[HV_ZN] + n->data.count[HV_ZP], ground = first + n->data.count[HV_YP];
    int last = ground + sides + n->data.count[HV_LEAF];
    for (int i = first; i < last; i++) {
        if (i == ground && (i += sides) == last)
            break;
        const HvSurfel *s = &n->data.surfels[i];
        int x = x0 + hv_x(s) * size, z = z0 + hv_z(s) * size;
        float part = filled(s, !n->level);
        if (x < 0 || z < 0 || x + size > CELLS || z + size > CELLS || part <= 0)
            continue;
        float top = ((float)(n->y * 32 + hv_y(s)) + part) * (float)(1 << n->level);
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
            if (n->level >= shade.ground.level)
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
    int shown = shade.shown.map[shade.which].place, next = shown == 2 * shade.which ? shown + 1 : 2 * shade.which;
    gl.NamedBufferSubData(shade.buffer, (next * CELLS + first) * CELLS * 4, sizeof shade.band, shade.band);
    clean(first, BAND);
    if ((shade.row += BAND) < CELLS)
        return;
    shade.clean = 1;
    shade.shown.texture = shade.texture;
    shade.shown.map[shade.which].x = (float)g->x, shade.shown.map[shade.which].z = (float)g->z;
    shade.shown.map[shade.which].turned = g->turned, shade.shown.map[shade.which].place = next;
    shade.which = !shade.which;
    shade.phase = IDLE;
    shade.rested = seconds();
}

void shade_update(const float *scene, int on)
{
    const float *eye = scene + 132, *sun = scene + 168;
    float length = sqrtf(sun[0] * sun[0] + sun[1] * sun[1] + sun[2] * sun[2]), height = length > 0 ? sun[1] / length : 0;
    shade.shown.strength = 0;
    if (!on || height < 0.03f || !prepare()) { // off, or night
        shade.phase = IDLE;
        shade.rested = 0;
        return;
    }
    if (shade.phase == GATHER)
        gather();
    else if (shade.phase == SWEEP)
        sweep();
    else if (shade.shown.map[shade.which].place < 0 || hz.eager || seconds() - shade.rested > REST)
        start(eye, (float[3]){sun[0] / length, height, sun[2] / length});
    if (shade.shown.texture)
        shade.shown.strength = fminf((height - 0.03f) / 0.09f, 1); // they come with the light of the morning
}

void shade_forget(void)
{
    shade.shown = (HzShade){.map = {{.place = -1}, {.place = -1}}};
    shade.which = HZ_FAR; // the most to see, and the first to be done
    shade.phase = IDLE;
}

HzShade hz_shade(void) { return hz.available == 1 && hz.mode && hz.started ? shade.shown : (HzShade){0}; }
