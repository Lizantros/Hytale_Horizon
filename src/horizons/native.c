// See native.h.
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "core/clock.h"
#include "horizons/native.h"

static struct {
    uint32_t mask[MASK * MASK * MASK_HIGH / 32], models[MASK * MASK * MASK_HIGH / 32];
    uint32_t flowing[MASK * MASK * MASK_HIGH / 32], liquid[MASK * MASK * MASK_HIGH / 32]; // of this frame; as last seen
    uint32_t noted[MASK * MASK * MASK_HIGH / 32]; // see native_note
    // The farthest chunk for each direction: in this frame, eased, and the least of neighbours.
    float farthest[HZ_SECTORS], end[HZ_SECTORS], edge[HZ_SECTORS], nearestEdge;
    float bare;     // see native_bare, 0 for nowhere
    double updated; // when the edge was eased last
} native;

void native_begin(void)
{
    // Its water comes last, when this terrain is drawn already: that of the frame before counts, and
    // where nothing of the chunk was in view, what was known of it.
    for (size_t i = 0; i < sizeof native.liquid / 4; i++)
        native.liquid[i] = (native.liquid[i] & ~native.mask[i]) | native.flowing[i];
    memset(native.mask, 0, sizeof native.mask);
    memset(native.models, 0, sizeof native.models);
    memset(native.flowing, 0, sizeof native.flowing);
}

void native_reset(void)
{
    native_begin();
    memset(native.liquid, 0, sizeof native.liquid);
    memset(native.end, 0, sizeof native.end);
    memset(native.farthest, 0, sizeof native.farthest);
    native.bare = 0;
}

int native_bit(int x, int y, int z)
{
    return ((z & (MASK - 1)) * MASK + (x & (MASK - 1))) * MASK_HIGH + y;
}

void native_add(const int chunk[3], int kind, const float corner[3])
{
    int bit = native_bit(chunk[0], chunk[1], chunk[2]), inside = chunk[1] >= 0 && chunk[1] < MASK_HIGH;
    if (inside)
        (kind == HV_MESH_FLUIDS ? native.flowing : native.mask)[bit >> 5] |= 1u << (bit & 31);
    if (inside && kind == HV_MESH_MODELS)
        native.models[bit >> 5] |= 1u << (bit & 31);
    if (kind != HV_MESH_BLOCKS)
        return;
    float x = corner[0] + 16, z = corner[2] + 16;
    float *far = &native.farthest[(int)(((float)atan2(z, x) / 6.28318531f + 1) * HZ_SECTORS) % HZ_SECTORS];
    *far = fmaxf(*far, hypotf(x, z));
}

int native_has(int x, int y, int z, const float eye[3])
{
    int cx = (int)floorf(eye[0] / 32), cz = (int)floorf(eye[2] / 32), bit = native_bit(x, y, z);
    return abs(x - cx) < MASK / 2 && abs(z - cz) < MASK / 2 && y >= 0 && y < MASK_HIGH && native.mask[bit >> 5] >> (bit & 31) & 1;
}

int native_has_models(int x, int y, int z)
{
    int bit = native_bit(x, y, z);
    return native.models[bit >> 5] >> (bit & 31) & 1;
}

void native_upload(void)
{
    static uint32_t sent[2][MASK * MASK * MASK_HIGH / 32];
    static int first = 1;
    const uint32_t *now[2] = {native.mask, native.liquid};
    for (int i = 0; i < 2; i++) // in most pictures there is nothing new
        if (first || memcmp(sent[i], now[i], sizeof sent[i])) {
            memcpy(sent[i], now[i], sizeof sent[i]);
            gl.NamedBufferSubData(hz.buffer[NATIVE], i * (GLintptr)sizeof sent[i], sizeof sent[i], sent[i]);
        }
    first = 0;
}

void native_note(void)
{
    memcpy(native.noted, native.mask, sizeof native.noted);
}

int native_lost(void)
{
    uint32_t lost = 0;
    for (size_t i = 0; i < sizeof native.mask / 4; i++)
        lost |= native.noted[i] & ~native.mask[i];
    return lost != 0;
}

// A wall in front of the camera says nothing about where the terrain ends: come closer only slowly.
// By time and not by frame: with few frames the end of the game's terrain would show for long.
void native_update_edge(float nearRadius)
{
    double now = seconds();
    float passed = (float)fmin(now - native.updated, 0.25); // the first frame after a pause is no reason to jump
    float further = 1 - expf(-1.8f * passed), closer = 1 - expf(-0.6f * passed);
    native.updated = now;
    for (int i = 0; i < HZ_SECTORS; i++) {
        if (!native.farthest[i] && native.end[i])
            continue; // not in view
        float far = native.bare > 0 ? fminf(native.farthest[i], native.bare + 24) : native.farthest[i];
        float end = fminf(fmaxf(far, nearRadius * 0.6f), nearRadius * 1.5f);
        native.end[i] = native.end[i] ? native.end[i] + (end - native.end[i]) * (end > native.end[i] ? further : closer) : end;
    }
    memset(native.farthest, 0, sizeof native.farthest);
    native.nearestEdge = 1e9f;
    for (int i = 0; i < HZ_SECTORS; i++) {
        float a = native.end[(i + HZ_SECTORS - 1) % HZ_SECTORS], b = native.end[(i + 1) % HZ_SECTORS];
        native.edge[i] = fminf(native.end[i], fminf(a, b));
        native.nearestEdge = fminf(native.nearestEdge, native.edge[i]);
    }
}

void native_bare(float distance) { native.bare = distance; }
const float *native_edge(void) { return native.edge; }
int native_inside(float distance) { return distance < fminf(native.nearestEdge * FADE, native.nearestEdge - 48); }
