// Made-up trees, as chunks of the finest level.
#pragma once
#include "../src/horizons/voxels.h"
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

// A chunk of trees on flat ground at height y: a trunk of 10 blocks in every eighth place, and a ball of
// leaves on it for those that have some.
static HvNode trees(int leaves, int ground, uint32_t wood)
{
    static uint8_t at[32][32][32]; // z, y, x: 1 ground, 2 wood, 3 leaves
    memset(at, 0, sizeof at);
    for (int z = 0; z < 32; z++)
        for (int x = 0; x < 32; x++) {
            at[z][ground][x] = 1;
            int dx = x % 8 - 4, dz = z % 8 - 4;
            for (int y = 1; y < 16 && ground + y < 32; y++) {
                if (!dx && !dz && y <= 10)
                    at[z][ground + y][x] = 2;
                else if (leaves && dx * dx + dz * dz + (y - 10) * (y - 10) <= 9)
                    at[z][ground + y][x] = 3;
            }
        }
    HvNode node = {.surfels = malloc(32 * 32 * 32 * 6 * sizeof(HvSurfel))};
    for (int k = 0; k < HV_KINDS; k++)
        for (int i = 0; i < 32 * 32 * 32; i++) {
            int x = i & 31, y = i >> 5 & 31, z = i >> 10, what = at[z][y][x], n[3] = {x, y, z};
            uint32_t place = (uint32_t)(i | k << 15) | 15u << 18;
            if (k < HV_LEAF) {
                n[k / 2] += k & 1 ? 1 : -1;
                int open = (n[0] | n[1] | n[2]) & ~31 ? k == HV_YP : at[n[2]][n[1]][n[0]] % 3 == 0;
                if ((what != 1 && what != 2) || !open)
                    continue;
                node.surfels[node.total++] = (HvSurfel){place, 0x55000000u | (what == 1 ? 0x208040u : wood)};
            } else if (k == HV_LEAF && what == 3)
                node.surfels[node.total++] = (HvSurfel){place | 100u << 22, 0xff30a030u};
            else
                continue;
            node.count[k]++;
        }
    return node;
}

static int leaves_of(const HvNode *n, int from, int to)
{
    int count = 0;
    for (int i = 0; i < n->total; i++)
        count += hv_kind(&n->surfels[i]) == HV_LEAF && hv_y(&n->surfels[i]) >= from && hv_y(&n->surfels[i]) < to;
    return count;
}
