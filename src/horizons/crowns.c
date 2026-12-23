// See crowns.h.
#include "horizons/crowns.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

// Around a chunk lies a margin of its neighbours.
enum { REACH = HC_REACH, SIDE = HV_SIDE, WIDE = SIDE + 2 * REACH, KEYS = 1 << 15, ENOUGH = 600 };
// Where on a tree a piece of wood is: 0 for tips and branches, else so many blocks below the top of its
// trunk, up to TRUNK.
enum { BRANCH, TRUNK = 8, PARTS };

// What lies around the wood of one color, for each distance.
typedef struct {
    int cells[PARTS][REACH], leaves[PARTS][REACH], seen;
    int known; // 0, or how many were known with this one
    float color[3];
    int colors;
} Kind;
static Kind kinds[KEYS];
static int kindsKnown;

typedef struct {
    uint8_t filled[WIDE][WIDE][WIDE]; // z, y, x: a block
    uint16_t wood[WIDE][WIDE][WIDE];  // its key and 1, for blocks open on four sides or more
    uint8_t near[WIDE][WIDE][WIDE];   // square of the distance to the nearest wood, and which it is
    uint8_t part[WIDE][WIDE][WIDE];
    uint16_t key[WIDE][WIDE][WIDE];
    int woods;
} Grid;
static Grid grid;

void hc_forget(void)
{
    memset(kinds, 0, sizeof kinds);
    kindsKnown = 0;
}

static int is_block(const HvSurfel *s) { return hv_kind(s) < HV_LEAF && !(s->place >> 22 & 1); }

typedef struct {
    int sum[3];
    uint8_t faces, sides;
} Look;

static void look_at(const HvNode *node, Look look[SIDE * SIDE * SIDE])
{
    memset(look, 0, sizeof(Look) * SIDE * SIDE * SIDE);
    for (int i = 0; i < node->total; i++) {
        const HvSurfel *s = &node->surfels[i];
        if (!is_block(s))
            continue;
        Look *l = &look[s->place & 0x7fff];
        l->faces++;
        if (hv_kind(s) / 2 == 1)
            continue; // the ends of a trunk have another color
        l->sides++;
        for (int c = 0; c < 3; c++)
            l->sum[c] += s->color >> (c * 8) & 255;
    }
}

static int key_of(const Look *l)
{
    int key = 0;
    for (int c = 0; c < 3; c++)
        key |= l->sum[c] / l->sides >> 3 << (c * 5);
    return key;
}

static Look look[SIDE * SIDE * SIDE];

// Puts a chunk into the grid, `side` chunks from its middle.
static void put(const HvNode *node, const int side[3])
{
    look_at(node, look);
    for (int i = 0; i < SIDE * SIDE * SIDE; i++) {
        int x = (i & 31) + side[0] * SIDE + REACH, y = (i >> 5 & 31) + side[1] * SIDE + REACH, z = (i >> 10) + side[2] * SIDE + REACH;
        if (!look[i].faces || x < 0 || y < 0 || z < 0 || x >= WIDE || y >= WIDE || z >= WIDE)
            continue;
        grid.filled[z][y][x] = 1;
        if (look[i].faces >= 4 && look[i].sides >= 2) {
            grid.wood[z][y][x] = (uint16_t)(key_of(&look[i]) + 1);
            grid.woods++;
        }
    }
}

static int part_of(int x, int y, int z)
{
    if (y == WIDE - 1 || !grid.filled[z][y + 1][x])
        return BRANCH;
    int up = 1;
    while (up < TRUNK && y + up + 1 < WIDE && grid.filled[z][y + up + 1][x])
        up++;
    return y + up + 1 < WIDE ? up : TRUNK;
}

// For each place around, the nearest wood.
static void spread(void)
{
    memset(grid.near, 255, sizeof grid.near);
    for (int z = 0; z < WIDE; z++)
        for (int y = 0; y < WIDE; y++)
            for (int x = 0; x < WIDE; x++) {
                if (!grid.wood[z][y][x])
                    continue;
                int part = part_of(x, y, z), key = grid.wood[z][y][x] - 1;
                for (int c = z < REACH ? 0 : z - REACH; c <= z + REACH && c < WIDE; c++)
                    for (int b = y < REACH ? 0 : y - REACH; b <= y + REACH && b < WIDE; b++)
                        for (int a = x < REACH ? 0 : x - REACH; a <= x + REACH && a < WIDE; a++) {
                            int d = (a - x) * (a - x) + (b - y) * (b - y) + (c - z) * (c - z);
                            if (d > REACH * REACH || d >= grid.near[c][b][a])
                                continue;
                            grid.near[c][b][a] = (uint8_t)d;
                            grid.part[c][b][a] = (uint8_t)part;
                            grid.key[c][b][a] = (uint16_t)key;
                        }
            }
}

static int ring(int square) { return (int)ceilf(sqrtf((float)square)) - 1; }

