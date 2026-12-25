// See gaps.h.
#include "horizons/gaps.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

enum { NODES_UP = 10, LARGEST = 40000, SMOOTH = 40, STEEPEST = 64 }; // nodes in height, blocks of one gap, rounds, blocks of one side
enum { DEEPEST = 128, SHELF = 16, SOFTEN = 8 }; // of the ground under water: blocks of one side, how deep a guess goes, rounds

// A column of blocks: height of its ground, color and sky light.
typedef struct {
    float height, rgb[3], sky;
} Ground;
enum { UNKNOWN, KNOWN, OUTSIDE, GAP, EDGE, FILLED };

typedef struct {
    int wide, cells;
    uint8_t *state;
    Ground *ground, *next;
    int *queue;
    int16_t *water;     // height of its surface, 0 for none
    uint8_t *bed;       // what is known of the ground below that, which is in `floor`
    Ground *floor;
    uint16_t *recorded; // for each node of the area, which of those above it have something real
} Field;
enum { NO_BED, SEEN, WAITS, MADE };

static int recorded(const Field *f, int at, int height) // whether the game has shown the chunk with that block
{
    const int node = at / f->wide / HV_SIDE * (f->wide / HV_SIDE) + at % f->wide / HV_SIDE;
    return height >= 0 && height < NODES_UP * HV_SIDE && f->recorded[node] >> (height >> 5) & 1;
}

// The place to the west, east, north or south; at the end of the area, the place itself.
static int beside(const Field *f, int at, int way)
{
    int o = way == 0 ? at - 1 : way == 1 ? at + 1 : way == 2 ? at - f->wide : at + f->wide;
    return o >= 0 && o < f->cells ? o : at;
}

// Water has no color for the ground, which lies a little below it.
static void look(Field *f, const HvNode *n, int nodeX, int nodeY, int nodeZ)
{
    for (int i = 0; n && i < n->total; i++) {
        const HvSurfel *s = &n->surfels[i];
        int kind = hv_kind(s), code = hv_effect(s);
        int water = kind == HV_WATER && code >= HV_WATER_FIRST && code <= HV_WATER_LAST;
        if (hv_guessed(s))
            continue;
        f->recorded[nodeZ * (f->wide / HV_SIDE) + nodeX] |= (uint16_t)(1u << nodeY);
        if (kind != HV_YP && !water)
            continue;
        int at = (nodeZ * HV_SIDE + hv_z(s)) * f->wide + nodeX * HV_SIDE + hv_x(s);
        float height = (float)(nodeY * HV_SIDE + hv_y(s) + (water ? -1 : 1));
        if (water) { // from below upwards: what lies above this surface is no bed
            f->water[at] = (int16_t)(height + 1);
            if (f->state[at] == KNOWN && f->ground[at].sky >= 0 && f->ground[at].height <= height + 1) {
                f->floor[at] = f->ground[at];
                f->bed[at] = SEEN;
            }
        }
        if (f->state[at] == KNOWN && f->ground[at].height >= height)
            continue;
        f->state[at] = KNOWN;
        f->ground[at] = (Ground){.height = height, .sky = water ? -1 : (float)(s->place >> 18 & 15)};
        for (int c = 0; c < 3; c++)
            f->ground[at].rgb[c] = (float)(hv_rgb(s) >> (c * 8) & 255);
    }
}

// Finds one gap from a place in it, and leaves its places in the queue. Those that go on to the end of what
// is looked at, or are very large, are land that was not explored.
static int measure(Field *f, int start)
{
    int count = 1, open = 0;
    f->queue[0] = start;
    f->state[start] = OUTSIDE;
    for (int head = 0; head < count; head++) {
        int at = f->queue[head], x = at % f->wide, z = at / f->wide;
        if (!x || !z || x == f->wide - 1 || z == f->wide - 1) {
            open = 1;
            continue;
        }
        for (int k = 0; k < 4; k++) {
            int o = beside(f, at, k);
            if (f->state[o] == UNKNOWN) {
                f->state[o] = OUTSIDE;
                f->queue[count++] = o;
            }
        }
    }
    return open || count > LARGEST ? 0 : count;
}

