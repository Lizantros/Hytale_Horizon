// What must not get lost or go wrong between a mesh and the coarsest level.
#include "../src/horizons/crowns.h"
#include "../src/horizons/falls.h"
#include "../src/horizons/glow.h"
#include "../src/horizons/lakes.h"
#include "../src/horizons/gaps.h"
#include "../src/horizons/voxels.h"
#include "trees.h"
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static HvVertex vertex[16384];
static uint32_t indices[24576];
static int vertices, count;
static uint32_t lamp; // its light on the next cubes

static void cube(int x, int y, int z) // six faces of one block
{
    static const int8_t n[6][3] = {{-1, 0, 0}, {1, 0, 0}, {0, -1, 0}, {0, 1, 0}, {0, 0, -1}, {0, 0, 1}};
    for (int f = 0; f < 6; f++) {
        int axis = f / 2, u = (axis + 1) % 3, v = (axis + 2) % 3;
        for (int k = 0; k < 4; k++) {
            HvVertex *o = &vertex[vertices + k];
            int p[3] = {x, y, z};
            p[axis] += f & 1;
            p[u] += k == 1 || k == 2;
            p[v] += k >= 2;
            *o = (HvVertex){.uv = {(uint16_t)((k == 1 || k == 2) * 32), (uint16_t)((k >= 2) * 32), 0, 0}, .tint = 0xffffff, .light = 0xff000000u | lamp};
            for (int c = 0; c < 3; c++) {
                o->position[c] = (int16_t)(p[c] * 512);
                o->normal |= (uint32_t)(n[f][c] * 127 + 128) << (c * 8);
            }
        }
        static const int order[6] = {0, 1, 2, 0, 2, 3};
        for (int k = 0; k < 6; k++) indices[count++] = (uint32_t)(vertices + order[k]);
        vertices += 4;
    }
}

// Two nodes side by side: a basin at y 5 with a rim at y 20 all around, water at y 10 in the first.
static HvSurfel basin[2][32 * 32 * 2];
static HvNode basins[2];
static int poured;
static const HvNode *basin_node(int x, int y, int z) { return !y && !z && (x == 0 || x == 1) ? &basins[x] : NULL; }
static void pour(int x, int y, int z, const HvSurfel *water, int count)
{
    assert(x == 1 && !y && !z);
    for (int i = 0; i < count; i++)
        assert(hv_y(&water[i]) == 10 && hv_x(&water[i]) < 31 && hv_z(&water[i]) > 0 && hv_z(&water[i]) < 31 && water[i].color == 0xe0ffff00u);
    poured += count;
}

// Ground 3 by 3 nodes wide that climbs to the east, with a hole in the middle, or one open to the south.
static HvSurfel land[9][32 * 32];
static HvNode lands[9];
static int guessed[96][96], guesses, sides;
static int climb(int x) { return 40 + x / 4; }
static const HvNode *land_node(int x, int y, int z) { return y == 1 && x >= 0 && x < 3 && z >= 0 && z < 3 ? &lands[z * 3 + x] : NULL; }
static void lay(int fromX, int toX, int fromZ, int toZ)
{
    memset(lands, 0, sizeof lands);
    for (int i = 0; i < 96 * 96; i++) {
        int x = i % 96, z = i / 96, k = z / 32 * 3 + x / 32;
        if (x >= fromX && x < toX && z >= fromZ && z < toZ)
            continue;
        land[k][lands[k].total++] = (HvSurfel){(uint32_t)((x & 31) | (climb(x) - 33) << 5 | (z & 31) << 10 | HV_YP << 15 | 15 << 18), 0x55204060u};
        lands[k].surfels = land[k];
        lands[k].count[HV_YP]++;
    }
    memset(guessed, 0, sizeof guessed);
    guesses = sides = 0;
}
static void lay_guess(int x, int y, int z, const HvSurfel *ground, int count)
{
    for (int i = 0; i < count; i++) {
        const HvSurfel *s = &ground[i];
        assert(hv_guessed(s) && s->color == 0x55204060u && (s->place >> 18 & 15) == 15);
        if (hv_kind(s) != HV_YP) {
            sides++;
            continue;
        }
        guessed[z * 32 + hv_z(s)][x * 32 + hv_x(s)] = y * 32 + hv_y(s) + 1;
        guesses++;
    }
}

static void dig(int k, int water)
{
    int count = 0;
    basins[k] = (HvNode){.surfels = basin[k]};
    for (int i = 0; i < 32 * 32; i++) {
        int x = i & 31, z = i >> 5, rim = !z || z == 31 || x == (k ? 31 : 0);
        basin[k][count++] = (HvSurfel){(uint32_t)(x | (rim ? 20 : 5) << 5 | z << 10 | HV_YP << 15), 0};
    }
    basins[k].count[HV_YP] = count;
    for (int i = 0; i < 32 * 32; i++)
        if ((i & 31) && (i >> 5) && (i >> 5) != 31 && i % 32 < water)
            basin[k][count++] = (HvSurfel){(uint32_t)((i & 31) | 10 << 5 | (i >> 5) << 10 | HV_WATER << 15 | 15 << 18) | 19u << 22, 0xe0ffff00u};
    basins[k].count[HV_WATER] = count - basins[k].count[HV_YP];
    basins[k].total = count;
}

// The same as in voxels.c and voxel.vert.
static const int span[10][2] = {{0, 1}, {0, 2}, {0, 3}, {0, 4}, {1, 2}, {1, 3}, {1, 4}, {2, 3}, {2, 4}, {3, 4}};

