#include "horizons/voxels.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

// The light of lamps, and how much of the surface is a lamp or lava itself. Such a one is drawn with a
// light of 1, for which HALF is enough: the game doubles that of lamps.
enum { GLOW = 4, SHINES = 3 };
static const float HALF = 0.5f;
enum { FULLBRIGHT = 2 }; // of the shading in the top bits of a tint

typedef struct {
    float r, g, b, sky, weight, glow[GLOW];
} Sum;

typedef struct {
    HvSurfel *list;
    int count, capacity, failed;
} List;

// The light of a step of `top`. The first one of red and green is just the light that the game gives to much of its
// open ground: at night it is what one sees there, so any other would make the land brighter or darker than the game's.
static const float TRACE = 0.05f;

static float light_of(uint32_t level, uint32_t top) { return level == 1 && top == 7 ? TRACE : (float)(level * level) / (float)(top * top); }

// The step of light nearest to it, as they lie far apart at the end: rounding their square root instead gives
// a trace of light many times its strength.
static uint32_t nearest_step(float light, uint32_t top)
{
    uint32_t level = 0;
    while (level < top && light - light_of(level, top) > light_of(level + 1, top) - light)
        level++;
    return level;
}

// The light of lamps in the low bits of a color, see HvSurfel.
static uint32_t with_glow(uint32_t color, const float glow[GLOW])
{
    static const uint32_t top[3] = {7, 7, 3};
    uint32_t level[3] = {0}, all = 0;
    for (int i = 0; i < 3; i++)
        all |= level[i] = nearest_step(glow[i], top[i]);
    if (level[0] == level[1] && fabsf(glow[2] - glow[0]) <= glow[0] * 0.1f)
        level[2] = level[0] >> 1; // see hv_white
    if (glow[SHINES] >= HALF)
        memcpy(level, top, sizeof level);
    else if (level[0] + level[1] + level[2] == 17)
        level[0] = 6; // all of them are kept for what shines, and this is as bright: see horizonLamps
    if (!all && glow[SHINES] < HALF)
        return color & ~HV_LIT;
    return (color & 0xfff8f8f8) | level[0] | level[1] << 8 | level[2] << 17 | HV_LIT;
}

static void push(List *l, int x, int y, int z, int kind, float sky, int normal, const float rgb[3], int detail, const float glow[GLOW])
{
    if (l->count == l->capacity) {
        int capacity = l->capacity ? l->capacity * 2 : 4096;
        HvSurfel *grown = realloc(l->list, (size_t)capacity * sizeof *grown);
        if (!grown) {
            l->failed = 1;
            return;
        }
        l->list = grown;
        l->capacity = capacity;
    }
    uint32_t c[3] = {0};
    for (int i = 0; i < 3; i++)
        c[i] = (uint32_t)(fminf(fmaxf(rgb[i], 0), 1) * 255 + 0.5f);
    uint32_t light = (uint32_t)(fminf(fmaxf(sky, 0), 1) * 15 + 0.5f);
    l->list[l->count++] = (HvSurfel){(uint32_t)(x | y << 5 | z << 10 | kind << 15) | light << 18 | (uint32_t)normal << 22,
                                     with_glow(c[0] | c[1] << 8 | c[2] << 16, glow) | (uint32_t)detail << 24};
}

// All that a sum says.
static void push_sum(List *l, int x, int y, int z, int kind, int normal, const Sum *s, int detail)
{
    float rgb[3] = {s->r / s->weight, s->g / s->weight, s->b / s->weight}, glow[GLOW];
    for (int i = 0; i < GLOW; i++)
        glow[i] = s->glow[i] / s->weight;
    push(l, x, y, z, kind, s->sky / s->weight, normal, rgb, detail, glow);
}

static void glow_of(const HvSurfel *s, float glow[GLOW])
{
    glow[SHINES] = (float)hv_shines(s);
    float light[3] = {light_of(s->color & 7, 7), light_of(s->color >> 8 & 7, 7), light_of(s->color >> 17 & 3, 3)};
    if (hv_white(s))
        light[2] = light[0];
    for (int i = 0; i < 3; i++)
        glow[i] = !hv_lit(s) ? 0 : hv_shines(s) ? HALF : light[i];
}

void hv_light(HvSurfel *s, const float light[3])
{
    float glow[GLOW];
    if (hv_lit(s) && hv_shines(s))
        return;
    glow_of(s, glow);
    for (int i = 0; i < 3; i++)
        glow[i] = fmaxf(glow[i], light[i]);
    s->color = with_glow(s->color, glow);
}

static void scale(Sum *s, float by)
{
    s->r *= by, s->g *= by, s->b *= by, s->sky *= by, s->weight *= by;
    for (int i = 0; i < GLOW; i++)
        s->glow[i] *= by;
}

// Sorts by kind, keeping the order within one.
static int finish(HvNode *out, List *l)
{
    memset(out, 0, sizeof *out);
    if (l->failed || !l->count) {
        free(l->list);
        return !l->failed;
    }
    out->surfels = malloc((size_t)l->count * sizeof *out->surfels);
    if (!out->surfels) {
        free(l->list);
        return 0;
    }
    for (int i = 0; i < l->count; i++)
        out->count[hv_kind(&l->list[i])]++;
    int at[HV_KINDS], sum = 0;
    for (int k = 0; k < HV_KINDS; k++) {
        at[k] = sum;
        sum += out->count[k];
    }
    for (int i = 0; i < l->count; i++)
        out->surfels[at[hv_kind(&l->list[i])]++] = l->list[i];
    out->total = l->count;
    free(l->list);
    return 1;
}

void hv_free(HvNode *node)
{
    free(node->surfels);
    memset(node, 0, sizeof *node);
}

int hv_atlas(HvAtlas *atlas, const uint8_t *rgba, int width, int height, int pages)
{
    int w = width / 4, h = height / 4;
    uint8_t *out = malloc((size_t)w * h * pages * 4);
    if (!out)
        return 0;
    for (int p = 0; p < pages; p++)
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) {
                int sum[3] = {0}, n = 0;
                for (int i = 0; i < 16; i++) {
                    const uint8_t *t = rgba + (((size_t)p * height + y * 4 + i / 4) * width + x * 4 + i % 4) * 4;
                    if (!t[3])
                        continue;
                    n++;
                    for (int c = 0; c < 3; c++)
                        sum[c] += t[c];
                }
                uint8_t *t = out + (((size_t)p * h + y) * w + x) * 4;
                for (int c = 0; c < 3; c++)
                    t[c] = (uint8_t)(n ? sum[c] / n : 0);
                t[3] = (uint8_t)(n * 255 / 16);
            }
    *atlas = (HvAtlas){out, w, h, pages};
    return 1;
}

// Mean color of a part of the atlas, given in its full-size pixels; returns the visible share.
static float sample(const HvAtlas *a, int page, float u0, float v0, float u1, float v1, float rgb[3])
{
    rgb[0] = rgb[1] = rgb[2] = 0;
    if (page >= a->pages)
        return 0;
    int x0 = (int)(fminf(u0, u1) / 4 + 0.25f), x1 = (int)ceilf(fmaxf(u0, u1) / 4 - 0.25f);
    int y0 = (int)(fminf(v0, v1) / 4 + 0.25f), y1 = (int)ceilf(fmaxf(v0, v1) / 4 - 0.25f);
    if (x1 <= x0)
        x1 = x0 + 1;
    if (y1 <= y0)
        y1 = y0 + 1;
    float weight = 0;
    int n = (x1 - x0) * (y1 - y0);
    if (x0 < 0 || y0 < 0 || x1 > a->width || y1 > a->height)
        return 0;
    for (int y = y0; y < y1; y++)
        for (int x = x0; x < x1; x++) {
            const uint8_t *t = a->texels + (((size_t)page * a->height + y) * a->width + x) * 4;
            for (int c = 0; c < 3; c++)
                rgb[c] += t[c] * t[3];
            weight += t[3];
        }
    if (weight <= 0)
        return 0;
    for (int c = 0; c < 3; c++)
        rgb[c] /= weight * 255;
    return weight / (255.0f * (float)n);
}