// From the edges inwards, ring by ring, then smooth.
static void fill(Field *f, int count)
{
    for (int i = 0; i < count; i++)
        f->state[f->queue[i]] = GAP;
    for (int left = count; left;) {
        for (int i = 0; i < count; i++) {
            int at = f->queue[i], heights = 0, colors = 0;
            if (f->state[at] != GAP)
                continue;
            Ground sum = {0};
            for (int k = 0; k < 9; k++) {
                int o = at + k % 3 - 1 + (k / 3 - 1) * f->wide;
                if (f->state[o] != KNOWN && f->state[o] != FILLED)
                    continue;
                const Ground *g = &f->ground[o];
                sum.height += g->height;
                heights++;
                if (g->sky < 0)
                    continue;
                sum.sky += g->sky;
                for (int c = 0; c < 3; c++)
                    sum.rgb[c] += g->rgb[c];
                colors++;
            }
            if (!heights)
                continue;
            Ground *to = &f->ground[at];
            *to = (Ground){.height = sum.height / (float)heights, .sky = colors ? sum.sky / (float)colors : -1};
            for (int c = 0; c < 3 && colors; c++)
                to->rgb[c] = sum.rgb[c] / (float)colors;
            f->state[at] = EDGE;
        }
        for (int i = 0; i < count; i++)
            if (f->state[f->queue[i]] == EDGE) {
                f->state[f->queue[i]] = FILLED;
                left--;
            }
    }
    for (int round = 0; round < SMOOTH; round++) {
        for (int i = 0; i < count; i++) {
            int at = f->queue[i];
            const Ground *g = f->ground;
            f->next[i] = g[at];
            float height = 0, rgb[3] = {0}, colors = 0;
            for (int k = 0; k < 4; k++) {
                const Ground *o = &g[beside(f, at, k)];
                height += o->height;
                if (o->sky < 0)
                    continue;
                for (int c = 0; c < 3; c++)
                    rgb[c] += o->rgb[c];
                colors++;
            }
            f->next[i].height = height / 4;
            for (int c = 0; c < 3 && colors > 0 && g[at].sky >= 0; c++)
                f->next[i].rgb[c] = rgb[c] / colors;
        }
        for (int i = 0; i < count; i++)
            f->ground[f->queue[i]] = f->next[i];
    }
}

// The ground there, below any water; NULL where it is not known.
static const Ground *bottom(const Field *f, int at)
{
    if (f->water[at])
        return f->bed[at] == SEEN || f->bed[at] == MADE ? &f->floor[at] : NULL;
    return f->state[at] == KNOWN || f->state[at] == FILLED ? &f->ground[at] : NULL;
}

// The ground under water that was only seen from above. One who dives would look through the land there. It goes on from
// the ground around it, and down from the shore, below all chunks of which the game has shown that it is not there.
static void sink(Field *f)
{
    int count = 0;
    for (int at = 0; at < f->cells; at++)
        for (int k = 0; f->water[at] && !f->bed[at] && k < 4; k++)
            if (bottom(f, beside(f, at, k))) {
                f->queue[count++] = at;
                f->bed[at] = WAITS;
            }
    for (int head = 0; head < count; head++) { // ring by ring
        const int at = f->queue[head];
        const float under = (float)f->water[at] - 1;
        Ground sum = {0};
        int known = 0;
        for (int k = 0; k < 4; k++) {
            const int o = beside(f, at, k);
            const Ground *g = bottom(f, o);
            if (!g && f->water[o] && !f->bed[o]) {
                f->queue[count++] = o;
                f->bed[o] = WAITS;
            }
            if (!g)
                continue;
            sum.height += fminf(g->height, under);
            sum.sky += g->sky;
            for (int c = 0; c < 3; c++)
                sum.rgb[c] += g->rgb[c];
            known++;
        }
        Ground *to = &f->floor[at];
        to->height = sum.height / (float)known;
        to->height -= under - to->height < SHELF ? 0.5f : 0;
        to->sky = sum.sky / (float)known;
        for (int c = 0; c < 3; c++)
            to->rgb[c] = sum.rgb[c] / (float)known;
        f->bed[at] = MADE;
    }
    for (int round = 0; round < SOFTEN; round++) // in place, which is good enough
        for (int i = 0; i < count; i++) {
            const int at = f->queue[i];
            float height = 0;
            for (int k = 0; k < 4; k++) {
                const Ground *g = bottom(f, beside(f, at, k));
                height += fminf(g ? g->height : f->floor[at].height, (float)f->water[at] - 1);
            }
            f->floor[at].height = height / 4;
        }
    for (int i = 0; i < count; i++) {
        const int at = f->queue[i];
        int height = (int)lroundf(f->floor[at].height);
        while (height > 0 && recorded(f, at, height - 1))
            height = (height - 1) & ~31;
        f->floor[at].height = (float)height;
        f->bed[at] = height > 0 ? MADE : WAITS;
    }
}

