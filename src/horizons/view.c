// See view.h.
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "core/clock.h"
#include "horizons/cull.h"
#include "horizons/native.h"
#include "horizons/pool.h"
#include "horizons/reach.h"
#include "horizons/view.h"

View view;
// The same nodes may have to serve for a few more pictures, while the camera turns and moves on.
static const float TURN = 0.15f, STEP = 3;
static const float MELT = 0.5f; // seconds for a level of detail to turn into the next

// The part of the pixels that a node may cover, out of all of them. While a node turns into its children
// they share its part, each pixel going to one of both.
enum { ALL = 64 }; // as in voxel.frag
typedef struct {
    float from, to;
} Part;
static GLuint distant[MAX_COMMANDS][5]; // commands of the nodes that are not near
static int distants;
static int bare, bareNear; // chunks the game draws without the leaves known there, and the nearest

// Draws the surfels of a node from that kind on.
static void emit(const HwNode *n, const float lo[3], float side, float distance, int first, Part part)
{
    int from = (int)(part.from * ALL + 0.5f), to = (int)(part.to * ALL + 0.5f);
    if (view.nodes == MAX_DRAWS || from == to)
        return;
    int32_t *o = view.node[view.nodes];
    o[0] = n->x * (32 << n->level) - view.x;
    o[1] = n->y * (32 << n->level);
    o[2] = n->z * (32 << n->level) - view.z;
    o[3] = 1 << n->level | (to - from == ALL ? 0 : from << 6 | to << 13);
    int at = n->gpuAt, open = -1, near = distance < 2 * (float)view.base, before = distants;
    for (int k = 0; k <= HV_KINDS; at += k < HV_KINDS ? n->gpuCount[k] : 0, k++) {
        // Faces that all turn their back to the camera are left out.
        int show = k >= first && k < HV_KINDS && n->gpuCount[k] &&
                   (k >= 6 || (k & 1 ? view.eye[k / 2] > lo[k / 2] - STEP : view.eye[k / 2] < lo[k / 2] + side + STEP));
        if (show && open < 0)
            open = at;
        if (!show && open >= 0 && (k == HV_KINDS || n->gpuCount[k])) {
            for (; open < at && view.commands + distants < MAX_COMMANDS; open += COMMAND_QUADS) {
                GLuint *c = near ? view.command[view.commands++] : distant[distants++];
                c[0] = (GLuint)(at - open < COMMAND_QUADS ? at - open : COMMAND_QUADS) * 6;
                c[1] = 1;
                c[2] = 0;
                c[3] = (GLuint)open * 4;
                c[4] = (GLuint)view.nodes;
            }
            open = -1;
        }
    }
    if (distants > before) {
        const float voxel = (float)(1 << n->level);
        for (int i = 0; i < 3; i++) { // plants reach a little beyond their voxels
            const float corner = i == 0 ? (float)o[0] : i == 1 ? (float)o[1] : (float)o[2];
            view.box[view.boxes].low[i] = corner + ((float)n->gpuLow[i] - 1) * voxel;
            view.box[view.boxes].high[i] = corner + ((float)n->gpuHigh[i] + 2) * voxel;
        }
        view.box[view.boxes].first = before;
        view.box[view.boxes++].count = distants - before;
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

static int children_ready(const HwNode *n)
{
    int ready = 1;
    for (int i = 0; i < 8; i++)
        if (n->childMask >> i & 1)
            ready &= n->child[i] && (pool_resident(n->child[i]) || !n->child[i]->data.total);
    return ready;
}

// How much of the children to draw instead of the node, on its way to what the distance asks for.
static float melt(HwNode *n, int split)
{
    int known = n->chosen == view.choice - 1; // else it was out of reach, and there is nothing to turn from
    n->chosen = view.choice;
    float finer = known ? n->finer + (split ? view.turn : -view.turn) : (float)split;
    finer = fmaxf(0, fminf(1, finer));
    if (finer > 0 && finer < 1 && !(pool_resident(n) && children_ready(n)))
        finer = (float)split; // only one of both is there
    return n->finer = finer;
}

static void visit(HwNode *n, Part part)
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
            emit(n, lo, side, d, HV_WATER, part);
        return; // Hytale's
    }
    // Close by the game shows all the ground there is.
    if (!n->level && !view.all && n->childMask & HW_MENDED && native_inside(across))
        return;
    float finer = 0;
    if (n->level && n->childMask)
        finer = melt(n, d < (float)(view.base << (n->level - 1)) && (children_ready(n) || !pool_resident(n)));
    float border = part.from + (part.to - part.from) * finer;
    if (finer > 0) {
        // Near ones first: what they hide then costs little.
        int nearest = 0;
        for (int i = 0; i < 3; i++)
            nearest |= (view.eye[i] > lo[i] + side / 2) << i;
        for (int i = 0; i < 8; i++)
            if (n->child[i ^ nearest])
                visit(n->child[i ^ nearest], (Part){part.from, border});
    }
    if (finer < 1 && pool_resident(n) && visible(lo, side))
        emit(n, lo, side, d, 0, (Part){border, part.to});
}