static float luminance(const float c[3]) { return c[0] * 0.3f + c[1] * 0.59f + c[2] * 0.11f; }

// Brightness of the four quarters of a face around its mean: 0 darker, 1 even, 2 lighter, 3 lightest.
static int detail(const float quarter[4])
{
    float mean = (quarter[0] + quarter[1] + quarter[2] + quarter[3]) / 4;
    int bits = 0;
    for (int i = 0; i < 4; i++) {
        float v = mean > 0.004f ? (quarter[i] / mean - 1) / 0.15f : 0;
        bits |= (v < -0.5f ? 0 : v < 0.5f ? 1 : v < 1.5f ? 2 : 3) << (i * 2);
    }
    return bits;
}

static int octahedral(float x, float y, float z)
{
    float n = fabsf(x) + fabsf(y) + fabsf(z);
    if (n < 1e-4f) {
        y = n = 1;
        x = z = 0;
    }
    x /= n;
    z /= n;
    if (y < 0) {
        float ox = x;
        x = (1 - fabsf(z)) * (x < 0 ? -1.f : 1.f);
        z = (1 - fabsf(ox)) * (z < 0 ? -1.f : 1.f);
    }
    return (int)((x * 0.5f + 0.5f) * 31 + 0.5f) | (int)((z * 0.5f + 0.5f) * 31 + 0.5f) << 5;
}

typedef struct {
    float min[3], max[3], cross[3], area;
    float uv[4], mask[4]; // extent on the atlas, and of the side mask
    float corner[6][3];   // of its two triangles
    float tint[3], sky, glow[GLOW];
    int page, maskPage;
} Quad;

static int read_quad(Quad *q, const HvMesh *m, int first)
{
    for (int c = 0; c < 3; c++) {
        q->min[c] = 1e9f;
        q->max[c] = -1e9f;
        q->tint[c] = q->glow[c] = 0;
    }
    q->uv[0] = q->uv[1] = q->mask[0] = q->mask[1] = 1e9f;
    q->uv[2] = q->uv[3] = q->mask[2] = q->mask[3] = -1e9f;
    q->sky = 0;
    const HvVertex *v[6] = {0};
    for (int i = 0; i < 6; i++) {
        uint32_t index = m->indices[first + i];
        if (index >= (uint32_t)m->vertexCount)
            return 0;
        v[i] = m->vertices + index;
        for (int c = 0; c < 3; c++) {
            float p = v[i]->position[c] / 512.0f;
            q->corner[i][c] = p;
            q->min[c] = fminf(q->min[c], p);
            q->max[c] = fmaxf(q->max[c], p);
            q->tint[c] += (float)(v[i]->tint >> (c * 8) & 255) / (255 * 6);
            q->glow[c] += (float)(v[i]->light >> (c * 8) & 255) / (255 * 6);
        }
        q->sky += (float)(v[i]->light >> 24) / (255 * 6);
        for (int c = 0; c < 2; c++) {
            q->uv[c] = fminf(q->uv[c], v[i]->uv[c] & 32767);
            q->uv[c + 2] = fmaxf(q->uv[c + 2], v[i]->uv[c] & 32767);
            q->mask[c] = fminf(q->mask[c], v[i]->uv[c + 2] & 32767);
            q->mask[c + 2] = fmaxf(q->mask[c + 2], v[i]->uv[c + 2] & 32767);
        }
    }
    float a[3], b[3];
    for (int c = 0; c < 3; c++) {
        a[c] = (v[1]->position[c] - v[0]->position[c]) / 512.0f;
        b[c] = (v[2]->position[c] - v[0]->position[c]) / 512.0f;
    }
    for (int c = 0; c < 3; c++)
        q->cross[c] = a[(c + 1) % 3] * b[(c + 2) % 3] - a[(c + 2) % 3] * b[(c + 1) % 3];
    q->area = sqrtf(q->cross[0] * q->cross[0] + q->cross[1] * q->cross[1] + q->cross[2] * q->cross[2]);
    if (v[0]->tint >> 30 == FULLBRIGHT || (v[0]->tint >> 24 & 31) == HV_LAVA) {
        q->glow[SHINES] = 1;
        q->glow[0] = q->glow[1] = q->glow[2] = HALF;
    } else
        q->glow[SHINES] = 0;
    q->page = (int)(v[0]->flags >> 2 & 15);
    q->maskPage = (int)(v[0]->flags >> 6 & 15);
    return q->area > 1e-4f;
}

static void normal_of(uint32_t packed, float n[3])
{
    for (int c = 0; c < 3; c++)
        n[c] = (float)(packed >> (c * 8) & 255) / 127.5f - 1;
}

static int main_direction(const float n[3])
{
    int axis = fabsf(n[1]) >= fabsf(n[0]) && fabsf(n[1]) >= fabsf(n[2]) ? 1 : fabsf(n[0]) > fabsf(n[2]) ? 0 : 2;
    return axis * 2 + (n[axis] > 0);
}

// Hytale colors the texture of a block, or lays a colored mask over it (the grass on dirt).
static float surface(const HvAtlas *atlas, const Quad *q, float u0, float v0, float u1, float v1, float rgb[3])
{
    float du = q->uv[2] - q->uv[0], dv = q->uv[3] - q->uv[1];
    float share = sample(atlas, q->page, q->uv[0] + du * u0, q->uv[1] + dv * v0, q->uv[0] + du * u1, q->uv[1] + dv * v1, rgb);
    if (q->mask[2] <= 0) {
        for (int c = 0; c < 3; c++)
            rgb[c] *= q->tint[c];
        return share;
    }
    float mask[3];
    du = q->mask[2] - q->mask[0];
    dv = q->mask[3] - q->mask[1];
    float over = sample(atlas, q->maskPage, q->mask[0] + du * u0, q->mask[1] + dv * v0, q->mask[0] + du * u1,
                        q->mask[1] + dv * v1, mask);
    for (int c = 0; c < 3; c++)
        rgb[c] = rgb[c] * (1 - over) + mask[c] * q->tint[c] * over;
    return share;
}

enum { CELLS = HV_SIDE * HV_SIDE * HV_SIDE };
static int cell(int x, int y, int z) { return x | y << 5 | z << 10; }

// Leaves deep inside a crown are never seen; the others point away from their mass, but for those of low plants.
static void add_leaves(List *out, const Sum *leaf, const uint8_t *solid, const uint8_t *low)
{
    for (int i = 0; i < CELLS; i++) {
        if (leaf[i].weight <= 0)
            continue;
        int p[3] = {i & 31, i >> 5 & 31, i >> 10}, open = 0;
        for (int k = 0; k < 6 && !open; k++) {
            int n[3] = {p[0], p[1], p[2]};
            n[k / 2] += k & 1 ? 1 : -1;
            int outside = n[k / 2] < 0 || n[k / 2] > 31, j = outside ? 0 : cell(n[0], n[1], n[2]);
            open = outside || (leaf[j].weight <= 0 && !solid[j]);
        }
        if (!open)
            continue;
        float d[3] = {0};
        for (int z = -2; z <= 2; z++)
            for (int y = -2; y <= 2; y++)
                for (int x = -2; x <= 2; x++) {
                    int a = p[0] + x, b = p[1] + y, c = p[2] + z;
                    if ((a | b | c) & ~31 || leaf[cell(a, b, c)].weight <= 0)
                        continue;
                    d[0] -= (float)x;
                    d[1] -= (float)y;
                    d[2] -= (float)z;
                }
        int normal = octahedral(d[0], d[1] + 2, d[2]);
        normal = low && low[i] ? HV_LOW : normal >= HV_LOW ? 0 : normal; // 0 is down as well
        push_sum(out, p[0], p[1], p[2], HV_LEAF, normal, &leaf[i], (int)(fminf(leaf[i].weight, 1) * 255));
    }
}

