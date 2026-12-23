// See falls.h. A liquid whose neighbour is open air shows its side there, down to the ground it stands on.
// The neighbour is air when the next thing below it is the top of something.
#include "horizons/falls.h"
#include <stdlib.h>
#include <string.h>

enum { UP = HV_SIDE / 2, DEEPEST = 128, KEPT = 64 }; // nodes above each other; blocks of one fall; nodes looked at last
enum { OTHER = 1 << 6, UNKNOWN = 0xff };             // the surface of a liquid or a model, beside a bit for each block face

typedef struct {
    const HvNode *of;
    int x, y, z;
    uint8_t cell[HV_SIDE * HV_SIDE * HV_SIDE];
} Faces;

typedef struct {
    const HvNode *(*node)(int, int, int);
    Faces *kept;
    HvSurfel *side; // for the chunks above each other
    int count, capacity;
} Falls;

static int is_liquid(const HvSurfel *s)
{
    int effect = (int)(s->place >> 22);
    return hv_kind(s) == HV_WATER && effect >= HV_WATER_FIRST && effect <= HV_WATER_LAST;
}

static int is_known(Falls *f, int x, int z)
{
    for (int y = 0; y < UP; y++)
        if (f->node(x, y, z))
            return 1;
    return 0;
}

// What is known of a block of the world.
static int look(Falls *f, int x, int y, int z)
{
    if (y < 0 || y >= UP * HV_SIDE)
        return UNKNOWN;
    int nx = x >> 5, ny = y >> 5, nz = z >> 5;
    Faces *k = &f->kept[((unsigned)nx * 5 + (unsigned)nz * 13 + (unsigned)ny) % KEPT];
    if (!k->of || k->x != nx || k->y != ny || k->z != nz) {
        static const HvNode air;
        k->of = f->node(nx, ny, nz);
        k->x = nx, k->y = ny, k->z = nz;
        if (!k->of) // chunks of air are not kept
            k->of = &air;
        memset(k->cell, k->of == &air && !is_known(f, nx, nz) ? UNKNOWN : 0, sizeof k->cell);
        for (int i = 0; i < k->of->total; i++) {
            const HvSurfel *s = &k->of->surfels[i];
            if (hv_kind(s) < HV_LEAF && !(s->place >> 22 & 1))
                k->cell[s->place & 0x7fff] |= (uint8_t)(1 << hv_kind(s));
            else if (is_liquid(s) || (hv_kind(s) < HV_LEAF && !hv_falls(s, 1)))
                k->cell[s->place & 0x7fff] |= OTHER;
        }
    }
    return k->cell[(x & 31) | (y & 31) << 5 | (z & 31) << 10];
}

static void add_side(Falls *f, const HvSurfel *top, int x, int y, int z, int face)
{
    if (f->count == f->capacity) {
        int capacity = f->capacity ? f->capacity * 2 : 1024;
        HvSurfel *grown = realloc(f->side, (size_t)capacity * sizeof *grown);
        if (!grown)
            return;
        f->side = grown;
        f->capacity = capacity;
    }
    // The height above 32 stands where the code of the face comes later.
    f->side[f->count++] = (HvSurfel){(uint32_t)((x & 31) | (y & 31) << 5 | (z & 31) << 10 | face << 15) | (top->place & 15u << 18) | (uint32_t)(y >> 5) << 22,
                                     (top->color & 0xffffff) | 0x55u << 24};
}

// How many blocks of liquid there are below a surface, itself with them.
static int depth_of(Falls *f, int x, int y, int z)
{
    for (int depth = 1; depth <= DEEPEST; depth++) {
        int below = look(f, x, y - depth, z);
        if (below == UNKNOWN)
            break;
        if (below)
            return depth;
    }
    return 1; // the ground is not known
}

// How far down there is only air, from this block on. Rock has no faces toward lava or toward more rock, so
// nothing at all is no sign of air, but the top of a block or of a liquid farther down is one.
static int air_below(Falls *f, int x, int y, int z)
{
    for (int depth = 0; depth <= DEEPEST; depth++) {
        int here = look(f, x, y - depth, z);
        if (here)
            return here != UNKNOWN && here & (OTHER | 1 << HV_YP) ? depth : 0;
    }
    return 0;
}

static void add_sides(Falls *f, const HvSurfel *top, int x, int y, int z)
{
    static const int stepX[4] = {-1, 1, 0, 0}, stepZ[4] = {0, 0, -1, 1}, face[4] = {HV_XN, HV_XP, HV_ZN, HV_ZP};
    int depth = 0;
    for (int k = 0; k < 4; k++) {
        int ox = x + stepX[k], oz = z + stepZ[k];
        int open = air_below(f, ox, y, oz);
        if (!open)
            continue;
        if (!depth)
            depth = depth_of(f, x, y, z);
        for (int down = 0; down < depth && down < open; down++)
            add_side(f, top, x, y - down, z, face[k]);
    }
}

void hs_fill(int x, int z, int side, const HvNode *(*node)(int, int, int), void (*put)(int, int, int, const HvSurfel *, int))
{
    Falls f = {.node = node, .kept = calloc(KEPT, sizeof *f.kept)};
    HvSurfel *one = NULL;
    for (int i = 0; f.kept && i < side * side; i++) {
        int nx = x + i % side, nz = z + i / side;
        f.count = 0;
        for (int y = 0; y < UP; y++) {
            const HvNode *n = node(nx, y, nz);
            for (int k = n ? n->total - n->count[HV_WATER] : 0; n && k < n->total; k++) {
                const HvSurfel *s = &n->surfels[k];
                if (is_liquid(s))
                    add_sides(&f, s, nx * 32 + hv_x(s), y * 32 + hv_y(s), nz * 32 + hv_z(s));
            }
        }
        HvSurfel *room = f.count ? realloc(one, (size_t)f.count * sizeof *one) : NULL;
        if (!room)
            continue;
        one = room;
        for (int y = 0; y < UP; y++) {
            int count = 0;
            for (int k = 0; k < f.count; k++)
                if ((int)(f.side[k].place >> 22) == y)
                    one[count++] = (HvSurfel){(f.side[k].place & ((1u << 22) - 1)) | HV_FALL, f.side[k].color};
            if (count)
                put(nx, y, nz, one, count);
        }
        for (int k = 0; k < KEPT; k++) // these nodes may have changed
            f.kept[k].of = NULL;
    }
    free(one);
    free(f.kept);
    free(f.side);
}