// A cliff up to 40 in the first chunks and ground at 8 beside it, with lava over its edge at (31..32, z 4..5),
// and a pool in the ground.
static HvNode cliff_[2][2];
static int fallen_, wrong_;
static const HvNode *cliff_node(int x, int y, int z) { return z || x < 0 || x > 1 || y < 0 || y > 1 || !cliff_[x][y].total ? NULL : &cliff_[x][y]; }
static void cliff_put(int x, int y, int z, const HvSurfel *sides, int count)
{
    assert(!z);
    for (int i = 0; i < count; i++) {
        const HvSurfel *s = &sides[i];
        int height = y * 32 + hv_y(s);
        fallen_++;
        // It flows over the first column of the low land, in front of the cliff.
        wrong_ += !hv_falls(s, 1) || !hv_shines(s) || x != 1 || hv_x(s) != 0 || (hv_z(s) | 1) != 5 || height < 9 || height > 40 || (hv_kind(s) == HV_XN && height < 40);
    }
}
static void drop_water(void)
{
    static HvSurfel list[2][2][8192];
    int total[2][2] = {{0}};
#define PUT(X, Y, Z, KIND, CODE, COLOR) \
    (list[(X) >> 5][(Y) >> 5][total[(X) >> 5][(Y) >> 5]++] = (HvSurfel){(uint32_t)(((X) & 31) | ((Y) & 31) << 5 | (Z) << 10 | (KIND) << 15) | 15u << 18 | (uint32_t)(CODE) << 22, COLOR})
    for (int z = 0; z < 32; z++) {
        for (int x = 0; x < 32; x++) {
            PUT(x, 39, z, HV_YP, 0, 0x55808080u);
            if (x == 10 && z == 10) // a pool, with the walls of its shore below the surface
                continue;
            PUT(32 + x, 8, z, HV_YP, 0, 0x55808080u);
        }
        for (int y = 9; y < 40; y++)
            PUT(31, y, z, HV_XP, 0, 0x55808080u);
    }
    PUT(42, 7, 10, HV_YP, 0, 0x55808080u);
    PUT(41, 8, 10, HV_XP, 0, 0x55808080u), PUT(43, 8, 10, HV_XN, 0, 0x55808080u);
    PUT(42, 8, 9, HV_ZP, 0, 0x55808080u), PUT(42, 8, 11, HV_ZN, 0, 0x55808080u);
    for (int x = 0; x < 2; x++)
        for (int y = 0; y < 2; y++)
            for (int k = HV_XN; k < HV_WATER; k++)
                for (int i = 0; i < total[x][y]; i++)
                    cliff_[x][y].count[k] += hv_kind(&list[x][y][i]) == k;
#define LAVA 0xff070707u | 0x00608080u | HV_LIT
    PUT(42, 8, 10, HV_WATER, HV_LAVA, LAVA), cliff_[1][0].count[HV_WATER]++;
    for (int z = 4; z < 6; z++)
        PUT(32, 40, z, HV_WATER, HV_LAVA, LAVA), cliff_[1][1].count[HV_WATER]++;
    for (int x = 0; x < 2; x++)
        for (int y = 0; y < 2; y++)
            cliff_[x][y].surfels = list[x][y], cliff_[x][y].total = total[x][y];
    hs_fill(0, 0, 2, cliff_node, cliff_put);
    printf("%d sides for falls without any, %d of them wrong\n", fallen_, wrong_);
    // 32 high, 2 wide: the front, both ends, and the row above the edge of the cliff toward it.
    assert(fallen_ == 32 * 4 + 2 && !wrong_);
}

// A lake at y 60 in a plain of 70, 3 by 3 chunks. The game has shown the tops of the plain and the water, and the bed at
// y 20 in the first chunks along x, but neither the rest of it nor the cliffs. Chunks 2 up are recorded, 1 up is not.
static HvSurfel lake_[9][2][1024];
static HvNode lakes_[9][2];
static int bed_, walls_, bad_;
static int in_lake(int x, int z) { return x >= 8 && x < 88 && z >= 8 && z < 88; }
static const HvNode *lake_node(int x, int y, int z)
{
    if (x < 0 || x > 2 || z < 0 || z > 2) return NULL;
    const HvNode *n = &lakes_[z * 3 + x][y == 0];
    return (y == 0 || y == 2) && n->total ? n : NULL;
}
static int sounded_;
// The chunk in the west, whose bed is known 13 blocks above the bottom of the one below.
static void lake_sound(int x, int z, const HmWater *water)
{
    for (int i = 0; i < 32 * 32; i++)
        assert(!water->surface[i] == !in_lake(x * 32 + (i & 31), z * 32 + (i >> 5)) && !water->depth[i] == !water->surface[i]);
    sounded_ |= water->depth[16 * 32 + 31] > 0;
}

static void lake_put(int x, int y, int z, const HvSurfel *s, int count)
{
    for (int i = 0; i < count; i++) {
        const int atX = x * 32 + hv_x(&s[i]), atZ = z * 32 + hv_z(&s[i]), height = y * 32 + hv_y(&s[i]);
        bad_ += !hv_guessed(&s[i]) || y > 1 || (y == 0 && atX < 32); // only where nothing was recorded
        if (hv_kind(&s[i]) == HV_YP) bed_++, bad_ += !in_lake(atX, atZ) || atX < 32 || height > 63;
        else walls_ += !in_lake(atX, atZ);
    }
}
static void see_lake(void)
{
    for (int i = 0; i < 96 * 96; i++) {
        const int x = i % 96, z = i / 96, k = z / 32 * 3 + x / 32, water = in_lake(x, z), y = water ? 6 : 5;
        const uint32_t at = (uint32_t)((x & 31) | (z & 31) << 10) | 15u << 18;
        lake_[k][0][lakes_[k][0].total++] = (HvSurfel){at | (uint32_t)y << 5 | (uint32_t)(water ? HV_WATER : HV_YP) << 15 | (water ? 19u << 22 : 0), 0x55204060u};
        if (water && x < 32)
            lake_[k][1][lakes_[k][1].total++] = (HvSurfel){at | 19u << 5 | (uint32_t)HV_YP << 15, 0x55204060u};
    }
    for (int k = 0; k < 9; k++) lakes_[k][0].surfels = lake_[k][0], lakes_[k][1].surfels = lake_[k][1];
    hm_fill(0, 0, 3, lake_node, lake_put, lake_sound);
    assert(sounded_ == 1);
    printf("lake: %d of its bed guessed, %d of the cliffs, %d wrong\n", bed_, walls_, bad_);
    // The part that nobody saw, and around it all of the shore: 32 high, in the chunk that is missing.
    assert(bed_ == 56 * 80 && !bad_ && walls_ > 24 * 32 * 2);
}