static void accumulate(Sum *s, const float rgb[3], float sky, const float glow[GLOW], float weight)
{
    for (int i = 0; i < GLOW; i++)
        s->glow[i] += glow[i] * weight;
    s->r += rgb[0] * weight;
    s->g += rgb[1] * weight;
    s->b += rgb[2] * weight;
    s->sky += sky * weight;
    s->weight += weight;
}

// What the models of a block show in one direction: as a small picture of how near their surface is to that
// face of the block, 255 at it and 1 at the other one, 0 for nothing. What is too thin for it has its middle.
enum { GRID = 8 };
typedef struct {
    Sum sum;
    float area, u, v, depth; // the last three times the area
    int both;                // there is cloth, with two sides
    uint8_t near[GRID * GRID];
} Side;

typedef struct {
    Side side[6];
} Shape;

// The shapes of the blocks that have any: most have none.
typedef struct {
    int *of; // for each cell, from 1
    Shape *shape;
    int count, capacity, failed;
} Shapes;

static Shape *shape_of(Shapes *s, int at)
{
    if (!s->of[at]) {
        if (s->count == s->capacity) {
            int capacity = s->capacity ? s->capacity * 2 : 256;
            Shape *grown = realloc(s->shape, (size_t)capacity * sizeof *grown);
            if (!grown) {
                s->failed = 1;
                return NULL;
            }
            s->shape = grown;
            s->capacity = capacity;
        }
        memset(&s->shape[s->count], 0, sizeof *s->shape);
        s->of[at] = ++s->count;
    }
    return &s->shape[s->of[at] - 1];
}

// Adds a triangle that lies in one block, given from its corner.
static void add_piece(Side *side, int face, const float corner[3][3], const float rgb[3], float sky, const float glow[GLOW], float share, float area)
{
    int axis = face / 2, across = axis == 0 ? 2 : 0, up = axis == 1 ? 2 : 1, first[2], last[2];
    float u[3], v[3], depth[3];
    for (int i = 0; i < 3; i++) {
        u[i] = corner[i][across], v[i] = corner[i][up];
        depth[i] = fminf(fmaxf(face & 1 ? 1 - corner[i][axis] : corner[i][axis], 0), 1);
        side->u += u[i] * area / 3, side->v += v[i] * area / 3, side->depth += depth[i] * area / 3;
    }
    side->area += area;
    accumulate(&side->sum, rgb, sky, glow, share * area);
    for (int c = 0; c < 2; c++) {
        const float *p = c ? v : u;
        first[c] = (int)fmaxf(ceilf(fminf(fminf(p[0], p[1]), p[2]) * GRID - 0.501f), 0);
        last[c] = (int)fminf(floorf(fmaxf(fmaxf(p[0], p[1]), p[2]) * GRID - 0.499f), GRID - 1);
    }
    float whole = (u[1] - u[0]) * (v[2] - v[0]) - (u[2] - u[0]) * (v[1] - v[0]);
    if (fabsf(whole) < 1e-6f)
        return;
    // The shares of the second and third corner, and how near, change evenly along a row.
    float one = (v[2] - v[0]) / whole / GRID, two = (v[0] - v[1]) / whole / GRID;
    float nearer[2] = {(depth[0] - depth[1]) * 254, (depth[0] - depth[2]) * 254}, nearest = 255.5f - depth[0] * 254;
    for (int y = first[1]; y <= last[1]; y++) {
        float a = ((float)first[0] + 0.5f) / GRID - u[0], b = ((float)y + 0.5f) / GRID - v[0];
        float i = (a * (v[2] - v[0]) - b * (u[2] - u[0])) / whole, j = (b * (u[1] - u[0]) - a * (v[1] - v[0])) / whole;
        for (int x = first[0]; x <= last[0]; x++, i += one, j += two) {
            if (i < -0.001f || j < -0.001f || i + j > 1.001f)
                continue;
            int near = (int)(nearest + nearer[0] * i + nearer[1] * j);
            uint8_t *at = &side->near[y * GRID + x];
            near = near < 1 ? 1 : near > 255 ? 255 : near;
            *at = (uint8_t)(near > *at ? near : *at);
        }
    }
}

// Models lie anywhere in their block, and banners, tents and the like are larger than it: each part goes to
// the block where it is. A slope counts for every direction it can be seen from.
static void add_model(Shapes *shapes, const Quad *q, int block, int face, int both, const float rgb[3], float share)
{
    enum { MOST = 48, FINE = 5 }; // pieces along an edge; for each block
    int own[3] = {block & 31, block >> 5 & 31, block >> 10}, within = 1;
    for (int c = 0; c < 3; c++)
        within &= q->min[c] > (float)own[c] - 0.3f && q->max[c] < (float)own[c] + 1.3f;
    float way = q->cross[face / 2] * (face & 1 ? 1.f : -1.f) < 0 ? -1.f : 1.f;
    for (int half = 0; half < 2; half++) {
        const float(*t)[3] = &q->corner[half * 3];
        float a[3], b[3], n[3], area = 0, longest = 0;
        for (int c = 0; c < 3; c++) {
            a[c] = t[1][c] - t[0][c];
            b[c] = t[2][c] - t[0][c];
            longest = fmaxf(longest, fmaxf(fmaxf(fabsf(a[c]), fabsf(b[c])), fabsf(a[c] - b[c])));
        }
        for (int c = 0; c < 3; c++) {
            n[c] = (a[(c + 1) % 3] * b[(c + 2) % 3] - a[(c + 2) % 3] * b[(c + 1) % 3]) / 2;
            area += n[c] * n[c];
        }
        area = sqrtf(area);
        if (area < 1e-5f)
            continue;
        int parts = within ? 1 : (int)fminf(ceilf(longest * FINE), MOST);
        for (int i = 0; i < parts * parts; i++) {
            // The one with a corner toward the first of the triangle, or the one between three of these.
            int x = i % parts, y = i / parts, turned = x + y >= parts;
            if (turned)
                x = parts - x, y = parts - y;
            float piece[3][3], middle[3] = {0};
            for (int k = 0; k < 3; k++) {
                float u = (float)(x + (k == 1) * (turned ? -1 : 1)) / (float)parts, v = (float)(y + (k == 2) * (turned ? -1 : 1)) / (float)parts;
                for (int c = 0; c < 3; c++) {
                    piece[k][c] = t[0][c] + a[c] * u + b[c] * v;
                    middle[c] += piece[k][c] / 3;
                }
            }
            int p[3], at = block;
            for (int c = 0; c < 3; c++) // a face between two blocks belongs to the one behind it
                p[c] = within ? own[c] : (int)floorf(middle[c] - way * n[c] / area * 0.02f);
            if (!within) {
                if ((p[0] | p[1] | p[2]) & ~31) // it lies in another chunk
                    continue;
                at = cell(p[0], p[1], p[2]);
            }
            for (int k = 0; k < 3; k++)
                for (int c = 0; c < 3; c++)
                    piece[k][c] -= (float)p[c];
            Shape *shape = shape_of(shapes, at);
            for (int c = 0; shape && c < 3; c++) {
                float seen = fabsf(n[c]) / area;
                if (seen < 0.3f)
                    continue;
                int to = c * 2 + (n[c] * way > 0);
                add_piece(&shape->side[to], to, piece, rgb, q->sky, q->glow, share, fabsf(n[c]) / (float)(parts * parts));
                shape->side[to].both |= both;
            }
        }
    }
}