typedef struct {
    HwNode *node;
    float distance;
} Top;

static int nearer(const void *a, const void *b)
{
    float x = ((const Top *)a)->distance, y = ((const Top *)b)->distance;
    return (x > y) - (x < y);
}

// All the coarsest nodes, from the nearest to the farthest.
static void visit_all(void)
{
    enum { MOST = 1024 };
    static Top top[MOST];
    int count = 0;
    for (HwNode *n = hw_nodes(HW_TOP); n; n = n->next) {
        if (count == MOST) { // never mind their order
            visit(n, (Part){0, 1});
            continue;
        }
        float side = (float)(32 << HW_TOP), d = 0;
        const int at[3] = {n->x, n->y, n->z};
        for (int i = 0; i < 3; i++) {
            float gap = ((float)at[i] + 0.5f) * side - view.eye[i];
            d += gap * gap;
        }
        top[count++] = (Top){n, d};
    }
    qsort(top, (size_t)count, sizeof *top, nearer);
    for (int i = 0; i < count; i++)
        visit(top[i].node, (Part){0, 1});
}

static struct {
    float eye[3], lens[12];
    int height, nativeRadius, farRadius, all;
    unsigned visit;
    HzLooks looks;
    double at;
} last; // choice

// The nodes that the last picture was drawn with are right for this one too, unless something has moved or changed.
// Else a fast game would choose the same ones again hundreds of times a second.
static int still_right(const float *scene, int height, int nativeRadius, int farRadius, const HzLooks *looks, int all, double now)
{
    static const double LONGEST = 1.0 / 30;       // seconds
    static const float WALKED = 1, TURNED = 0.04f; // blocks; of the camera's axes and lens, less than TURN allows for
    int same = !hz.eager && !all && !last.all && now - last.at < LONGEST && last.visit == hz_visit() && last.height == height &&
               last.nativeRadius == nativeRadius && last.farRadius == farRadius && !memcmp(&last.looks, looks, sizeof last.looks) &&
               !pool_busy() && !native_lost();
    for (int i = 0; i < 3; i++)
        same &= fabsf(scene[132 + i] - last.eye[i]) < WALKED;
    for (int i = 0; i < 12; i++) // the rest is the place of the camera
        same &= fabsf(scene[64 + i] - last.lens[i]) < TURNED;
    if (same)
        return 1;
    memcpy(last.eye, scene + 132, sizeof last.eye);
    memcpy(last.lens, scene + 64, sizeof last.lens);
    last.height = height, last.nativeRadius = nativeRadius, last.farRadius = farRadius, last.all = all;
    last.looks = *looks, last.at = now, last.visit = hz_visit();
    return 0;
}

void view_choose(const float *scene, int height, int nativeRadius, int farRadius, const HzLooks *looks, int all)
{
    double now = seconds();
    native_upload();
    if (still_right(scene, height, nativeRadius, farRadius, looks, all, now))
        return;
    if (!hw_try_lock()) {
        view.kept++;
        last.at = 0;
        return;
    }
    view.kept = 0;
    pool_reclaim();
    view.vp = scene + 64;
    memcpy(view.eye, scene + 132, sizeof view.eye);
    view.nativeRadius = nativeRadius;
    view.farRadius = farRadius;
    // A block covers about three pixels where blocks give way to groups of eight.
    view.base = (int)(fmaxf(128, fminf(320, (float)height * 0.22f)) * (float)looks->detail / 100);
    static double turned;
    view.turn = looks->smooth ? (float)fmin(now - turned, 0.1) / MELT : 1; // a slow picture does not skip it
    turned = now;
    view.choice++;
    hz.health.chosen++;
    view.all = all;
    view.nodes = view.commands = view.boxes = distants = bare = 0;
    view.x = (int)floorf(view.eye[0] / 32) * 32 - WINDOW * 16;
    view.z = (int)floorf(view.eye[2] / 32) * 32 - WINDOW * 16;
    pool_begin();
    visit_all();
    view.near = view.commands;
    memcpy(view.command[view.near], distant, (size_t)distants * sizeof *distant);
    view.commands += distants;
    for (int i = 0; i < view.boxes; i++)
        view.box[i].first += view.near;
    pool_evict();
    reach_update();
    hw_unlock();
    native_note();
    native_bare(bare >= 3 ? (float)bareNear : 0); // fewer may only be on their way to the graphics card
    static int told; // the picture; not every one comes here
    if (bare && hz.rendered - told >= 3000) {
        told = hz.rendered;
        hz.log("horizons: Hytale leaves out the leaves of %d chunks, the nearest %d blocks away", bare, bareNear);
    }
    if (hz.plain)
        return;
    gl.NamedBufferSubData(hz.buffer[NODES], 0, view.nodes * 16, view.node);
    gl.NamedBufferSubData(hz.buffer[COMMANDS], 0, view.commands * (int)sizeof *view.command, view.command);
    cull_choose();
}
