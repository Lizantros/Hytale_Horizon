// See glow.h.
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "horizons/glow.h"

enum { SIDE = HV_SIDE + 2 * HG_REACH, WALL = 255 };
static const int STEP[6] = {-1, 1, -SIDE, SIDE, -SIDE * SIDE, SIDE * SIDE}; // by the direction of a face

typedef struct {
    uint8_t level[SIDE * SIDE * SIDE]; // of light in each cell
    int queue[SIDE * SIDE * SIDE], count;
} Air;

// The cell of a surfel of near[i], -1 when it is too far away.
static int cell(int i, const HvSurfel *s)
{
    int p[3] = {hv_x(s) + (i % 3 - 1) * HV_SIDE, hv_y(s) + (i / 3 % 3 - 1) * HV_SIDE, hv_z(s) + (i / 9 - 1) * HV_SIDE};
    for (int c = 0; c < 3; c++)
        if ((p[c] += HG_REACH) < 0 || p[c] >= SIDE)
            return -1;
    return p[0] + (p[1] + p[2] * SIDE) * SIDE;
}

static int is_lava(const HvSurfel *s) { return hv_kind(s) == HV_WATER && s->place >> 22 == HV_LAVA; }

// Every lava in reach, brightest first as the queue wants it. Returns 0 without any.
static int find_lava(Air *air, const HvNode *const near[27])
{
    for (int i = 0; i < 27; i++)
        for (int k = near[i] ? near[i]->total - near[i]->count[HV_WATER] : 0; near[i] && k < near[i]->total; k++) {
            int at = is_lava(&near[i]->surfels[k]) ? cell(i, &near[i]->surfels[k]) : -1;
            if (at < 0 || air->level[at])
                continue;
            air->level[at] = HG_REACH;
            air->queue[air->count++] = at;
        }
    return air->count;
}

// Whole blocks stop the light; models, such as plants, let it pass.
static void find_walls(Air *air, const HvNode *const near[27])
{
    for (int i = 0; i < 27; i++)
        for (int k = 0; near[i] && k < near[i]->total && hv_kind(&near[i]->surfels[k]) < HV_LEAF; k++) {
            const HvSurfel *s = &near[i]->surfels[k];
            int at = s->place >> 22 & 1 ? -1 : cell(i, s);
            if (at >= 0 && !air->level[at])
                air->level[at] = WALL;
        }
}

static void spread(Air *air)
{
    for (int i = 0; i < air->count; i++) {
        int at = air->queue[i], next = air->level[at] - 1;
        int p[3] = {at % SIDE, at / SIDE % SIDE, at / (SIDE * SIDE)};
        for (int k = 0; next && k < 6; k++) {
            if (p[k / 2] == (k & 1 ? SIDE - 1 : 0) || air->level[at + STEP[k]])
                continue;
            air->level[at + STEP[k]] = (uint8_t)next;
            air->queue[air->count++] = at + STEP[k];
        }
    }
}

int hg_light(HvNode *out, const HvNode *const near[27])
{
    const HvNode *node = near[13];
    int lava = 0;
    for (int i = 0; i < 27 && !lava; i++)
        for (int k = near[i] ? near[i]->total - near[i]->count[HV_WATER] : 0; near[i] && k < near[i]->total && !lava; k++)
            lava = is_lava(&near[i]->surfels[k]);
    Air *air = lava && node && node->total ? calloc(1, sizeof *air) : NULL;
    if (!air || !find_lava(air, near)) {
        free(air);
        return 0;
    }
    find_walls(air, near);
    spread(air);
    *out = *node;
    out->surfels = malloc((size_t)node->total * sizeof *out->surfels);
    int changed = 0;
    for (int i = 0; out->surfels && i < node->total; i++) {
        HvSurfel *s = &out->surfels[i];
        *s = node->surfels[i];
        int kind = hv_kind(s), at = cell(13, s), level = air->level[at + (kind < HV_LEAF ? STEP[kind] : 0)];
        if (hv_lit(s) || !level || level == WALL)
            continue;
        // The game gives lava the color #e90: 14 steps of red, 9 of green.
        float red = (float)level / 15, green = level > 5 ? (float)(level - 5) / 15 : 0;
        hv_light(s, (float[3]){red * red, green * green, 0});
        changed += hv_lit(s);
    }
    free(air);
    if (!changed)
        hv_free(out);
    return changed > 0;
}

float hg_reach(const HzLamp *lamp)
{
    float most = fmaxf(lamp->light[0], fmaxf(lamp->light[1], lamp->light[2]));
    return fminf(most * 10, 2 * HV_SIDE);
}

// As getChannelLightNEW in the game's LightCluster_inc.glsl. Its result counts three times there, and twice
// for the light in the terrain.
static float strength(float light, float distance)
{
    return light > 0 && distance < light * 10 ? powf(1 - distance / (light * 10), 1.5f) * light * 0.8f * 1.5f : 0;
}

int hg_lamps(HvNode *node, int x, int y, int z, const HzLamp *lamps, int count)
{
    int changed = 0;
    for (int l = 0; l < count; l++) {
        const HzLamp *lamp = &lamps[l];
        float at[3] = {lamp->at[0] - (float)(x * HV_SIDE), lamp->at[1] - (float)(y * HV_SIDE), lamp->at[2] - (float)(z * HV_SIDE)};
        float reach = hg_reach(lamp);
        int near = 1;
        for (int c = 0; c < 3; c++)
            near &= at[c] > -reach && at[c] < HV_SIDE + reach;
        for (int i = 0; near && i < node->total; i++) {
            HvSurfel *s = &node->surfels[i];
            float dx = (float)hv_x(s) + 0.5f - at[0], dy = (float)hv_y(s) + 0.5f - at[1], dz = (float)hv_z(s) + 0.5f - at[2];
            float distance = sqrtf(dx * dx + dy * dy + dz * dz);
            if (distance >= reach)
                continue;
            uint32_t before = s->color;
            hv_light(s, (float[3]){strength(lamp->light[0], distance), strength(lamp->light[1], distance), strength(lamp->light[2], distance)});
            changed += s->color != before;
        }
    }
    return changed;
}