// From, to: quarters of a block. All that there are.
static const uint8_t span[10][2] = {{0, 1}, {0, 2}, {0, 3}, {0, 4}, {1, 2}, {1, 3}, {1, 4}, {2, 3}, {2, 4}, {3, 4}};

// The quarters that something reaches over, on both sides of its middle. What ends right between two is the
// larger for it, and so are its other sides (see quarters): together they make a box.
static int span_of(float mean, float reach)
{
    int from = (int)fmaxf(floorf((mean - reach) * 4 + 0.48f), 0), to = (int)fminf(ceilf((mean + reach) * 4 - 0.48f), 4);
    if (from >= to) { // thinner than a quarter
        from = (int)fminf(fmaxf(mean * 4, 0), 3);
        to = from + 1;
    }
    for (int i = 0; i < 10; i++)
        if (span[i][0] == from && span[i][1] == to)
            return i;
    return 3;
}

static int quarters(float depth) { return (int)(fminf(fmaxf(depth, 0), 1) * 4 + 0.48f); }

// One flat piece for what a block shows in one direction, see HV_PATCH.
static void push_side(List *l, int at, int face, const Shape *shape)
{
    const Side *s = &shape->side[face], *back = &shape->side[face ^ 1];
    int turned = back->both && s->area < back->area * 0.2f && face != HV_YN; // cloth alone, seen from behind
    if (turned)
        s = back;
    // Less than that is lost among its neighbours, but for what shines.
    if (s->sum.weight < (s->sum.glow[SHINES] > s->sum.weight * HALF ? 0.02f : 0.06f))
        return;
    float n = 0, u = 0, v = 0, depth = 0, uu = 0, vv = 0, uv = 0, ud = 0, vd = 0;
    for (int i = 0; i < GRID * GRID; i++) {
        if (!s->near[i])
            continue;
        float a = ((float)(i % GRID) + 0.5f) / GRID, b = ((float)(i / GRID) + 0.5f) / GRID, d = (float)(255 - s->near[i]) / 254;
        n++, u += a, v += b, depth += d;
        uu += a * a, vv += b * b, uv += a * b, ud += a * d, vd += b * d;
    }
    float wide = 0, high = 0, du = 0, dv = 0;
    if (n > 0) {
        u /= n, v /= n, depth /= n;
        uu = uu / n - u * u, vv = vv / n - v * v, uv = uv / n - u * v, ud = ud / n - u * depth, vd = vd / n - v * depth;
        const float cell = 1.f / (GRID * GRID);
        wide = sqrtf(uu * 12 + cell), high = sqrtf(vv * 12 + cell); // as if it were as dense everywhere
        // Fences and lattices are mostly air: as large as what there is of them.
        float full = n * cell / (wide * high) * s->sum.weight / s->area;
        if (full < 0.6f)
            wide *= sqrtf(fmaxf(full, 0.15f) / 0.6f), high *= sqrtf(fmaxf(full, 0.15f) / 0.6f);
        // The plane that fits best.
        uu += 1e-3f, vv += 1e-3f;
        float all = uu * vv - uv * uv;
        if (all > 1e-7f)
            du = (ud * vv - vd * uv) / all, dv = (vd * uu - ud * uv) / all;
    } else
        u = s->u / s->area, v = s->v / s->area, depth = s->depth / s->area;
    if (turned)
        depth = 1 - depth, du = -du, dv = -dv;
    int across = span_of(u, wide / 2), up = span_of(v, high / 2);
    float u0 = span[across][0] * 0.25f - u, u1 = span[across][1] * 0.25f - u, v0 = span[up][0] * 0.25f - v, v1 = span[up][1] * 0.25f - v;
    int plane = quarters(depth + du * u0 + dv * v0) + 5 * quarters(depth + du * u1 + dv * v0) + 25 * quarters(depth + du * u0 + dv * v1);
    push_sum(l, at & 31, at >> 5 & 31, at >> 10, face, (HV_PATCH + across + 10 * up) << 1 | 1, &s->sum, plane);
}

static int is_patch(const HvSurfel *s) { return hv_kind(s) < HV_LEAF && s->place >> 22 & 1 && s->place >> 23 >= HV_PATCH; } // at the finest level

// How much of its face it covers.
static float patch_size(const HvSurfel *s)
{
    int code = (int)(s->place >> 23) - HV_PATCH;
    return (float)((span[code % 10][1] - span[code % 10][0]) * (span[code / 10 % 10][1] - span[code / 10 % 10][0])) / 16;
}

int hv_sunk(const HvSurfel *s, int finest)
{
    if (!finest || !is_patch(s))
        return hv_lowered(s);
    if (hv_kind(s) != HV_YP)
        return 0;
    int plane = (int)(s->color >> 24); // the middle lies between two opposite corners
    return (plane / 5 % 5 + plane / 25) * 255 / 8;
}

int hv_chunk(HvNode *out, const HvMesh mesh[HV_MESHES], const HvAtlas *atlas, int whole)
{
    List list = {0};
    uint8_t *solid = calloc(CELLS, 1);
    Sum *leaf = calloc(CELLS, sizeof *leaf);
    Shapes model = {.of = calloc(CELLS, sizeof *model.of)};
    Sum *plant = calloc(CELLS, sizeof *plant);
    if (!solid || !leaf || !model.of || !plant) {
        free(plant);
        free(solid);
        free(leaf);
        free(model.of);
        return 0;
    }
    int looked = 0, blank = 0; // surfaces, and those without a visible texel
    for (int kind = 0; kind < HV_MESHES; kind++) {
        const HvMesh *m = &mesh[kind];
        for (int i = 0; m->indices && i + 6 <= m->indexCount; i += 6) {
            Quad q;
            float n[3], rgb[3];
            if (!read_quad(&q, m, i))
                continue;
            const HvVertex *v = &m->vertices[m->indices[i]];
            normal_of(v->normal, n);
            int face = main_direction(n), axis = face / 2, effect = (int)(v->tint >> 24 & 31);
            if (kind == HV_MESH_BLOCKS || (kind == HV_MESH_FLUIDS && effect >= 18)) {
                // A whole face of a block; the block is behind it.
                int p[3];
                for (int c = 0; c < 3; c++)
                    p[c] = (int)floorf((q.min[c] + q.max[c]) / 2 + (c == axis ? (face & 1 ? -0.5f : 0.5f) : 0));
                if ((p[0] | p[1] | p[2]) & ~31)
                    continue;
                if (kind == HV_MESH_FLUIDS) {
                    if (face == HV_YN || surface(atlas, &q, 0, 0, 1, 1, rgb) <= 0)
                        continue;
                    if (face != HV_YP && effect <= HV_WATER_LAST)
                        push(&list, p[0], p[1], p[2], face, q.sky, HV_FALL >> 22, rgb, 0x55, q.glow);
                    else if (face == HV_YP)
                        push(&list, p[0], p[1], p[2], HV_WATER, q.sky, effect, rgb, 255, q.glow);
                    continue;
                }
                float quarter[4], sum[3] = {0}, seen = 0;
                for (int k = 0; k < 4; k++) {
                    seen += surface(atlas, &q, (k & 1) * 0.5f, (k >> 1) * 0.5f, (k & 1) * 0.5f + 0.5f, (k >> 1) * 0.5f + 0.5f, rgb);
                    quarter[k] = luminance(rgb);
                    for (int c = 0; c < 3; c++)
                        sum[c] += rgb[c] / 4;
                }
                looked++;
                blank += seen <= 0;
                if (seen <= 0) // invisible, not black
                    continue;
                solid[cell(p[0], p[1], p[2])] = 1;
                push(&list, p[0], p[1], p[2], face, q.sky, 0, sum, detail(quarter), q.glow);
                continue;
            }
            // Models tell their block.
            int c = v->block & 0x7fff;
            float share = surface(atlas, &q, 0, 0, 1, 1, rgb);
            looked++;
            blank += share <= 0;
            if (share <= 0)
                continue;
            if (kind == HV_MESH_MODELS && effect <= 15) // bending in the wind: plants, as one, or leaves
                accumulate(v->flags & 2 ? &plant[c] : &leaf[c], rgb, q.sky, q.glow, share * fminf(q.area, 1));
            else if (kind == HV_MESH_MODELS)
                add_model(&model, &q, c, face, v->block < 0, rgb, share);
        }
    }
    // Other models become up to six flat pieces, one for each direction.
    for (int i = 0; model.count && i < CELLS; i++)
        for (int k = 0; model.of[i] && k < 6; k++)
            push_side(&list, i, k, &model.shape[model.of[i] - 1]);
    list.failed |= model.failed;
    // Plants are small tufts, that fade away with the distance.
    for (int i = 0; mesh[HV_MESH_MODELS].indices && i < CELLS; i++) {
        Sum *s = &plant[i];
        if (s->weight < 0.25f || leaf[i].weight > 0 || solid[i])
            continue;
        leaf[i] = *s;
        scale(&leaf[i], fminf(s->weight * 0.3f, 0.3f) / s->weight);
    }
    free(plant);
    if (mesh[HV_MESH_MODELS].indices)
        add_leaves(&list, leaf, solid, NULL);
    free(solid);
    free(leaf);
    free(model.of);
    free(model.shape);
    if (whole && blank * 4 > looked) { // the textures of these blocks have not come yet
        free(list.list);
        return 0;
    }
    return finish(out, &list);
}