typedef struct {
    int y;
    HvSurfel surfel;
} Face;
typedef struct {
    Face *face;
    int count, capacity;
} Faces;

static void add(Faces *out, int x, int y, int z, int kind, const Ground *g)
{
    if (y < 0)
        return;
    if (out->count == out->capacity) {
        int capacity = out->capacity ? out->capacity * 2 : 2048;
        Face *grown = realloc(out->face, (size_t)capacity * sizeof *grown);
        if (!grown)
            return;
        out->face = grown;
        out->capacity = capacity;
    }
    static const float plain[3] = {96, 104, 72}; // between lakes alone
    uint32_t color = 0x55u << 24;
    for (int c = 0; c < 3; c++)
        color |= (uint32_t)((g->sky < 0 ? plain[c] : g->rgb[c]) + 0.5f) << (c * 8);
    color &= ~HV_LIT; // the light of lamps comes later, see glow.h
    uint32_t sky = g->sky < 0 ? 15 : (uint32_t)(g->sky + 0.5f);
    out->face[out->count++] = (Face){y >> 5, {(uint32_t)(x | (y & 31) << 5 | z << 10 | kind << 15) | sky << 18 | HV_GUESS, color}};
}

static int by_node(const void *a, const void *b)
{
    const Face *x = a, *y = b;
    return x->y != y->y ? x->y - y->y : (x->surfel.place > y->surfel.place) - (x->surfel.place < y->surfel.place);
}

// The faces of a place under water, and the sides of what was seen: of a cliff that goes on down there one often only
// knows the top.
static void add_bed(const Field *f, Faces *out, int at)
{
    static const int kind[4] = {HV_XN, HV_XP, HV_ZN, HV_ZP};
    const Ground *g = bottom(f, at);
    const int x = at % f->wide & 31, z = at / f->wide & 31, top = g ? (int)lroundf(g->height) : 0;
    if (!g || g->sky < 0)
        return;
    if (f->bed[at] == MADE)
        add(out, x, top - 1, z, HV_YP, g);
    for (int k = 0; k < 4; k++) {
        const int o = beside(f, at, k), surface = f->water[o];
        const Ground *low = surface ? bottom(f, o) : NULL;
        if (!low)
            continue;
        for (int y = (top < surface ? top : surface) - 1, end = y - DEEPEST; y >= (int)lroundf(low->height) && y > end; y--)
            if (!recorded(f, at, y))
                add(out, x, y, z, kind[k], g);
    }
}

static int measure_water(const Field *f, int nodeX, int nodeZ, HmWater *out)
{
    int any = 0;
    for (int c = 0; c < HV_SIDE * HV_SIDE; c++) {
        const int at = (nodeZ * HV_SIDE + (c >> 5)) * f->wide + nodeX * HV_SIDE + (c & 31);
        const Ground *g = f->water[at] ? bottom(f, at) : NULL;
        out->surface[c] = f->water[at];
        out->depth[c] = (uint8_t)(g ? hv_depth_of((float)f->water[at] + 1 - g->height) : 0);
        any |= f->water[at];
    }
    return any;
}