// Water at x 31 with a side to the east, at the end of what was seen.
static HvNode west_, east_;
static const HvNode *curtain_node(int x, int y, int z) { return y || z ? NULL : x == 0 ? &west_ : x == 1 && east_.total ? &east_ : NULL; }
static void curtains(void)
{
    HvSurfel wall[3] = {{31 | 9 << 5 | 7 << 10 | HV_YP << 15, 0x55808080u}, {31 | 10 << 5 | 7 << 10 | HV_XP << 15 | HV_FALL, 0x55204060u},
                        {31 | 10 << 5 | 7 << 10 | HV_WATER << 15 | 19u << 22, 0xff204060u}};
    HvSurfel beside[2] = {{0 | 2 << 5 | 7 << 10 | HV_YP << 15, 0x55808080u}, {0 | 10 << 5 | 7 << 10 | HV_WATER << 15 | 19u << 22, 0xff204060u}};
    HvNode still;
    west_ = (HvNode){.surfels = wall, .total = 3, .count = {[HV_YP] = 1, [HV_XP] = 1, [HV_WATER] = 1}};
    assert(hv_falls(&wall[1], 1));
    // Nothing is known beside it, or a lake as high: a curtain. Only the ground: a fall.
    for (int i = 0; i < 3; i++) {
        east_ = (HvNode){.surfels = beside, .total = i, .count = {[HV_YP] = i > 0, [HV_WATER] = i > 1}};
        const int gone = hs_curtains(&still, &west_, 0, 0, 0, curtain_node);
        assert(gone == (i != 1) && still.total == (gone ? 2 : 0) && !still.count[HV_XP]);
        assert(!gone || (hv_kind(&still.surfels[0]) == HV_YP && hv_kind(&still.surfels[1]) == HV_WATER));
        hv_free(&still);
    }
}

static void depths(void)
{
    for (int d = 1; d < HV_DEPTHS; d++)
        assert(hv_depth_of(hv_blocks(d)) == d);
    assert(hv_depth_of(0) == 1 && hv_depth_of(500) == HV_DEPTHS - 1);
    // It outlives a mesh that comes again, and goes on into the coarser levels.
    HvSurfel water = {5 | 6 << 5 | 7 << 10 | HV_WATER << 15 | 19u << 22 | 9u << 27, 0xff204060}, again = water;
    again.place &= (1u << 27) - 1;
    HvNode before = {.surfels = &water, .total = 1, .count = {[HV_WATER] = 1}}, node = {.surfels = &again, .total = 1, .count = {[HV_WATER] = 1}};
    HvNode nothing = {0}, coarse;
    assert(hv_keep_depth(&node, &nothing) && hv_depth(&again) == 0);
    assert(!hv_keep_depth(&node, &before) && hv_depth(&again) == 9 && hv_effect(&again) == 19);
    const HvNode *part[8] = {&node};
    assert(hv_parent(&coarse, part, 1) && coarse.count[HV_WATER] == 1 && hv_depth(coarse.surfels) == 9 && hv_effect(coarse.surfels) == 19);
    hv_free(&coarse);
}