// Up to version 7 the steps were those of the square root, so that a trace of light took the second one, and the first
// one of blue meant hardly any. Version 8 took that from it: at night such land was brighter than the game's, and yellowish.
static void restore_trace(HvSurfel *s, int version)
{
    uint32_t red = s->color & 7, green = s->color >> 8 & 7, blue = s->color >> 17 & 3;
    if (!hv_lit(s) || red > 2 || green > 2 || blue > (version <= 7))
        return;
    if (red == 2 && green == 2)
        s->color = (s->color & 0xfff8f8f8) | 1 | 1 << 8 | HV_LIT;
    s->color &= ~(3u << 17);
    if (!(s->color & 0x0707))
        s->color &= ~HV_LIT;
}

void hv_modernize(HvNode *node, int version, int finest)
{
    for (int i = 0; i < node->total; i++) {
        HvSurfel *s = &node->surfels[i];
        if (version >= 10)
            break; // only its water has no depth yet
        if (version >= 7) {
            // Whole faces for the models, some of them a little lower because they lie in water.
            if (version == 7 && finest && hv_kind(s) < HV_LEAF && s->place >> 22 & 1 && !hv_falls(s, 1))
                s->place &= (1u << 23) - 1;
            restore_trace(s, version);
            continue;
        }
        float glow[GLOW] = {0};
        if (hv_kind(s) == HV_WATER && hv_effect(s) == HV_LAVA)
            glow[SHINES] = 1;
        s->color = with_glow(s->color, glow);
        if (hv_kind(s) < HV_LEAF && s->place >> 31) { // light instead of the detail, for a few versions
            uint32_t light = s->color >> 24;
            s->place &= ~(1u << 31);
            s->color = (s->color & 0xf8f8f8) | (light & 7) | (light >> 3 & 7) << 8 | light >> 6 << 17 | HV_LIT | 0x55u << 24;
            restore_trace(s, version);
        }
        if (finest && hv_kind(s) < HV_LEAF && s->place >> 22 & 1)
            s->place &= (1u << 23) - 1;
    }
}

static int is_crystal(const HvSurfel *s) { return hv_effect(s) > HV_WATER_LAST; }
static int is_object(const HvSurfel *s) { return hv_kind(s) < HV_LEAF && s->place >> 22 & 1; } // at the finest level

int hv_merge(HvNode *out, const HvNode *old, const HvNode *fresh, int mesh)
{
    List list = {0};
    list.capacity = old->total + fresh->total + 1;
    list.list = malloc((size_t)list.capacity * sizeof *list.list);
    if (!list.list)
        return 0;
    for (int i = 0; i < old->total; i++) {
        const HvSurfel *s = &old->surfels[i];
        int kind = hv_kind(s);
        int fall = hv_falls(s, 1), from = kind == HV_WATER || fall ? HV_MESH_FLUIDS : kind == HV_LEAF || s->place >> 22 & 1 ? HV_MESH_MODELS : HV_MESH_BLOCKS;
        if (from != mesh)
            list.list[list.count++] = *s;
    }
    if (fresh->total)
        memcpy(list.list + list.count, fresh->surfels, (size_t)fresh->total * sizeof *list.list);
    list.count += fresh->total;
    return finish(out, &list);
}

int hv_depth_of(float blocks)
{
    int depth = 1;
    while (depth < HV_DEPTHS - 1 && hv_blocks(depth + 1) <= blocks + 0.01f)
        depth++;
    return depth;
}

int hv_keep_depth(HvNode *node, const HvNode *before)
{
    uint8_t *known = NULL;
    int none = 0;
    for (int i = node->total - node->count[HV_WATER]; i < node->total; i++) {
        HvSurfel *s = &node->surfels[i];
        if (hv_depth(s))
            continue;
        if (!known) {
            known = calloc(CELLS, 1);
            for (int k = before->total - before->count[HV_WATER]; known && k < before->total; k++)
                known[before->surfels[k].place & (CELLS - 1)] = (uint8_t)hv_depth(&before->surfels[k]);
        }
        const uint32_t depth = known ? known[s->place & (CELLS - 1)] : 0;
        s->place |= depth << 27;
        none |= !depth;
    }
    free(known);
    return none;
}

int hv_add(HvNode *out, const HvNode *old, const HvNode *more)
{
    List list = {.capacity = old->total + more->total + 1};
    list.list = malloc((size_t)list.capacity * sizeof *list.list);
    uint8_t *there = calloc(CELLS, 1);
    if (!list.list || !there) {
        free(list.list);
        free(there);
        return 0;
    }
    for (int i = 0; i < old->total; i++)
        there[old->surfels[i].place & (CELLS - 1)] |= (uint8_t)(1 << hv_kind(&old->surfels[i]));
    if (old->total)
        memcpy(list.list, old->surfels, (size_t)old->total * sizeof *list.list);
    list.count = old->total;
    for (int i = 0; i < more->total; i++)
        if (!(there[more->surfels[i].place & (CELLS - 1)] >> hv_kind(&more->surfels[i]) & 1))
            list.list[list.count++] = more->surfels[i];
    free(there);
    return finish(out, &list);
}

int hv_guess(HvNode *out, const HvNode *node, const HvSurfel *guess, int count)
{
    List list = {.capacity = node->total + count + 1};
    list.list = malloc((size_t)list.capacity * sizeof *list.list);
    if (!list.list)
        return 0;
    for (int i = 0; i < node->total; i++)
        if (!hv_guessed(&node->surfels[i]))
            list.list[list.count++] = node->surfels[i];
    if (count)
        memcpy(list.list + list.count, guess, (size_t)count * sizeof *guess);
    list.count += count;
    return finish(out, &list);
}

