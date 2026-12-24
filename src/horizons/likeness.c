// See likeness.h.
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include "horizons/likeness.h"

enum { COLORS = 512, ENOUGH = 40000, WORST = 6, UNLIKE = 24 }; // unlike: of 255, in the mean of the three colors

typedef struct {
    uint32_t color;
    int count, kind;
    double drawn[3], off;
} Pair; // surfaces of one color, and what they are in the game

static struct {
    Pair pair[COLORS];
    int compared, alike, missing;
} likeness;

// Each kind of surface has one detail in land made ahead. In a chunk that was drawn, hardly any two faces are
// shaded alike in all quarters.
static int is_plain(const HvSurfel *s)
{
    int kind = hv_kind(s), detail = (int)(s->color >> 24);
    if (kind == HV_LEAF)
        return detail == 230 || detail == 130 || detail == 60;
    if (kind == HV_WATER)
        return detail == 255;
    return detail == 0x55 && (!(s->place >> 22) || hv_guessed(s) || hv_falls(s, 1)); // others are from models
}

int hk_made_ahead(const HvNode *data)
{
    for (int i = 0; i < data->total; i++)
        if (!is_plain(&data->surfels[i]))
            return 0;
    return 1;
}

static int mesh_of(const HvSurfel *s)
{
    return hv_kind(s) == HV_WATER || hv_falls(s, 1) ? HV_MESH_FLUIDS : hv_kind(s) == HV_LEAF ? HV_MESH_MODELS : s->place >> 22 ? -1 : HV_MESH_BLOCKS;
}

static Pair *pair_of(uint32_t color, int kind)
{
    uint32_t at = (color * 2654435761u >> 16) + (uint32_t)kind;
    for (int i = 0; i < 16; i++) {
        Pair *p = &likeness.pair[(at + (uint32_t)i) % COLORS];
        if (!p->count)
            *p = (Pair){.color = color, .kind = kind};
        if (p->color == color && p->kind == kind)
            return p;
    }
    return NULL;
}

int hk_gray_water(const HvNode *data)
{
    int found = 0;
    for (int i = data->total - data->count[HV_WATER]; i < data->total; i++) {
        const uint32_t color = hv_rgb(&data->surfels[i]);
        const int red = (int)(color & 255), blue = (int)(color >> 16 & 255);
        if (data->surfels[i].place >> 22 != HV_WATER_FIRST || red < 200 || abs(red - blue) > 8)
            return 0;
        found = 1;
    }
    return found;
}

int hk_only(HvNode *data, int mesh)
{
    int count = 0;
    memset(data->count, 0, sizeof data->count);
    for (int i = 0; i < data->total; i++)
        if (mesh_of(&data->surfels[i]) == mesh) {
            data->surfels[count++] = data->surfels[i];
            data->count[hv_kind(&data->surfels[i])]++;
        }
    data->total = count;
    return count;
}

void hk_note(const HvNode *ahead, const HvNode *drawn, int mesh)
{
    enum { PLACES = 1 << 18 }; // position and kind
    static uint32_t *color;
    int any = 0;
    for (int i = 0; i < ahead->total; i++)
        if (mesh_of(&ahead->surfels[i]) == mesh) {
            if (!is_plain(&ahead->surfels[i]))
                return;
            any = 1;
        }
    if (!any || !drawn->total || (!color && !(color = calloc(PLACES, sizeof *color))))
        return;
    for (int i = 0; i < drawn->total; i++)
        color[drawn->surfels[i].place & (PLACES - 1)] = hv_rgb(&drawn->surfels[i]) | 1u << 24;
    for (int i = 0; i < ahead->total; i++) {
        const HvSurfel *s = &ahead->surfels[i];
        if (mesh_of(s) != mesh || hv_guessed(s))
            continue;
        const uint32_t real = color[s->place & (PLACES - 1)], made = hv_rgb(s);
        if (!real) {
            likeness.missing++;
            continue;
        }
        Pair *p = pair_of(made, hv_kind(s));
        double off = 0;
        for (int c = 0; c < 3; c++)
            off += fabs((double)(real >> 8 * c & 255) - (double)(made >> 8 * c & 255)) / 3;
        likeness.compared++;
        likeness.alike += off < UNLIKE;
        if (!p)
            continue;
        p->count++;
        p->off += off;
        for (int c = 0; c < 3; c++)
            p->drawn[c] += real >> 8 * c & 255;
    }
    for (int i = 0; i < drawn->total; i++)
        color[drawn->surfels[i].place & (PLACES - 1)] = 0;
}

static int worse(const void *a, const void *b)
{
    double one = ((const Pair *)a)->off, other = ((const Pair *)b)->off;
    return (one < other) - (one > other);
}

void hk_tell(void (*log)(const char *format, ...))
{
    static const char *const name[HV_KINDS] = {"west", "east", "down", "up", "north", "south", "leaves", "water"};
    if (likeness.compared < ENOUGH)
        return;
    log("land ahead: %d of %d surfaces look as the game draws them, %d more are not there in the game", likeness.alike, likeness.compared,
        likeness.missing);
    qsort(likeness.pair, COLORS, sizeof *likeness.pair, worse);
    for (int i = 0; i < WORST && likeness.pair[i].count; i++) {
        const Pair *p = &likeness.pair[i];
        if (p->off / p->count < UNLIKE)
            continue;
        log("land ahead: %d surfaces (%s) are %d %d %d and should be %.0f %.0f %.0f", p->count, name[p->kind], p->color & 255,
            p->color >> 8 & 255, p->color >> 16 & 255, p->drawn[0] / p->count, p->drawn[1] / p->count, p->drawn[2] / p->count);
    }
    memset(&likeness, 0, sizeof likeness);
}