int main(void)
{
    depths();
    curtains();
    setvbuf(stdout, NULL, _IONBF, 0);
    static uint8_t green[32 * 32 * 4], empty[32 * 32 * 4];
    for (int i = 0; i < 32 * 32; i++) green[i * 4 + 1] = green[i * 4 + 3] = 255;
    HvAtlas atlas, none;
    assert(hv_atlas(&atlas, green, 32, 32, 1) && hv_atlas(&none, empty, 32, 32, 1));

    // A sparse crown of blocks, high in the air: every third block of a ball.
    for (int z = -3; z <= 3; z++)
        for (int y = -3; y <= 3; y++)
            for (int x = -3; x <= 3; x++)
                if (x * x + y * y + z * z < 11 && (x + y * 5 + z * 7 + 300) % 3 == 0) cube(16 + x, 16 + y, 16 + z);
    HvMesh mesh[HV_MESHES] = {{vertex, indices, vertices, count}};
    HvNode node;
    assert(!hv_chunk(&node, mesh, &none, 1)); // no textures yet: wait, rather than keep black blocks
    assert(hv_chunk(&node, mesh, &none, 0) && !node.total); // they never came: invisible
    assert(hv_chunk(&node, mesh, &atlas, 1) && node.total == count / 6);
    for (int level = 1; level <= 4; level++) {
        const HvNode *part[8] = {&node};
        HvNode up;
        assert(hv_parent(&up, part, level == 1));
        printf("level %d: %d surfels, %d of them leaves\n", level, up.total, up.count[HV_LEAF]);
        assert(up.total > 0);
        for (int i = 0; i < up.total; i++) assert((up.surfels[i].color & 0xffffff) == 0x00ff00);
        hv_free(&node);
        node = up;
    }
    hv_free(&node);

    // A bare trunk stays, as a post on every level.
    for (int i = 0; i < 32 * 32; i++) green[i * 4] = 200, green[i * 4 + 1] = 120;
    assert(hv_atlas(&atlas, green, 32, 32, 1));
    vertices = count = 0;
    for (int y = 4; y < 24; y++) cube(13, y, 9);
    mesh[0].vertexCount = vertices;
    mesh[0].indexCount = count;
    assert(hv_chunk(&node, mesh, &atlas, 1));
    for (int level = 1; level <= 3; level++) {
        const HvNode *part[8] = {&node};
        HvNode up;
        assert(hv_parent(&up, part, level == 1) && up.count[HV_LEAF] >= (20 >> level) && up.total == up.count[HV_LEAF]);
        for (int i = 0; i < up.total; i++) assert(up.surfels[i].place >> 22 == HV_POST);
        hv_free(&node);
        node = up;
    }
    hv_free(&node);

    // A lone block on flat ground is only a bump, and goes.
    vertices = count = 0;
    for (int z = 0; z < 8; z++)
        for (int x = 0; x < 8; x++) cube(8 + x, 7, 8 + z);
    cube(12, 8, 12);
    mesh[0].vertexCount = vertices;
    mesh[0].indexCount = count;
    assert(hv_chunk(&node, mesh, &atlas, 1));
    const HvNode *part[8] = {&node};
    HvNode up;
    assert(hv_parent(&up, part, 1) && !up.count[HV_LEAF] && up.total > 0);
    hv_free(&up);

    // The light of a lamp stays where it is, on every level, and in its color. It makes no model out of
    // a block: when the blocks come again, they take the place of these.
    vertices = count = 0;
    for (int z = 0; z < 16; z++)
        for (int x = 0; x < 32; x++) {
            lamp = x < 16 ? 0x2080ff : 0; // orange
            cube(x, 7, z);
        }
    lamp = 0;
    mesh[0].vertexCount = vertices;
    mesh[0].indexCount = count;
    hv_free(&node);
    assert(hv_chunk(&node, mesh, &atlas, 1));
    assert(hv_merge(&up, &node, &node, HV_MESH_BLOCKS) && up.total == node.total);
    hv_free(&up);
    for (int level = 0; level <= 3; level++) {
        const HvNode *below[8] = {&node};
        int lit = 0, dark = 0;
        for (int i = 0; i < node.total; i++) {
            const HvSurfel *s = &node.surfels[i];
            if (hv_kind(s) != HV_YP)
                continue;
            assert(hv_lit(s) == (hv_x(s) << level < 16));
            assert(!hv_lit(s) || ((s->color & 7) > (s->color >> 8 & 7) && !hv_shines(s))); // more red than green
            *(hv_lit(s) ? &lit : &dark) += 1;
        }
        assert(lit && lit == dark && hv_parent(&up, below, level == 0));
        hv_free(&node);
        node = up;
    }

    // Lava shines by itself, on every level, and what else the game draws with full light. The leaves
    // beside a lamp are lit as well, also when they only cover a part of their place.
    for (int what = 0; what < 3; what++) {
        vertices = count = 0;
        lamp = what == 2 ? 0x2080ff : 0;
        for (int i = 0; i < 256; i++)
            cube(i & 15, 7, i >> 4);
        lamp = 0;
        for (int i = 0; i < vertices; i++) {
            vertex[i].tint |= (uint32_t)(what == 0 ? HV_LAVA : what == 1 ? 30 | 2 << 6 : 0) << 24;
            vertex[i].block = (int16_t)((i / 24 & 15) | 7 << 5 | (i / 24 >> 4) << 10);
        }
        HvMesh glowing[HV_MESHES] = {{0}};
        glowing[what == 0 ? HV_MESH_FLUIDS : what == 1 ? HV_MESH_BLOCKS : HV_MESH_MODELS] = (HvMesh){vertex, indices, vertices, count};
        hv_free(&node);
        assert(hv_chunk(&node, glowing, &atlas, 1));
        for (int level = 0; level <= 3; level++) {
            const HvNode *below[8] = {&node};
            assert(node.total && node.count[what == 0 ? HV_WATER : what == 1 ? HV_YP : HV_LEAF]);
            for (int i = 0; i < node.total; i++) {
                assert(hv_lit(&node.surfels[i]) && hv_shines(&node.surfels[i]) == (what < 2));
                int red = hv_rgb(&node.surfels[i]) & 255, blue = hv_rgb(&node.surfels[i]) >> 16;
                assert(red > 190 && red < 210 && blue < 8); // still the color of wood
            }
            assert(hv_parent(&up, below, level == 0));
            hv_free(&node);
            node = up;
        }
    }

    // What lava lights around it, where no light was recorded: the floor and a wall, also in the next chunk,
    // but not the floor behind the wall, and nothing that has light of its own.
    HvSurfel cave[32 * 32 + 27 * 32 + 1], next[32 * 32];
    int parts = 0;
    for (int i = 0; i < 32 * 32; i++)
        cave[i] = next[i] = (HvSurfel){(uint32_t)((i & 31) | 4 << 5 | (i >> 5) << 10 | HV_YP << 15), 0x55808080u};
    hv_light(&cave[16 * 32 + 6], (float[3]){0, 0, 1});
    parts = 32 * 32;
    for (int i = 0; i < 27 * 32; i++)
        cave[parts++] = (HvSurfel){(uint32_t)(12 | (i / 32 + 5) << 5 | (i & 31) << 10 | HV_XN << 15), 0x55808080u};
    cave[parts++] = (HvSurfel){4 | 4 << 5 | 16 << 10 | HV_WATER << 15 | (uint32_t)HV_LAVA << 22, 0xff2069f9u};
    HvNode room = {.surfels = cave, .total = parts, .count = {[HV_YP] = 32 * 32, [HV_XN] = 27 * 32, [HV_WATER] = 1}};
    HvNode aside = {.surfels = next, .total = 32 * 32, .count = {[HV_YP] = 32 * 32}}, glow;
    const HvNode *around[27] = {[13] = &room, [12] = &aside};
    assert(hg_light(&glow, around) && glow.total == parts && !memcmp(glow.count, room.count, sizeof glow.count));
    const HvSurfel *floor = glow.surfels + 16 * 32;
    assert((floor[5].color & 7) > (floor[10].color & 7) && (floor[5].color & 7) > (floor[5].color >> 8 & 7) && !hv_shines(&floor[5]));
    assert(hv_lit(&floor[11]) && hv_lit(&glow.surfels[32 * 32 + 16]) && !hv_lit(&floor[12]) && !hv_lit(&floor[20]) && !hv_lit(&glow.surfels[4]));
    assert(floor[6].color == cave[16 * 32 + 6].color && hv_rgb(&floor[5]) == 0x848484);
    hv_free(&glow);
    around[13] = &aside, around[12] = NULL, around[14] = &room;
    assert(hg_light(&glow, around) && hv_lit(&glow.surfels[16 * 32 + 31]) && !hv_lit(&glow.surfels[16 * 32 + 10]));
    hv_free(&glow);
    around[14] = NULL;
    assert(!hg_light(&glow, around));

    // Files of earlier versions: any color may end in the bit that now stands for lamps.
    HvSurfel past[4] = {{HV_YP << 15, 0x55ffffffu}, {HV_YP << 15 | 1u << 31, (7u | 4 << 3 | 1 << 6) << 24 | 0x806040u},
                        {HV_WATER << 15 | (uint32_t)HV_LAVA << 22, 0xe02069f9u}, {HV_WATER << 15 | 18u << 22, 0xe0ff0000u}};
    HvNode file = {.surfels = past, .total = 4};
    hv_modernize(&file, 6, 1);
    assert(!hv_lit(&past[0]) && past[0].color == 0x55feffffu);
    assert(hv_lit(&past[1]) && !hv_shines(&past[1]) && !(past[1].place >> 31) && past[1].color == (0x55000000u | 0x806040u | 7 | 4 << 8 | 1 << 17 | HV_LIT));
    assert(hv_shines(&past[2]) && past[2].color >> 24 == 0xe0 && !hv_lit(&past[3]) && past[3].color >> 24 == 0xe0);

    // A trace of light, as there is nearly everywhere, stays one: it is not brighter than it is, in no color.
    for (int i = 0; i <= 86; i++) {
        HvSurfel faint = {HV_YP << 15, 0x55808080u};
        float light = (float)i / 100;
        hv_light(&faint, (float[3]){light, light, light});
        float red = (faint.color & 7) == 1 ? 0.05f : (float)((faint.color & 7) * (faint.color & 7)) / 49;
        assert(fabsf(red - light) < (i == 5 ? 0.001f : 0.14f) && hv_lit(&faint) == (i > 2) && (!i || !hv_lit(&faint) || hv_white(&faint)));
    }
    const uint32_t blue = 1u << 17, old = 0x55808080u | HV_LIT;
    const struct { uint32_t before, seven, eight; } faint[] = {{blue, 0, blue}, {blue | 0x101, 0x101, blue | 0x101}, {0x101, 0x101, 0x101},
        {blue | 0x202, 0x101, blue | 0x202}, {0x202, 0x101, 0x101}, {2, 2, 2}, {blue | 5, blue | 5, blue | 5}, {blue | 0x303, blue | 0x303, blue | 0x303}};
    for (int i = 0; i < 8; i++)
        for (int version = 7; version <= 8; version++) {
            HvSurfel tinted = {HV_YP << 15, old | faint[i].before};
            uint32_t want = version == 7 ? faint[i].seven : faint[i].eight;
            file = (HvNode){.surfels = &tinted, .total = 1};
            hv_modernize(&file, version, 1);
            assert(want ? tinted.color == (old | want) : !hv_lit(&tinted));
        }
    hv_free(&node);

    // The surface of a lake stays at the same height, whatever the size of the voxels.
    HvSurfel lake[32 * 32];
    for (int height = 1; height <= 32; height++) {
        for (int i = 0; i < 32 * 32; i++)
            lake[i] = (HvSurfel){(uint32_t)((i & 31) | (height - 1) << 5 | (i >> 5) << 10 | HV_WATER << 15) | 18u << 22, 0xffff0000u};
        node = (HvNode){.surfels = malloc(sizeof lake), .total = 32 * 32};
        node.count[HV_WATER] = 32 * 32;
        memcpy(node.surfels, lake, sizeof lake);
        for (int level = 1; level <= 5; level++) {
            const HvNode *below[8] = {&node};
            assert(hv_parent(&up, below, level == 1) && up.count[HV_WATER] == up.total && up.total);
            for (int i = 0; i < up.total; i++) {
                float top = ((float)hv_y(&up.surfels[i]) + (float)(up.surfels[i].color >> 24) / 255) * (float)(1 << level);
                assert(top > (float)height - 0.01f && top < (float)height + 0.13f);
            }
            hv_free(&node);
            node = up;
        }
        hv_free(&node);
    }

    // So does flat ground, and its open edges have sides: next to it another level may be drawn.
    HvSurfel field[32 * 32];
    for (int height = 1; height <= 31; height++) {
        for (int i = 0; i < 32 * 32; i++)
            field[i] = (HvSurfel){(uint32_t)((i & 31) | (height - 1) << 5 | (i >> 5) << 10 | HV_YP << 15) | 15u << 18, 0x5500ff00u};
        node = (HvNode){.surfels = malloc(sizeof field), .total = 32 * 32};
        node.count[HV_YP] = 32 * 32;
        memcpy(node.surfels, field, sizeof field);
        for (int level = 1; level <= 5; level++) {
            const HvNode *below[8] = {&node};
            int sides = 0, side = 32 >> level;
            assert(hv_parent(&up, below, level == 1) && up.count[HV_YP] == side * side);
            for (int i = 0; i < up.total; i++) {
                const HvSurfel *u = &up.surfels[i];
                float top = ((float)hv_y(u) + 1 - (float)hv_lowered(u) / 255) * (float)(1 << level);
                if (hv_kind(u) == HV_YP)
                    assert(top > (float)height - 0.01f && top < (float)height + 0.3f);
                sides += hv_kind(u) == HV_XN && hv_x(u) == 0;
            }
            assert(sides >= side);
            hv_free(&node);
            node = up;
        }
        hv_free(&node);
    }

    // A single column of water is not lost, and white water does not turn the blue one pale.
    HvSurfel wet[4] = {{4u | HV_WATER << 15 | 15u << 18 | 19u << 22, 0xffff0000u},
                       {8u | HV_WATER << 15 | 15u << 18 | 19u << 22, 0xffff0000u},
                       {9u | HV_WATER << 15 | 15u << 18 | 18u << 22, 0xffffffffu},
                       {8u | 1u << 10 | HV_WATER << 15 | 15u << 18 | 18u << 22, 0xffffffffu}};
    node = (HvNode){.surfels = wet, .total = 4};
    node.count[HV_WATER] = 4;
    const HvNode *shore[8] = {&node};
    assert(hv_parent(&up, shore, 1) && up.count[HV_WATER] == 2 && up.total == 2);
    for (int i = 0; i < 2; i++)
        assert(up.surfels[i].place >> 22 == 19 && (up.surfels[i].color & 0xffffff) == 0xff0000);
    hv_free(&up);

    // Crystals in a mesh of their own come on top of the water of the chunk. What is there twice is kept once.
    HvSurfel gem = {3u | HV_WATER << 15 | 30u << 22, 0xff00ffffu};
    HvNode gems = {.surfels = &gem, .total = 1}, both, again;
    gems.count[HV_WATER] = 1;
    assert(hv_add(&both, &node, &gems) && both.count[HV_WATER] == 5);
    assert(hv_add(&again, &both, &gems) && again.count[HV_WATER] == 5);
    hv_free(&again);
    assert(hv_merge(&again, &both, &node, HV_MESH_FLUIDS) && again.count[HV_WATER] == 4);
    hv_free(&both);
    hv_free(&again);

    // Water that was never recorded is found again from its neighbour, but does not spill.
    dig(0, 32), dig(1, 0);
    hl_fill(0, 0, 2, basin_node, pour);
    assert(poured == 31 * 30);
    poured = 0;
    dig(1, 4); // known water that ends in the open: this one is not a still lake
    hl_fill(0, 0, 2, basin_node, pour);
    assert(!poured);
    dig(0, 0), dig(1, 0);
    hl_fill(0, 0, 2, basin_node, pour);
    assert(!poured);


    // Ground that was never recorded is guessed from what is around it, but not where the land just ends.
    lay(20, 76, 30, 70);
    hm_fill(0, 0, 3, land_node, lay_guess, NULL);
    assert(guesses == 56 * 40 && sides > 0);
    for (int z = 30; z < 70; z++)
        for (int x = 20; x < 76; x++)
            assert(abs(guessed[z][x] - climb(x)) <= 3 && abs(guessed[z][x] - (x > 20 ? guessed[z][x - 1] : climb(19))) <= 2);
    lay(20, 76, 30, 96);
    hm_fill(0, 0, 3, land_node, lay_guess, NULL);
    assert(!guesses && !sides);

    see_lake();

    // Lava that falls down a cliff has sides, at every level where it is not too narrow, and keeps its color
    // in front of the rock. What comes later for the models of the chunk leaves it alone.
    vertices = count = 0;
    for (int i = 0; i < 48; i++) cube(10, 4 + i / 4, 8 + i % 4);
    int rock = vertices, rocks = count;
    for (int i = 0; i < 24; i++) cube(9, 4 + i / 2, 8 + i % 2);
    for (int i = 0; i < vertices; i++) vertex[i].tint = i < rock ? 0x002000 : 0x00ff00 | 21u << 24;
    HvMesh cliff[HV_MESHES] = {[HV_MESH_BLOCKS] = {vertex, indices, vertices, rocks},
                               [HV_MESH_FLUIDS] = {vertex, indices + rocks, vertices, count - rocks}};
    HvNode nothing = {0}, lava;
    assert(hv_chunk(&node, cliff, &atlas, 1));
    int fall = 0;
    for (int i = 0; i < node.total; i++) fall += hv_falls(&node.surfels[i], 1) && hv_shines(&node.surfels[i]);
    assert(fall == 24 * 4 && node.count[HV_WATER] == 24);
    assert(hv_merge(&both, &node, &nothing, HV_MESH_MODELS) && both.total == node.total);
    assert(hv_add(&again, &both, &gems) && again.total == node.total + 1);
    cliff[HV_MESH_BLOCKS] = (HvMesh){0};
    assert(hv_chunk(&lava, cliff, &atlas, 1));
    hv_free(&again);
    assert(hv_merge(&again, &both, &lava, HV_MESH_FLUIDS) && again.total == node.total);
    hv_free(&both), hv_free(&again), hv_free(&lava);
    for (int level = 1; level <= 2; level++) {
        const HvNode *steep[8] = {&node};
        int bright = 0;
        assert(hv_parent(&up, steep, level == 1));
        for (int i = 0; i < up.total; i++)
            bright += hv_kind(&up.surfels[i]) == HV_XN && hv_falls(&up.surfels[i], 0) && hv_shines(&up.surfels[i]) && (up.surfels[i].color >> 8 & 255) > 110 && (hv_y(&up.surfels[i]) == 7 || level == 2 || !hv_lowered(&up.surfels[i]));
        printf("fall, level %d: %d bright faces\n", level, bright);
        assert(level == 2 || bright == 6);
        hv_free(&node);
        node = up;
    }
    hv_free(&node);

    // A banner high in the air has no underside. It stays as small as it is, at every level.
    HvSurfel cloth[8];
    for (int i = 0; i < 8; i++)
        cloth[i] = (HvSurfel){(uint32_t)(9 | (16 + i % 4) << 5 | 9 << 10 | (i / 4) << 15) | 15u << 18 | 1u << 22, 0x55202020u};
    node = (HvNode){.surfels = malloc(sizeof cloth), .count = {4, 4}, .total = 8};
    memcpy(node.surfels, cloth, sizeof cloth);
    for (int level = 1; level <= 4; level++) {
        const HvNode *alone[8] = {&node};
        assert(hv_parent(&up, alone, level == 1));
        for (int i = 0; i < up.total; i++) // a post, no block
            assert(up.surfels[i].place >> 22 == HV_POST && hv_x(&up.surfels[i]) == 9 >> level && hv_y(&up.surfels[i]) >> (3 - (level < 3 ? level : 3)) == 2 >> (level > 3));
        assert(level > 1 || up.total == 2);
        hv_free(&node);
        node = up;
    }
    hv_free(&node);

    // The sides of falls do not get lost when other parts of the chunk come again.
    vertices = count = 0;
    cube(4, 9, 4);
    for (int i = 0; i < vertices; i++) vertex[i].tint = 0x00ff00 | 21u << 24;
    HvMesh pour_[HV_MESHES] = {[HV_MESH_FLUIDS] = {vertex, indices, vertices, count}};
    assert(hv_chunk(&node, pour_, &atlas, 1) && node.total == 5);
    hv_bushes(&node);
    assert(hv_merge(&up, &node, &(HvNode){0}, HV_MESH_MODELS) && up.total == 5);
    hv_free(&node), hv_free(&up);

    // A damaged file may hold any code for a part of a side: in water, too, it stays as it is.
    for (uint32_t code = 100; code < 512 - HV_PATCH; code++) {
        HvSurfel odd[2] = {{HV_XN << 15 | 1u << 22 | (code + HV_PATCH) << 23, 0x55808080u}, {HV_WATER << 15 | 18u << 22, 0xe0ff0000u}};
        file = (HvNode){.surfels = odd, .total = 2};
        hv_bushes(&file);
        assert(odd[0].place >> 23 == code + HV_PATCH);
    }

    // Land from when only their tops were kept gets them back: a fall from a cliff that ends on the ground,
    // and none where a lake meets its shore.
    drop_water();

    // Blocks of any shape keep it: a slab, a ramp, a post, a panel of a fence, a cloth seen from behind.
    static const struct {
        float low[3], high[3];
        int face, across[2], up[2], depth[3], both; // in quarters
    } shapes[] = {{{0, 0, 0}, {1, 0.5f, 1}, HV_YP, {0, 4}, {0, 4}, {2, 2, 2}, 0},
                  {{0, 0, 0}, {1, 0.5f, 1}, HV_XN, {0, 4}, {0, 2}, {0, 0, 0}, 0},
                  {{0.375f, 0, 0.375f}, {0.625f, 1, 0.625f}, HV_ZP, {1, 3}, {0, 4}, {1, 1, 1}, 0},
                  {{0, 0.25f, 0.5f}, {1, 0.75f, 0.5f}, HV_ZP, {0, 4}, {1, 3}, {2, 2, 2}, 0},
                  {{0, 0, 0.75f}, {1, 1, 0.75f}, HV_ZN, {0, 4}, {0, 4}, {3, 3, 3}, 1}};
    for (int i = 0; i < 5; i++) {
        vertices = count = 0;
        cube(7, 7, 7);
        for (int k = 0; k < vertices; k++) {
            for (int c = 0; c < 3; c++)
                vertex[k].position[c] = (int16_t)((7 + (vertex[k].position[c] == 7 * 512 ? shapes[i].low[c] : shapes[i].high[c])) * 512);
            vertex[k].block = (int16_t)(7 | 7 << 5 | 7 << 10 | (shapes[i].both ? 0x8000 : 0));
            vertex[k].tint |= 16u << 24;
        }
        int from = 0; // of a cloth only the side toward +z is there
        for (int q = 0; shapes[i].both && q < 6; q++)
            if ((vertex[indices[q * 6]].normal >> 16 & 255) > 200)
                from = q * 6;
        HvMesh block[HV_MESHES] = {[HV_MESH_MODELS] = {vertex, indices + from, vertices, shapes[i].both ? 6 : count}};
        assert(hv_chunk(&node, block, &atlas, 1));
        int found = 0;
        for (int k = 0; k < node.total; k++) {
            const HvSurfel *u = &node.surfels[k];
            if (hv_kind(u) != shapes[i].face)
                continue;
            int code = (int)(u->place >> 23) - HV_PATCH, plane = (int)(u->color >> 24);
            printf("shape %d: %d-%d by %d-%d, %d %d %d deep\n", i, span[code % 10][0], span[code % 10][1], span[code / 10][0], span[code / 10][1], plane % 5, plane / 5 % 5, plane / 25);
            assert(span[code % 10][0] == shapes[i].across[0] && span[code % 10][1] == shapes[i].across[1] && span[code / 10][0] == shapes[i].up[0] && span[code / 10][1] == shapes[i].up[1]);
            assert(plane == shapes[i].depth[0] + 5 * shapes[i].depth[1] + 25 * shapes[i].depth[2]);
            found++;
        }
        assert(found == 1);
        if (!i) // the ground keeps its height at the next level
            for (int k = 0; k < node.total; k++)
                assert(hv_kind(&node.surfels[k]) != HV_YP || hv_sunk(&node.surfels[k], 1) == 127);
        hv_free(&node);
    }

    // One large piece of cloth lies in all the blocks it covers, not in the one it hangs from.
    vertices = count = 0;
    cube(5, 10, 5);
    count = 6;
    for (int k = 0; k < 4; k++) {
        vertex[k].position[1] = (int16_t)(vertex[k].position[1] == 10 * 512 ? 7 * 512 : 10 * 512);
        vertex[k].block = 5 | 9 << 5 | 5 << 10;
        vertex[k].tint |= 16u << 24;
    }
    HvMesh hanging[HV_MESHES] = {[HV_MESH_MODELS] = {vertex, indices, 4, count}};
    assert(hv_chunk(&node, hanging, &atlas, 1) && node.total == 3);
    for (int i = 0; i < 3; i++)
        assert(hv_x(&node.surfels[i]) == 5 && hv_z(&node.surfels[i]) == 5 && hv_y(&node.surfels[i]) == 7 + i);
    hv_free(&node);

    // The roof of a tent, one large piece of cloth: a staircase without holes from above or from the side,
    // and still closed when voxels get larger. So is that of single blocks.
    for (int single = 0; single < 2; single++) {
        vertices = count = 0;
        for (int i = 0; i < (single ? 64 : 1); i++) {
            int size = single ? 1 : 8, x = 8 + i % 8, y = 8 + i / 8;
            for (int k = 0; k < 4; k++)
                vertex[vertices + k] = (HvVertex){.position = {(int16_t)((x + (k == 1 || k == 2) * size) * 512), (int16_t)((y + (k >= 2) * size) * 512), (int16_t)((y + (k >= 2) * size) * 512)},
                                                  .uv = {(uint16_t)((k == 1 || k == 2) * 32), (uint16_t)((k >= 2) * 32), 0, 0},
                                                  .block = (int16_t)(x | y << 5 | y << 10), .normal = 128 | 217 << 8 | 38 << 16, .tint = 0xffffff | 16u << 24, .light = 0xff000000u};
            static const int order[6] = {0, 1, 2, 0, 2, 3};
            for (int k = 0; k < 6; k++) indices[count++] = (uint32_t)(vertices + order[k]);
            vertices += 4;
        }
        HvMesh cloths[HV_MESHES] = {[HV_MESH_MODELS] = {vertex, indices, vertices, count}};
        assert(hv_chunk(&node, cloths, &atlas, 1));
        for (int level = 0; level < 3; level++) {
            uint32_t above[32] = {0}, front[32] = {0};
            int width = 8 >> level, seen = 0;
            for (int i = 0; i < node.total; i++) {
                const HvSurfel *s = &node.surfels[i];
                if (hv_kind(s) == HV_YP) above[hv_z(s)] |= 1u << hv_x(s);
                if (hv_kind(s) == HV_ZN) front[hv_y(s)] |= 1u << hv_x(s);
            }
            for (int i = width; i < width * 2; i++)
                seen += __builtin_popcount(above[i]) + __builtin_popcount(front[i]);
            printf("roof of %d, level %d: %d surfels, %d of %d places closed\n", single ? 64 : 1, level, node.total, seen, width * width * 2);
            assert(seen == width * width * 2);
            const HvNode *tent[8] = {&node};
            assert(hv_parent(&up, tent, !level));
            hv_free(&node);
            node = up;
        }
        hv_free(&node);
    }

    // Grass is gone at the next level, as in the game. A bush stays, without the shape of a crown.
    HvSurfel meadow[1024 * 2 + 4];
    for (int i = 0; i < 1024; i++) {
        meadow[i] = (HvSurfel){(uint32_t)((i & 31) | 3 << 5 | (i >> 5) << 10 | HV_YP << 15) | 15u << 18, 0x5520a040u};
        meadow[1024 + i] = (HvSurfel){(uint32_t)((i & 31) | 4 << 5 | (i >> 5) << 10 | HV_LEAF << 15) | 15u << 18 | 528u << 22, 76u << 24 | 0x208030u};
    }
    HvNode land = {.surfels = meadow, .total = 2048};
    land.count[HV_YP] = land.count[HV_LEAF] = 1024;
    const HvNode *grass[8] = {&land};
    assert(hv_parent(&up, grass, 1) && up.count[HV_YP] == 256 && !up.count[HV_LEAF]);
    hv_free(&up);
    // Bushes only give their ground a little of their color, however dark they are.
    for (int i = 0; i < 4; i++)
        meadow[1024 + (i & 1) + (i >> 1) * 32].color = 0xff103010u;
    assert(hv_parent(&up, grass, 1) && up.count[HV_YP] == 256 && !up.count[HV_LEAF]);
    for (int i = 0; i < up.total; i++)
        if (hv_kind(&up.surfels[i]) == HV_YP) {
            int bushy = !hv_x(&up.surfels[i]) && !hv_z(&up.surfels[i]);
            assert((up.surfels[i].color & 0xffffff) == 0x20a040 ? !bushy : bushy && (up.surfels[i].color >> 8 & 255) > 130);
        }
    hv_free(&up);
    hv_bushes(&land);
    assert(meadow[1024].place >> 22 == HV_LOW);

    // Kelp that ends just below the surface of a lake stays there at every level, and so do its leaves.
    for (int height = 9; height <= 24; height++) {
        node = (HvNode){.surfels = malloc(8192 * sizeof(HvSurfel))};
        for (int kind = 0; kind < HV_KINDS; kind++)
            for (int i = 0; i < 1024; i++) {
                int x = i & 31, z = i >> 5, stem = x / 4 % 2 && z / 4 % 2;
                uint32_t at = (uint32_t)(x | z << 10 | kind << 15) | 15u << 18;
                HvSurfel *next = &node.surfels[node.total];
                if (kind == HV_YP)
                    next[0] = (HvSurfel){at | (uint32_t)(stem ? height - 1 : 2) << 5 | (uint32_t)stem << 22, 0x55208040u};
                else if (kind == HV_LEAF && x == 1)
                    next[0] = (HvSurfel){at | (uint32_t)height << 5 | 100u << 22, 0xff208040u};
                else if (kind == HV_WATER)
                    next[0] = (HvSurfel){at | (uint32_t)height << 5 | 19u << 22, 0xffff0000u};
                else
                    continue;
                node.count[kind]++;
                node.total++;
            }
        for (int level = 1; level <= 4; level++) {
            const HvNode *lake[8] = {&node};
            float size = (float)(1 << level), surface = 0, highest = 0;
            assert(hv_parent(&up, lake, level == 1) && !up.count[HV_LEAF] && up.count[HV_WATER] == 1024 >> level * 2);
            for (int i = 0; i < up.total; i++) {
                const HvSurfel *u = &up.surfels[i];
                if (hv_kind(u) == HV_WATER)
                    surface = ((float)hv_y(u) + (float)(u->color >> 24) / 255) * size - 0.1f;
                else
                    highest = fmaxf(highest, ((float)hv_y(u) + 1 - (float)hv_lowered(u) / 255) * size);
            }
            assert(highest > 0 && highest < surface);
            hv_free(&node);
            node = up;
        }
        hv_free(&node);
    }

    // Trees that were seen without their leaves get them as those of their kind have them.
    HvNode oak = trees(1, 0, 0x305070), bare = trees(0, 0, 0x305070), dead = trees(0, 0, 0x606060), other = trees(0, 0, 0x9090c0);
    const HvNode *near[27] = {NULL};
    near[13] = &bare;
    hc_forget();
    assert(!hc_grow(&up, near)); // nothing is known yet
    int learned = 0;
    for (int i = 0; i < 8; i++)
        learned = hc_learn(&oak), learned = hc_learn(&dead);
    assert(learned == 2 && hc_grow(&up, near));
    printf("crowns: %d leaves for %d, %d below them\n", leaves_of(&up, 7, 14), leaves_of(&oak, 7, 14), leaves_of(&up, 1, 6));
    assert(up.total - up.count[HV_LEAF] == bare.total && leaves_of(&up, 1, 6) == 0);
    assert(leaves_of(&up, 7, 14) > leaves_of(&oak, 7, 14) / 2 && leaves_of(&up, 7, 14) < leaves_of(&oak, 7, 14) * 3 / 2);
    hv_free(&up);
    near[13] = &dead;
    assert(!hc_grow(&up, near));
    near[13] = &other;
    assert(!hc_grow(&up, near));
    // They stand 4 blocks from the chunks to the east, south and below, and further from all others.
    const int beside = 1 << 13 | 1 << 14 | 1 << 22 | 1 << 23;
    assert(hc_reaches(&bare, 0) == (beside | beside >> 3) && !hc_reaches(&bare, 2) && !hc_reaches(&dead, 0) && !hc_reaches(&other, 0));
    hv_free(&oak), hv_free(&bare), hv_free(&dead), hv_free(&other);
    puts("PASS: voxels");
}