int hv_crown(HvNode *out, const HvNode *node, const uint32_t leaves[CELLS])
{
    List list = {0};
    uint8_t *solid = calloc(CELLS, 1);
    Sum *leaf = calloc(CELLS, sizeof *leaf);
    if (!solid || !leaf) {
        free(solid);
        free(leaf);
        return 0;
    }
    for (int i = 0; i < node->total; i++) {
        const HvSurfel *s = &node->surfels[i];
        if (hv_kind(s) < HV_LEAF)
            solid[s->place & 0x7fff] = 1;
    }
    for (int i = 0; i < CELLS; i++)
        if (leaves[i])
            leaf[i] = (Sum){(float)(leaves[i] & 255) / 255, (float)(leaves[i] >> 8 & 255) / 255, (float)(leaves[i] >> 16 & 255) / 255, 1, 1};
    add_leaves(&list, leaf, solid, NULL);
    free(solid);
    free(leaf);
    HvNode fresh;
    int ok = finish(&fresh, &list) && hv_merge(out, node, &fresh, HV_MESH_MODELS);
    hv_free(&fresh);
    return ok;
}

// Meshes of plants do not tell the ground, nor those of objects the water: each comes in another one.
// Below the surface of the water in the same block, which is a little lower than that.
static void sink(HvSurfel *s)
{
    if (hv_kind(s) == HV_YP) {
        uint32_t plane = s->color >> 24, low = 0;
        for (uint32_t i = 0, by = 1; i < 3; i++, by *= 5)
            low += (plane / by % 5 ? plane / by % 5 : 1) * by;
        s->color = (s->color & 0xffffff) | low << 24;
    } else if (hv_kind(s) != HV_YN) {
        int code = (int)(s->place >> 23) - HV_PATCH, up = code / 10;
        // From n to 4 becomes n to 3, but for the last quarter. A damaged file may hold any code.
        if (up < (int)(sizeof span / sizeof *span) && span[up][1] == 4 && span[up][0] < 3)
            s->place = (s->place & ((1u << 23) - 1)) | (uint32_t)(code - 10 + HV_PATCH) << 23;
    }
}

void hv_bushes(HvNode *node)
{
    uint32_t ground[32][32] = {{0}}, leaves[32][32] = {{0}}, water[32][32] = {{0}}; // a bit for each y
    for (int i = 0; i < node->total; i++) {
        const HvSurfel *s = &node->surfels[i];
        if (hv_kind(s) == HV_YP && !is_object(s))
            ground[hv_z(s)][hv_x(s)] |= 1u << hv_y(s);
        else if (hv_kind(s) == HV_LEAF && s->place >> 22 != HV_POST)
            leaves[hv_z(s)][hv_x(s)] |= 1u << hv_y(s);
        else if (hv_kind(s) == HV_WATER && !is_crystal(s))
            water[hv_z(s)][hv_x(s)] |= 1u << hv_y(s);
    }
    for (int i = 0; i < node->total; i++) {
        HvSurfel *s = &node->surfels[i];
        int x = hv_x(s), y = hv_y(s), z = hv_z(s);
        if (is_patch(s) && water[z][x] >> y & 1)
            sink(s);
        if (hv_kind(s) != HV_LEAF || s->place >> 22 >= HV_LOW || !y || !(ground[z][x] >> (y - 1) & 1))
            continue;
        if (y == 31 || !(leaves[z][x] >> (y + 1) & 1))
            s->place = (s->place & ((1u << 22) - 1)) | (uint32_t)HV_LOW << 22;
    }
}

// Which blocks of the 64^3 area are filled: known at every face, and the same on both sides of
// any boundary without a face. Never across parts: one that was not seen yet has unknown faces.
enum { WIDE = 64, WIDE_CELLS = WIDE * WIDE * WIDE, UNKNOWN = 0, AIR = 1, SOLID = 2 };

static void fill(uint8_t *state, const uint8_t *faces, int *queue)
{
    int head = 0, tail = 0;
    static const int step[6] = {-1, 1, -WIDE, WIDE, -WIDE * WIDE, WIDE * WIDE};
    for (int i = 0; i < WIDE_CELLS; i++)
        if (state[i])
            queue[tail++] = i;
    while (head < tail) {
        int i = queue[head++];
        int p[3] = {i & 63, i >> 6 & 63, i >> 12};
        for (int k = 0; k < 6; k++) {
            if ((p[k / 2] & 31) == (k & 1 ? 31 : 0))
                continue;
            int n = i + step[k];
            if (state[n] || faces[i] >> k & 1 || faces[n] >> (k ^ 1) & 1)
                continue;
            state[n] = state[i];
            queue[tail++] = n;
        }
    }
}

// The surface of a lake keeps its height at every level. Rounded up to whole voxels it would make a
// step from one level to the next, and one would see below the water there.
int hv_water_top(int y, int top) { return ((y & 1) * 255 + top + 1) / 2; }

static void add(Sum *to, const Sum *s)
{
    to->r += s->r, to->g += s->g, to->b += s->b, to->sky += s->sky, to->weight += s->weight;
    for (int i = 0; i < GLOW; i++)
        to->glow[i] += s->glow[i];
}

// How far below the top of a coarse voxel its ground lies. That of the second highest of its four
// columns: flat ground keeps its height at every level, and a lone block does not lift it.
static int lowered(const uint8_t *state, const uint8_t *fine, int i, int highest)
{
    int x = (i & 31) * 2, y = (i >> 5 & 31) * 2, z = (i >> 10) * 2, first = 0, second = 0;
    for (int k = 0; k < 4; k++) {
        int low = (x + (k & 1)) | y << 6 | (z + (k >> 1)) << 12, high = low + WIDE, top = 0;
        if (state[high] == SOLID)
            top = 510 - fine[high];
        else if (state[low] == SOLID)
            top = 255 - fine[low];
        if (top > first)
            second = first, first = top;
        else if (top > second)
            second = top;
    }
    return first ? (510 - (highest || !second ? first : second)) / 2 : 0;
}

// What the 64x64 columns of the area hold, before it gets coarser.
typedef struct {
    uint64_t leaves[WIDE * WIDE], ground[WIDE * WIDE]; // a bit for each y
    int water[WIDE * WIDE];                            // height of the highest surface, in 1/255 of a voxel; 0 for none
} Columns;

static void read_columns(Columns *c, const HvNode *const part[8])
{
    for (int k = 0; k < 8; k++)
        for (int i = 0; part[k] && i < part[k]->total; i++) {
            const HvSurfel *s = &part[k]->surfels[i];
            int at = (hv_x(s) + (k & 1) * 32) | (hv_z(s) + (k >> 2) * 32) << 6, y = hv_y(s) + (k >> 1 & 1) * 32, kind = hv_kind(s);
            if (kind == HV_LEAF && s->place >> 22 != HV_POST)
                c->leaves[at] |= 1ull << y;
            else if (kind == HV_YP && !is_object(s))
                c->ground[at] |= 1ull << y;
            else if (kind == HV_WATER && !is_crystal(s) && y * 255 + (int)(s->color >> 24) > c->water[at])
                c->water[at] = y * 255 + (int)(s->color >> 24);
        }
}

// Whether something this high is below the surface of a lake: not that of one far above it.
static int drowned(const Columns *c, int at, int top) { return top <= c->water[at] && c->water[at] - top < 24 * 255; }

// The ground that leaves stand on, for herbs and bushes of two blocks at most, or -1.
static int stands_on(const Columns *c, int at, int y)
{
    int low = y, high = y;
    while (low > 0 && c->leaves[at] >> (low - 1) & 1)
        low--;
    while (high < WIDE - 1 && c->leaves[at] >> (high + 1) & 1)
        high++;
    return high - low < 2 && low > 0 && c->ground[at] >> (low - 1) & 1 ? low - 1 : -1;
}