static void clear(void)
{
    memset(grid.filled, 0, sizeof grid.filled);
    memset(grid.wood, 0, sizeof grid.wood);
    grid.woods = 0;
}

int hc_learn(const HvNode *node)
{
    static uint32_t leaves[SIDE * SIDE * SIDE]; // color, and 1 above it
    static const int here[3] = {0, 0, 0};
    clear();
    put(node, here);
    if (!grid.woods)
        return kindsKnown;
    memset(leaves, 0, sizeof leaves);
    for (int i = node->total - 1; i >= 0; i--) {
        const HvSurfel *s = &node->surfels[i];
        if (hv_kind(s) == HV_LEAF && s->place >> 22 < HV_LOW && s->color >> 24 > HV_PLANT)
            leaves[s->place & 0x7fff] = (s->color & 0xffffff) | 1u << 24;
    }
    spread();
    // Leaves deep inside a crown were left out when it was recorded: these places say nothing, and are
    // those that have leaves on all sides.
    for (int i = 0; i < SIDE * SIDE * SIDE; i++) {
        int x = (i & 31) + REACH, y = (i >> 5 & 31) + REACH, z = (i >> 10) + REACH, near = grid.near[z][y][x];
        if (near == 255 || !near || grid.filled[z][y][x])
            continue;
        int p[3] = {i & 31, i >> 5 & 31, i >> 10}, around = 0;
        for (int k = 0; k < 6 && !leaves[i]; k++) {
            int n[3] = {p[0], p[1], p[2]};
            n[k / 2] += k & 1 ? 1 : -1;
            if ((n[0] | n[1] | n[2]) & ~31)
                continue;
            around += leaves[n[0] | n[1] << 5 | n[2] << 10] || grid.filled[n[2] + REACH][n[1] + REACH][n[0] + REACH];
        }
        if (around >= 4)
            continue;
        Kind *k = &kinds[grid.key[z][y][x]];
        int part = grid.part[z][y][x], far = ring(near);
        k->cells[part][far]++;
        k->seen++;
        if (leaves[i]) {
            k->leaves[part][far]++;
            for (int c = 0; c < 3; c++)
                k->color[c] += (float)(leaves[i] >> (c * 8) & 255);
            k->colors++;
        }
        if (!k->known && k->seen >= ENOUGH)
            k->known = ++kindsKnown;
    }
    return kindsKnown;
}

int hc_reaches(const HvNode *node, int since)
{
    int reached = 0;
    look_at(node, look);
    for (int i = 0; i < SIDE * SIDE * SIDE; i++) {
        if (look[i].faces < 4 || look[i].sides < 2)
            continue;
        const Kind *k = &kinds[key_of(&look[i])];
        if (k->known <= since || !k->colors)
            continue;
        int p[3] = {i & 31, i >> 5 & 31, i >> 10}, from[3], to[3];
        for (int c = 0; c < 3; c++) {
            from[c] = p[c] < REACH ? 0 : 1;
            to[c] = p[c] >= SIDE - REACH ? 2 : 1;
        }
        for (int z = from[2]; z <= to[2]; z++)
            for (int y = from[1]; y <= to[1]; y++)
                for (int x = from[0]; x <= to[0]; x++)
                    reached |= 1 << (x + 3 * y + 9 * z);
    }
    return reached;
}

int hc_grow(HvNode *out, const HvNode *const near[27])
{
    static uint32_t leaves[SIDE * SIDE * SIDE];
    clear();
    for (int i = 0; i < 27; i++)
        if (near[i])
            put(near[i], (int[3]){i % 3 - 1, i / 3 % 3 - 1, i / 9 - 1});
    if (!grid.woods)
        return 0;
    spread();
    int any = 0;
    memset(leaves, 0, sizeof leaves);
    for (int i = 0; i < SIDE * SIDE * SIDE; i++) {
        int x = (i & 31) + REACH, y = (i >> 5 & 31) + REACH, z = (i >> 10) + REACH, d = grid.near[z][y][x];
        if (d == 255 || !d || grid.filled[z][y][x])
            continue;
        const Kind *k = &kinds[grid.key[z][y][x]];
        int part = grid.part[z][y][x], far = ring(d);
        if (!k->known || !k->colors || k->cells[part][far] < 20)
            continue;
        // Ragged where leaves are neither rare nor certain, and the same each time.
        uint32_t h = (uint32_t)i * 2654435761u;
        h = (h ^ h >> 15) * 0x85ebca6bu;
        float share = (float)k->leaves[part][far] / (float)k->cells[part][far];
        if (share < 0.25f + 0.5f * (float)(h >> 16) / 65536)
            continue;
        uint32_t color = 1u << 24;
        for (int c = 0; c < 3; c++)
            color |= (uint32_t)(k->color[c] / (float)k->colors + 0.5f) << (c * 8);
        leaves[i] = color;
        any = 1;
    }
    static const HvNode nothing;
    return any && hv_crown(out, near[13] ? near[13] : &nothing, leaves);
}