static int height_at(const Field *f, int at) { return (int)lroundf(f->ground[at].height); }

void hm_fill(int x, int z, int side, const HvNode *(*node)(int, int, int), void (*put)(int, int, int, const HvSurfel *, int),
             void (*sound)(int, int, const HmWater *))
{
    int nodes = side + 2 * HM_MARGIN;
    Field f = {.wide = nodes * HV_SIDE, .cells = nodes * nodes * HV_SIDE * HV_SIDE};
    Faces faces = {0};
    HvSurfel *some = NULL;
    f.state = calloc((size_t)f.cells, 1);
    f.ground = calloc((size_t)f.cells, sizeof *f.ground);
    f.next = calloc(LARGEST, sizeof *f.next);
    f.queue = calloc((size_t)f.cells, sizeof *f.queue);
    f.water = calloc((size_t)f.cells, sizeof *f.water);
    f.bed = calloc((size_t)f.cells, 1);
    f.floor = calloc((size_t)f.cells, sizeof *f.floor);
    f.recorded = calloc((size_t)(nodes * nodes), sizeof *f.recorded);
    if (!f.state || !f.ground || !f.next || !f.queue || !f.water || !f.bed || !f.floor || !f.recorded)
        goto done;
    x -= HM_MARGIN;
    z -= HM_MARGIN;
    for (int i = 0; i < nodes * nodes; i++)
        for (int y = 0; y < NODES_UP; y++)
            look(&f, node(x + i % nodes, y, z + i / nodes), i % nodes, y, i / nodes);
    for (int i = 0; i < f.cells; i++) {
        int count = f.state[i] == UNKNOWN ? measure(&f, i) : 0;
        if (count)
            fill(&f, count);
    }
    sink(&f);
    for (int i = 0; i < nodes * nodes; i++) {
        const int within = i % nodes >= HM_MARGIN && i % nodes < HM_MARGIN + side && i / nodes >= HM_MARGIN && i / nodes < HM_MARGIN + side;
        int land = 0;
        HmWater water;
        if (within && sound && measure_water(&f, i % nodes, i / nodes, &water))
            sound(x + i % nodes, z + i / nodes, &water);
        faces.count = 0;
        for (int c = 0; c < HV_SIDE * HV_SIDE; c++) {
            int a = c & 31, b = c >> 5, at = (i / nodes * HV_SIDE + b) * f.wide + i % nodes * HV_SIDE + a;
            add_bed(&f, &faces, at);
            if (f.state[at] != FILLED)
                continue;
            land = 1;
            int top = height_at(&f, at);
            add(&faces, a, top - 1, b, HV_YP, &f.ground[at]);
            static const int kind[4] = {HV_XN, HV_XP, HV_ZN, HV_ZP};
            for (int k = 0; k < 4; k++)
                for (int y = top - 1; y >= height_at(&f, beside(&f, at, k)) && y >= top - STEEPEST; y--)
                    add(&faces, a, y, b, kind[k], &f.ground[at]);
        }
        if (!faces.count || (!land && !within)) // the ground under water is only good away from the end of the area
            continue;
        qsort(faces.face, (size_t)faces.count, sizeof *faces.face, by_node);
        HvSurfel *grown = realloc(some, (size_t)faces.count * sizeof *some);
        if (!grown)
            break;
        some = grown;
        for (int from = 0, to = 0; from < faces.count; from = to) {
            for (; to < faces.count && faces.face[to].y == faces.face[from].y; to++)
                some[to - from] = faces.face[to].surfel;
            put(x + i % nodes, faces.face[from].y, z + i / nodes, some, to - from);
        }
    }
done:
    free(some);
    free(faces.face);
    free(f.state);
    free(f.ground);
    free(f.next);
    free(f.queue);
    free(f.water);
    free(f.bed);
    free(f.floor);
    free(f.recorded);
}
