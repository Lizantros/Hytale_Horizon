// See horizon_lakes.h. Still water does not end in the air: where the open ground beside it is lower,
// there is water too, up to the shore. Only what lies under the sky counts, and a lake that would
// run into a place known to be dry is left alone.
#include <stdlib.h>
#include <string.h>
#include "horizon_lakes.h"

enum { NODES_UP = 10, DEPTH = 4, FEWEST = 16 }; // nodes in height, and below a surface; water worth following
enum { UNSEEN, WALL, WATER, DRY, LOW, NOWHERE, FLOODED }; // DRY: open, but the water of that node is known

typedef struct {
    const HvNode *(*node)(int, int, int);
    int x, z, side; // in nodes
    int height;     // of the surface, in blocks
    uint8_t *cell, *seen; // for each column; for each node
    HvSurfel *water;
    int *queue;
} Area;

static int is_water(const HvSurfel *s)
{
    int effect = (int)(s->place >> 22);
    return hv_kind(s) == HV_WATER && effect >= HV_WATER_FIRST && effect <= HV_WATER_LAST;
}

static int has_water(const HvNode *n)
{
    for (int i = n->total - n->count[HV_WATER]; i < n->total; i++)
        if (is_water(&n->surfels[i]))
            return 1;
    return 0;
}

static void look(Area *a, int nodeX, int nodeZ)
{
    int level = a->height >> 5, limit = a->height * 2 + 1;
    const HvNode *own = a->node(a->x + nodeX, level, a->z + nodeZ);
    int top[HV_SIDE * HV_SIDE], covered[HV_SIDE * HV_SIDE] = {0}; // twice the height of a face, 1 more when it looks up
    for (int i = 0; i < HV_SIDE * HV_SIDE; i++)
        top[i] = -1;
    for (int y = level - DEPTH < 0 ? 0 : level - DEPTH; own && y < NODES_UP; y++) {
        const HvNode *n = a->node(a->x + nodeX, y, a->z + nodeZ);
        for (int i = 0; n && i < n->total; i++) {
            const HvSurfel *s = &n->surfels[i];
            int kind = hv_kind(s), at = hv_x(s) | hv_z(s) << 5;
            if ((kind != HV_YN && kind != HV_YP) || s->place >> 22 & 1)
                continue;
            int face = (y * HV_SIDE + hv_y(s)) * 2 + (kind == HV_YP);
            if (face > limit)
                covered[at] = 1;
            else if (face > top[at])
                top[at] = face;
        }
    }
    int known = own && has_water(own), wide = a->side * HV_SIDE, first = nodeZ * HV_SIDE * wide + nodeX * HV_SIDE;
    for (int i = 0; i < HV_SIDE * HV_SIDE; i++) {
        int open = top[i] >= 0 && top[i] & 1 && top[i] < limit && !covered[i];
        a->cell[first + (i >> 5) * wide + (i & 31)] = (uint8_t)(!own ? NOWHERE : !open ? WALL : known ? DRY : LOW);
    }
    for (int i = own ? own->total - own->count[HV_WATER] : 0; own && i < own->total; i++) {
        const HvSurfel *s = &own->surfels[i];
        int at = first + hv_z(s) * wide + hv_x(s);
        if (!is_water(s) || hv_y(s) != (a->height & 31))
            continue;
        // Water in a cave says nothing about what is under the sky.
        a->cell[at] = covered[hv_x(s) | hv_z(s) << 5] ? WALL : WATER;
        a->water[at] = *s;
    }
}

static int cell(Area *a, int x, int z)
{
    int wide = a->side * HV_SIDE;
    if (x < 0 || z < 0 || x >= wide || z >= wide)
        return NOWHERE;
    uint8_t *seen = &a->seen[(z >> 5) * a->side + (x >> 5)];
    if (!*seen) {
        *seen = 1;
        look(a, x >> 5, z >> 5);
    }
    return a->cell[z * wide + x];
}

static const int stepX[4] = {1, -1, 0, 0}, stepZ[4] = {0, 0, 1, -1};

