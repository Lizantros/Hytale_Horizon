// What must not get lost or go wrong between a mesh and the coarsest level.
#include "../src/horizons/crowns.h"
#include "../src/horizons/glow.h"
#include "../src/horizons/lakes.h"
#include "../src/horizons/voxels.h"
#include "trees.h"
#include <assert.h>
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

int main(void)
{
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
    hv_modernize(&file);
    assert(!hv_lit(&past[0]) && past[0].color == 0x55feffffu);
    assert(hv_lit(&past[1]) && !hv_shines(&past[1]) && !(past[1].place >> 31) && past[1].color == (0x55000000u | 0x806040u | 7 | 4 << 8 | 1 << 17 | HV_LIT));
    assert(hv_shines(&past[2]) && past[2].color >> 24 == 0xe0 && !hv_lit(&past[3]) && past[3].color >> 24 == 0xe0);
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

    // Crystals in a mesh of their own leave the water of the chunk alone, and the other way around.
    HvSurfel gem = {3u | HV_WATER << 15 | 30u << 22, 0xff00ffffu};
    HvNode gems = {.surfels = &gem, .total = 1}, both, again;
    gems.count[HV_WATER] = 1;
    assert(hv_merge(&both, &node, &gems, HV_MESH_FLUIDS) && both.count[HV_WATER] == 5);
    assert(hv_merge(&again, &both, &node, HV_MESH_FLUIDS) && again.count[HV_WATER] == 5);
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
    for (int i = 0; i < 4; i++)
        meadow[1024 + (i & 1) + (i >> 1) * 32].color |= 255u << 24;
    hv_bushes(&land);
    assert(meadow[1024].place >> 22 == HV_LOW);
    assert(hv_parent(&up, grass, 1) && up.count[HV_LEAF] == 1 && up.surfels[up.total - 1].place >> 22 == HV_LOW);
    hv_free(&up);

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