int hv_parent(HvNode *out, const HvNode *const part[8], int finest)
{
    List list = {0};
    uint8_t *state = calloc(WIDE_CELLS, 1), *faces = calloc(WIDE_CELLS, 1);
    int *queue = malloc(WIDE_CELLS * sizeof *queue);
    // Per coarse voxel: six faces with four quarters each, leaves, water.
    Sum(*sum)[6][4] = calloc(CELLS, sizeof *sum);
    Sum *leaf = calloc(CELLS, sizeof *leaf), *water = calloc(CELLS, sizeof *water);
    uint8_t *solid = calloc(CELLS, 1), *border = calloc(CELLS, 1), *thin = calloc(CELLS, 1), *kept = calloc(CELLS, 1);
    Sum *post = calloc(CELLS, sizeof *post);
    int *waterEffect = calloc(CELLS, sizeof *waterEffect), *waterTop = calloc(CELLS, sizeof *waterTop), ok = 0;
    uint8_t *waterCount = calloc(CELLS, 1), *bush = calloc(CELLS, 1), *tree = calloc(CELLS, 1);
    uint8_t *fine = calloc(WIDE_CELLS, 1), *low = calloc(CELLS, 1), *open = calloc(CELLS, 1);
    uint8_t *dry = calloc(CELLS, 1), *falls = calloc(CELLS, 1), *pours = calloc(CELLS, 1), *fallen = calloc(WIDE_CELLS, 1);
    Sum *herb = calloc(CELLS, sizeof *herb);
    struct { float sum; int count; } *sounded = calloc(CELLS, sizeof *sounded); // depths of the water
    Columns *columns = calloc(1, sizeof *columns);
    if (!dry || !falls || !pours || !fallen || !herb || !sounded || !columns || !state || !faces || !queue || !sum || !leaf || !water || !solid || !border || !thin || !kept || !post || !waterEffect || !waterTop || !waterCount || !bush || !tree || !fine || !low || !open)
        goto done;
    static const int step[6] = {-1, 1, -WIDE, WIDE, -WIDE * WIDE, WIDE * WIDE};
    read_columns(columns, part);
    for (int k = 0; k < 8; k++) {
        const HvNode *n = part[k];
        for (int i = 0; n && i < n->total; i++) {
            const HvSurfel *s = &n->surfels[i];
            int p[3] = {hv_x(s) + (k & 1) * 32, hv_y(s) + (k >> 1 & 1) * 32, hv_z(s) + (k >> 2) * 32}, kind = hv_kind(s);
            int at = p[0] | p[1] << 6 | p[2] << 12, coarse = cell(p[0] / 2, p[1] / 2, p[2] / 2);
            uint32_t color = hv_rgb(s);
            float rgb[3] = {(color & 255) / 255.f, (color >> 8 & 255) / 255.f, (color >> 16) / 255.f};
            float sky = (s->place >> 18 & 15) / 15.f, glow[GLOW];
            glow_of(s, glow);
            int column = p[0] | p[2] << 6;
            if (kind == HV_LEAF) {
                if (drowned(columns, column, p[1] * 255)) // nobody sees the plants of a lake from afar
                    continue;
                // The game lets its plants sink into the ground with the distance: there are none this far.
                int cover = (int)(s->color >> 24), code = (int)(s->place >> 22);
                if (finest && cover <= HV_PLANT && code != HV_POST)
                    continue;
                // Bushes only color their ground: as voxels they would be larger than they are, and darker.
                int below = finest && code != HV_POST ? stands_on(columns, column, p[1]) : -1;
                if (below >= 0) {
                    accumulate(&herb[cell(p[0] / 2, below / 2, p[2] / 2)], rgb, sky, glow, cover / 255.f);
                    continue;
                }
                tree[coarse] |= !finest && code < HV_LOW;
                accumulate(s->place >> 22 == HV_POST ? &post[coarse] : &leaf[coarse], rgb, sky, glow, (s->color >> 24) / 255.f);
                continue;
            }
            if (kind == HV_WATER) {
                // Colors that still need their tint do not mix with those that have it.
                int effect = hv_effect(s);
                waterCount[coarse]++;
                if (!waterEffect[coarse] || (waterEffect[coarse] > HV_WATER_LAST && !is_crystal(s))) {
                    waterEffect[coarse] = effect;
                    water[coarse] = (Sum){0};
                }
                if (waterEffect[coarse] == effect)
                    accumulate(&water[coarse], rgb, sky, glow, 1);
                if (hv_depth(s)) {
                    sounded[coarse].sum += hv_blocks(hv_depth(s));
                    sounded[coarse].count++;
                }
                int top = hv_water_top(p[1], (int)(s->color >> 24));
                waterTop[coarse] = top > waterTop[coarse] ? top : waterTop[coarse];
                continue;
            }
            // Of something small only what fills much of its block goes on.
            if (finest && is_patch(s) && patch_size(s) < 0.35f)
                continue;
            state[at] = SOLID;
            if (kind == HV_YP || !finest)
                fine[at] = (uint8_t)hv_sunk(s, finest);
            int fall = hv_falls(s, finest);
            falls[coarse] += fall && !fallen[at];
            fallen[at] |= (uint8_t)fall;
            pours[coarse] |= (uint8_t)(fall << kind);
            dry[coarse] |= fall || !drowned(columns, column, p[1] * 255 + 255 - fine[at]);
            // An object is no part of the ground: what it has no face for is open all the same. Else it
            // would go on into the unknown air around it, as large blocks.
            faces[at] |= (uint8_t)(1 << kind | (finest && is_object(s) ? 63 : 0));
            int axis = kind / 2, u = axis == 0 ? 2 : 0, v = axis == 1 ? 2 : 1;
            // What falls lies in front of the rock, and hides it.
            accumulate(&sum[coarse][kind][(p[u] & 1) | (p[v] & 1) << 1], rgb, sky, glow, fall ? 4 : 1);
            border[coarse] |= (uint8_t)(1 << kind);
        }
    }
    // In front of a face there is air, unless something else is known there.
    for (int i = 0; i < WIDE_CELLS; i++)
        for (int k = 0; faces[i] && k < 6; k++) {
            int p[3] = {i & 63, i >> 6 & 63, i >> 12};
            if (faces[i] >> k & 1 && p[k / 2] != (k & 1 ? 63 : 0) && state[i + step[k]] == UNKNOWN)
                state[i + step[k]] = AIR;
        }
    fill(state, faces, queue);
    for (int i = 0; i < CELLS; i++) {
        int x = (i & 31) * 2, y = (i >> 5 & 31) * 2, z = (i >> 10) * 2, n = 0, rests = 0;
        for (int k = 0; k < 8; k++) {
            int at = (x + (k & 1)) | (y + (k >> 1 & 1)) << 6 | (z + (k >> 2)) << 12;
            n += state[at] == SOLID;
            rests |= state[at] == SOLID && !(k & 2) && !(faces[at] >> HV_YN & 1);
        }
        // Ground that starts at the bottom of this node cannot be left to the one below, which
        // may have no surface of its own.
        // Falls are thin and lie on a cliff: a bump there, but a bright one.
        falls[i] = falls[i] > (finest ? 1 : 2) ? falls[i] : 0;
        solid[i] = n + falls[i] >= 4 || (rests && (y == 0 || (y == 32 && !part[(x >> 5) | (z >> 5) << 2])));
        thin[i] = (uint8_t)(solid[i] ? 0 : n);
    }
    // Too little for a voxel. Beside the ground or a cliff it is only a bump, but what stands free,
    // such as trunks, branches and beams, has nothing else in its place and goes on as posts.
    for (int y = 31; y >= 0; y--)
        for (int c = 0; c < 32 * 32; c++) {
            int x = c & 31, z = c >> 5, i = cell(x, y, z), above = y < 31 && kept[i + 32], beside = 0;
            if (!thin[i])
                continue;
            for (int k = 0; k < 18 && !above && !beside; k++) {
                int a = x + k % 3 - 1, b = z + k / 3 % 3 - 1, h = y + k / 9;
                beside = !((a | b | h) & ~31) && solid[cell(a, h, b)];
            }
            if ((!above && (beside || (y && solid[i - 32]))) || !dry[i])
                continue;
            kept[i] = 1;
            Sum all = {0};
            for (int k = 0; k < 24; k++)
                add(&all, &sum[i][k / 4][k % 4]);
            if (all.weight <= 0 || all.sky < all.weight * 0.2f) // nobody sees caves from afar
                continue;
            scale(&all, (float)thin[i] / all.weight);
            // Green ones are crowns that players build of blocks.
            add(all.g > all.r * 1.1f && all.g > all.b * 1.1f ? &leaf[i] : &post[i], &all);
        }
    // The ground keeps its height within its voxels. Not below an overhang: the parts beside it may
    // lie in another node, without a side towards the gap that this would open.
    for (int c = 0; c < 32 * 32; c++) {
        int covered = 0;
        for (int y = 31; y >= 0; y--) {
            int i = cell(c & 31, y, c >> 5), unknown = y == 31 || (y == 15 && !part[(c & 31) >> 4 | c >> 9 << 2 | 2]);
            if (!solid[i])
                continue;
            open[i] = unknown ? border[i] >> HV_YP & 1 : !solid[i + 32];
            low[i] = (uint8_t)(open[i] && !covered ? lowered(state, fine, i, unknown) : 0);
            covered = 1;
            // What lies under water must not come out of it, only because voxels get larger.
            if (waterCount[i] && (!dry[i] || (falls[i] && open[i]))) {
                int under = 255 - waterTop[i] + 48;
                low[i] = (uint8_t)(under > 255 ? 255 : under > low[i] ? under : low[i]);
            }
        }
    }
    for (int i = 0; i < CELLS; i++) {
        int p[3] = {i & 31, i >> 5 & 31, i >> 10};
        for (int k = 0; solid[i] && k < 6; k++) {
            int side = p[k / 2] + (k & 1 ? 1 : -1), child = p[0] >> 4 | p[1] >> 4 << 1 | p[2] >> 4 << 2;
            // Next to a part that is not known, only directions that were really seen.
            int outside = side < 0 || side > 31 || (side >> 4 != p[k / 2] >> 4 && !part[child ^ 1 << (k / 2)]);
            int next = i + (k & 1 ? 1 : -1) * (1 << (k / 2 * 5));
            // What lies beyond may be drawn at another level, with its ground a little lower: the
            // open edge gets a side in any case, or one would see through below it.
            int upright = k / 2 != 1, beyond = !outside && solid[next];
            if (outside ? !(border[i] >> k & 1 || (upright && border[i])) : beyond && !(upright && low[next] > low[i]))
                continue;
            Sum total = {0}, any = {0}, around = {0};
            float quarter[4];
            for (int q = 0; q < 4; q++) {
                Sum s = sum[i][k][q];
                if (!outside) {
                    const Sum *o = &sum[next][k][q];
                    add(&s, o);
                }
                quarter[q] = -1;
                if (s.weight > 0) {
                    float rgb[3] = {s.r / s.weight, s.g / s.weight, s.b / s.weight};
                    quarter[q] = luminance(rgb);
                }
                add(&total, &s);
            }
            for (int d = 0; total.weight <= 0 && d < 24; d++)
                for (int o = 0; o < (outside ? 1 : 2); o++) {
                    const Sum *s = &sum[o ? next : i][d / 4][d % 4];
                    add(&any, s);
                }
            // Deep in a cliff nothing was seen of this part, but the one in front may be gone at this
            // level: the colors around it do.
            for (int n = 0; total.weight <= 0 && any.weight <= 0 && !outside && n < 27; n++) {
                int a = p[0] + n % 3 - 1, b = p[1] + n / 3 % 3 - 1, c = p[2] + n / 9 - 1;
                for (int d = 0; !((a | b | c) & ~31) && d < 24; d++)
                    add(&around, &sum[cell(a, b, c)][d / 4][d % 4]);
            }
            if (total.weight <= 0)
                total = any.weight > 0 ? any : around;
            if (total.weight <= 0)
                continue;
            float rgb[3] = {total.r / total.weight, total.g / total.weight, total.b / total.weight};
            const Sum *h = &herb[i];
            if (k == HV_YP && h->weight > 0) {
                float share = 0.4f * fminf(h->weight / 4, 1), was = luminance(rgb);
                float own[3] = {h->r / h->weight, h->g / h->weight, h->b / h->weight}, light = luminance(own);
                float lift = light > 0.004f ? fmaxf(0.85f * was / light, 1) : 1; // the light between its leaves is lost
                for (int c = 0; c < 3; c++)
                    rgb[c] += share * (fminf(own[c] * lift, 1) - rgb[c]);
                total.r = rgb[0] * total.weight, total.g = rgb[1] * total.weight, total.b = rgb[2] * total.weight;
            }
            for (int q = 0; q < 4; q++)
                if (quarter[q] < 0)
                    quarter[q] = luminance(rgb);
            push_sum(&list, p[0], p[1], p[2], k, low[i] << 1 | (falls[i] && pours[i] >> k & 1), &total, detail(quarter));
        }
        // The edge of a shore belongs to the land, unless there is none: nothing would be drawn.
        if (waterCount[i] >= 2 || (waterCount[i] && !solid[i]))
            push_sum(&list, p[0], p[1], p[2], HV_WATER,
                     waterEffect[i] | (sounded[i].count ? hv_depth_of(sounded[i].sum / (float)sounded[i].count) << 5 : 0), &water[i], waterTop[i]);
        // Coverage from here on is the share of the voxel's surface: four of its blocks fill it.
        if (leaf[i].weight > 0) {
            scale(&leaf[i], fminf(leaf[i].weight / 4, 1) / leaf[i].weight);
            // Grass fades away with the distance; thin crowns must not.
            int ground = solid[i] || ((i >> 5 & 31) && solid[i - 32]);
            bush[i] = (uint8_t)(ground && !tree[i] && ((i >> 5 & 31) == 31 || leaf[i + 32].weight <= 0));
            if (leaf[i].weight < (ground ? 0.2f : 0.03f))
                leaf[i].weight = 0;
        }
        float width = fminf(post[i].weight / 4, 1);
        if (width >= 0.03f && !solid[i] && post[i].weight / 4 > leaf[i].weight * 0.5f)
            push_sum(&list, p[0], p[1], p[2], HV_LEAF, HV_POST, &post[i], (int)(width * 255));
    }
    add_leaves(&list, leaf, solid, bush);
    ok = finish(out, &list);
    list.list = NULL;
done:
    if (!ok)
        free(list.list);
    free(state);
    free(faces);
    free(queue);
    free(sum);
    free(leaf);
    free(water);
    free(solid);
    free(border);
    free(thin);
    free(kept);
    free(post);
    free(waterEffect);
    free(sounded);
    free(waterTop);
    free(waterCount);
    free(bush);
    free(tree);
    free(fine);
    free(low);
    free(open);
    free(dry);
    free(herb);
    free(falls);
    free(pours);
    free(fallen);
    free(columns);
    return ok;
}