// Floods everything that hangs together with the low column. It dries again when it meets a dry one.
static void flood(Area *a, int x, int z)
{
    int wide = a->side * HV_SIDE, count = 0, dry = 0, shore = 0;
    a->queue[count++] = z * wide + x;
    a->cell[z * wide + x] = FLOODED;
    for (int i = 0; i < count; i++)
        for (int k = 0; k < 4; k++) {
            int nx = a->queue[i] % wide + stepX[k], nz = a->queue[i] / wide + stepZ[k], what = cell(a, nx, nz);
            dry |= what == DRY;
            if (what != LOW)
                continue;
            a->cell[nz * wide + nx] = FLOODED;
            a->queue[count++] = nz * wide + nx;
        }
    if (dry) {
        for (int i = 0; i < count; i++)
            a->cell[a->queue[i]] = WALL;
        return;
    }
    // The water takes after the nearest that is known.
    for (int i = 0; i < count; i++) {
        int at = a->queue[i];
        for (int k = 0; k < 4; k++) {
            int nx = at % wide + stepX[k], nz = at / wide + stepZ[k];
            if (cell(a, nx, nz) != WATER)
                continue;
            HvSurfel s = a->water[nz * wide + nx];
            s.place = (s.place & ~0x7fffu) | (uint32_t)(at % wide & 31) | (uint32_t)(a->height & 31) << 5 | (uint32_t)(at / wide & 31) << 10;
            a->water[at] = s;
            a->queue[i] = a->queue[shore];
            a->queue[shore++] = at;
            break;
        }
    }
    for (int i = 0; i < shore; i++)
        a->cell[a->queue[i]] = WATER;
    for (int i = 0; i < shore; i++) // now a queue of its own: all others are reached from the shore
        for (int k = 0; k < 4; k++) {
            int at = a->queue[i], nx = at % wide + stepX[k], nz = at / wide + stepZ[k], to = nz * wide + nx;
            if (cell(a, nx, nz) != FLOODED)
                continue;
            a->water[to] = a->water[at];
            a->water[to].place = (a->water[at].place & ~0x7c1fu) | (uint32_t)(nx & 31) | (uint32_t)(nz & 31) << 10;
            a->cell[to] = WATER;
            a->queue[shore++] = to;
        }
}

static int is_dry_node(const HvNode *n) { return n && !has_water(n); }

// Whether this node has a surface at that height, wide enough, beside a node without water.
static int worth(const Area *a, const HvNode *n, int x, int y, int z, int height)
{
    int count = 0;
    for (int i = n->total - n->count[HV_WATER]; i < n->total; i++)
        count += is_water(&n->surfels[i]) && hv_y(&n->surfels[i]) == height;
    for (int k = 0; count >= FEWEST && k < 4; k++)
        if (is_dry_node(a->node(x + stepX[k], y, z + stepZ[k])))
            return 1;
    return 0;
}

static void fill_height(Area *a, int x, int z, int side, void (*put)(int, int, int, const HvSurfel *, int))
{
    int wide = a->side * HV_SIDE;
    memset(a->seen, 0, (size_t)a->side * a->side);
    for (int i = 0; i < a->side * a->side; i++) {
        const HvNode *n = a->node(a->x + i % a->side, a->height >> 5, a->z + i / a->side);
        if (!n || !worth(a, n, a->x + i % a->side, a->height >> 5, a->z + i / a->side, a->height & 31))
            continue;
        for (int k = 0; k < HV_SIDE * HV_SIDE; k++) {
            int cx = i % a->side * HV_SIDE + (k & 31), cz = i / a->side * HV_SIDE + (k >> 5);
            if (cell(a, cx, cz) != WATER)
                continue;
            for (int d = 0; d < 4; d++)
                if (cell(a, cx + stepX[d], cz + stepZ[d]) == LOW)
                    flood(a, cx + stepX[d], cz + stepZ[d]);
        }
    }
    for (int i = 0; i < side * side; i++) {
        int nx = x + i % side, nz = z + i / side, lx = nx - a->x, lz = nz - a->z, count = 0;
        const HvNode *n = a->node(nx, a->height >> 5, nz);
        static HvSurfel water[HV_SIDE * HV_SIDE];
        if (!a->seen[lz * a->side + lx] || !is_dry_node(n))
            continue;
        for (int k = 0; k < HV_SIDE * HV_SIDE; k++) {
            int at = (lz * HV_SIDE + (k >> 5)) * wide + lx * HV_SIDE + (k & 31);
            if (a->cell[at] == WATER)
                water[count++] = a->water[at];
        }
        if (count)
            put(nx, a->height >> 5, nz, water, count);
    }
}

void hl_fill(int x, int z, int side, const HvNode *(*node)(int, int, int), void (*put)(int, int, int, const HvSurfel *, int))
{
    Area a = {.node = node, .x = x - HL_MARGIN, .z = z - HL_MARGIN, .side = side + 2 * HL_MARGIN};
    size_t cells = (size_t)a.side * a.side * HV_SIDE * HV_SIDE;
    a.cell = malloc(cells);
    a.seen = malloc((size_t)a.side * a.side);
    a.water = malloc(cells * sizeof *a.water);
    a.queue = malloc(cells * sizeof *a.queue);
    for (int height = 0; a.cell && a.seen && a.water && a.queue && height < NODES_UP * HV_SIDE; height++)
        for (int i = 0; i < a.side * a.side; i++) {
            int nx = a.x + i % a.side, nz = a.z + i / a.side;
            const HvNode *n = node(nx, height >> 5, nz);
            if (!n || !n->count[HV_WATER] || !worth(&a, n, nx, height >> 5, nz, height & 31))
                continue;
            a.height = height;
            fill_height(&a, x, z, side, put);
            break;
        }
    free(a.cell);
    free(a.seen);
    free(a.water);
    free(a.queue);
}
