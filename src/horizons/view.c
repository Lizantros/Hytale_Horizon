// See view.h.
#include <math.h>
#include <string.h>
#include "horizons/native.h"
#include "horizons/pool.h"
#include "horizons/reach.h"
#include "horizons/view.h"

View view;
// The same nodes may have to serve for a few more pictures, while the camera turns and moves on.
static const float TURN = 0.15f, STEP = 3;
static int bare, bareNear; // chunks the game draws without the leaves known there, and the nearest

// Draws the surfels of a node from that kind on.
static void emit(const HwNode *n, const float lo[3], float side, int first)
{
    if (view.nodes == MAX_DRAWS)
        return;
    int32_t *o = view.node[view.nodes];
    o[0] = n->x * (32 << n->level) - view.x;
    o[1] = n->y * (32 << n->level);
    o[2] = n->z * (32 << n->level) - view.z;
    o[3] = 1 << n->level;
    int at = n->gpuAt, open = -1;
    for (int k = 0; k <= HV_KINDS; at += k < HV_KINDS ? n->gpuCount[k] : 0, k++) {
        // Faces that all turn their back to the camera are left out.
        int show = k >= first && k < HV_KINDS && n->gpuCount[k] &&
                   (k >= 6 || (k & 1 ? view.eye[k / 2] > lo[k / 2] - STEP : view.eye[k / 2] < lo[k / 2] + side + STEP));
        if (show && open < 0)
            open = at;
        if (!show && open >= 0 && (k == HV_KINDS || n->gpuCount[k])) {
            GLuint *c = view.command[view.commands++];
            c[0] = (GLuint)(at - open) * 6;
            c[1] = 1;
            c[2] = (GLuint)open * 6;
            c[3] = (GLuint)view.nodes;
            open = -1;
        }
    }
    view.nodes++;
}

static int visible(const float lo[3], float side)
{
    float c[4], e[4];
    for (int i = 0; i < 4; i++) {
        const float *m = view.vp + i;
        c[i] = m[12];
        e[i] = 0;
        for (int a = 0; a < 3; a++) {
            c[i] += m[a * 4] * (lo[a] + side / 2 - view.eye[a]);
            e[i] += fabsf(m[a * 4]) * (side / 2 + STEP);
        }
    }
    float turn = fmaxf(c[3], 0) * TURN;
    e[0] += turn;
    e[1] += turn;
    return c[3] + e[3] > 0 && fabsf(c[0]) - e[0] < c[3] + e[3] && fabsf(c[1]) - e[1] < c[3] + e[3];
}

static void visit(HwNode *n)
{
    float side = (float)(32 << n->level), lo[3] = {(float)n->x * side, (float)n->y * side, (float)n->z * side}, d = 0;
    for (int i = 0; i < 3; i++) {
        float gap = fmaxf(fmaxf(lo[i] - view.eye[i], view.eye[i] - lo[i] - side), 0);
        d += gap * gap;
    }
    d = sqrtf(d);
    if (d > (float)view.farRadius || !n->data.total)
        return;
    if (!n->level && !view.all && n->data.count[HV_LEAF] > 40 && native_has(n->x, n->y, n->z, view.eye) &&
        !native_has_models(n->x, n->y, n->z) && visible(lo, side))
        bareNear = bare++ && bareNear < (int)d ? bareNear : (int)d;
    float across = hypotf(fabsf(view.eye[0] - lo[0] - side / 2) + side / 2, fabsf(view.eye[2] - lo[2] - side / 2) + side / 2);
    if (!n->level && !view.all && native_inside(across) && native_has(n->x, n->y, n->z, view.eye)) {
        n->gpuUsed = hz.rendered;
        if (n->data.count[HV_WATER] && pool_resident(n) && visible(lo, side))
            emit(n, lo, side, HV_WATER);
        return; // Hytale's
    }
    // Close by the game shows all the ground there is.
    if (!n->level && !view.all && n->childMask & HW_MENDED && native_inside(across))
        return;
    if (n->level && n->childMask && d < (float)(view.base << (n->level - 1))) {
        int ready = 1;
        for (int i = 0; i < 8; i++)
            if (n->childMask >> i & 1)
                ready &= n->child[i] && (pool_resident(n->child[i]) || !n->child[i]->data.total);
        if (ready || !pool_resident(n)) {
            for (int i = 0; i < 8; i++)
                if (n->child[i])
                    visit(n->child[i]);
            return;
        }
    }
    if (pool_resident(n) && visible(lo, side))
        emit(n, lo, side, 0);
}

void view_choose(const float *scene, int height, int nativeRadius, int farRadius, int detail, int all)
{
    native_upload();
    if (!hw_try_lock()) {
        view.kept++;
        return;
    }
    view.kept = 0;
    pool_reclaim();
    view.vp = scene + 64;
    memcpy(view.eye, scene + 132, sizeof view.eye);
    view.nativeRadius = nativeRadius;
    view.farRadius = farRadius;
    // A block covers about three pixels where blocks give way to groups of eight.
    view.base = (int)(fmaxf(128, fminf(320, (float)height * 0.22f)) * (float)detail / 100);
    view.all = all;
    view.nodes = view.commands = bare = 0;
    view.x = (int)floorf(view.eye[0] / 32) * 32 - WINDOW * 16;
    view.z = (int)floorf(view.eye[2] / 32) * 32 - WINDOW * 16;
    pool_begin();
    for (HwNode *n = hw_nodes(HW_TOP); n; n = n->next)
        visit(n);
    pool_evict();
    reach_update();
    hw_unlock();
    native_bare(bare >= 3 ? (float)bareNear : 0); // fewer may only be on their way to the graphics card
    if (bare && hz.rendered % 3000 == 0)
        hz.log("horizons: Hytale leaves out the leaves of %d chunks, the nearest %d blocks away", bare, bareNear);
    if (hz.plain)
        return;
    gl.NamedBufferSubData(hz.buffer[NODES], 0, view.nodes * 16, view.node);
    gl.NamedBufferSubData(hz.buffer[COMMANDS], 0, view.commands * 16, view.command);
}
