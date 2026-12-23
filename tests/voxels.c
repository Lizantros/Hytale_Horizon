// What must not get lost or go wrong between a mesh and the coarsest level.
#include "../src/horizon_voxels.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static HvVertex vertex[4096];
static uint32_t indices[6144];
static int vertices, count;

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
            *o = (HvVertex){.uv = {(uint16_t)((k == 1 || k == 2) * 32), (uint16_t)((k >= 2) * 32), 0, 0}, .tint = 0xffffff, .light = 0xff000000u};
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

int main(void)
{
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
        assert(hv_parent(&up, part));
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
        assert(hv_parent(&up, part) && up.count[HV_LEAF] >= (20 >> level) && up.total == up.count[HV_LEAF]);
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
    assert(hv_parent(&up, part) && !up.count[HV_LEAF] && up.total > 0);
    hv_free(&up);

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
            assert(hv_parent(&up, below) && up.count[HV_WATER] == up.total && up.total);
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
            assert(hv_parent(&up, below) && up.count[HV_YP] == side * side);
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
    assert(hv_parent(&up, shore) && up.count[HV_WATER] == 2 && up.total == 2);
    for (int i = 0; i < 2; i++)
        assert(up.surfels[i].place >> 22 == 19 && (up.surfels[i].color & 0xffffff) == 0xff0000);
    hv_free(&up);
    puts("PASS: voxels");
}
