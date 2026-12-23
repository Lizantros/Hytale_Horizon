// A small painter behind the part of Cairo's interface in cairo.h: paths filled and stroked with
// smooth edges, and text from outlines prepared by tools/bake_font.py. Everything is drawn as filled
// polygons; where they overlap within one path nothing is drawn twice.
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "cairo.h"
#include "core/files.h"

enum { LINES = 16 }; // sampled for each row of pixels; across a row the coverage is exact

struct Surface { int width, height; unsigned char *pixels; };
typedef struct { float x, y; } Point;
typedef struct { int first, closed; } Part; // of a path
typedef struct { float x0, y0, x1, y1; int turn; } Edge; // downwards
struct Pattern { float top, bottom, color[2][4]; };
typedef struct { float color[4]; int shaded; struct Pattern shade; } Source; // color is premultiplied blue, green, red, alpha
struct Canvas {
    cairo_surface_t *surface;
    float *row; // changes of the coverage along a row
    double scale, line, size;
    Source source, saved;
    unsigned char *mask; // how much of each pixel the clip leaves
    int masking;
    int operator, roundCap, weight, failed;
    Point *point;
    Part *part;
    Edge *edge;
    int points, pointRoom, parts, partRoom, edges, edgeRoom;
};

static int room(cairo_t *c, void *array, int count, int *capacity, size_t size)
{
    if (count < *capacity) return 1;
    int more = *capacity ? *capacity * 2 : 256;
    void *grown = realloc(*(void **)array, (size_t)more * size);
    if (!grown) { c->failed = 1; return 0; }
    *(void **)array = grown;
    *capacity = more;
    return 1;
}

// ---- Surfaces and state

cairo_surface_t *cairo_image_surface_create(int format, int width, int height)
{
    (void)format;
    cairo_surface_t *s = calloc(1, sizeof *s);
    if (!s || width < 1 || height < 1 || width > 16384 || height > 16384) return s;
    if ((s->pixels = calloc((size_t)width * (size_t)height, 4))) s->width = width, s->height = height;
    return s;
}
unsigned char *cairo_image_surface_get_data(cairo_surface_t *s) { return s->pixels; }
int cairo_image_surface_get_width(cairo_surface_t *s) { return s->width; }
int cairo_image_surface_get_height(cairo_surface_t *s) { return s->height; }
int cairo_image_surface_get_stride(cairo_surface_t *s) { return s->width * 4; }
void cairo_surface_flush(cairo_surface_t *s) { (void)s; }
void cairo_surface_destroy(cairo_surface_t *s)
{
    if (s) free(s->pixels);
    free(s);
}

cairo_t *cairo_create(cairo_surface_t *surface)
{
    cairo_t *c = calloc(1, sizeof *c);
    if (!c) return NULL;
    c->surface = surface;
    c->scale = 1;
    c->line = 2;
    c->size = 10;
    c->weight = 400;
    c->operator = CAIRO_OPERATOR_OVER;
    c->source.color[3] = 1;
    if (surface && surface->pixels) c->row = calloc((size_t)surface->width + 2, sizeof *c->row);
    return c;
}
void cairo_destroy(cairo_t *c)
{
    if (!c) return;
    free(c->row);
    free(c->mask);
    free(c->point);
    free(c->part);
    free(c->edge);
    free(c);
}
int cairo_status(cairo_t *c) { return c && c->row ? CAIRO_STATUS_SUCCESS : CAIRO_STATUS_NO_MEMORY; }
void cairo_identity_matrix(cairo_t *c) { c->scale = 1; }
void cairo_scale(cairo_t *c, double x, double y) { (void)y; c->scale *= x; }
void cairo_set_operator(cairo_t *c, int operator) { c->operator = operator; }
void cairo_set_line_width(cairo_t *c, double width) { c->line = width; }
void cairo_set_line_cap(cairo_t *c, int cap) { c->roundCap = cap == CAIRO_LINE_CAP_ROUND; }
void cairo_set_line_join(cairo_t *c, int join) { (void)c; (void)join; }
void cairo_set_source_rgba(cairo_t *c, double r, double g, double b, double a)
{
    c->source = (Source){.color = {(float)(b * a), (float)(g * a), (float)(r * a), (float)a}};
}
cairo_pattern_t *cairo_pattern_create_linear(double x0, double y0, double x1, double y1)
{
    (void)x0; (void)x1;
    cairo_pattern_t *p = calloc(1, sizeof *p);
    if (p) p->top = (float)y0, p->bottom = (float)y1;
    return p;
}
void cairo_pattern_add_color_stop_rgb(cairo_pattern_t *p, double at, double r, double g, double b)
{
    if (!p) return;
    float *color = p->color[at > 0.5];
    color[0] = (float)b, color[1] = (float)g, color[2] = (float)r, color[3] = 1;
}
void cairo_pattern_destroy(cairo_pattern_t *p) { free(p); }
void cairo_set_source(cairo_t *c, cairo_pattern_t *p)
{
    if (!p) return;
    c->source.shaded = 1;
    c->source.shade = *p;
    c->source.shade.top *= (float)c->scale;
    c->source.shade.bottom *= (float)c->scale;
}
void cairo_save(cairo_t *c) { c->saved = c->source; }
void cairo_restore(cairo_t *c)
{
    c->source = c->saved;
    free(c->mask);
    c->mask = NULL;
}
void cairo_paint(cairo_t *c) // only to clear
{
    if (c->operator == CAIRO_OPERATOR_CLEAR) memset(c->surface->pixels, 0, (size_t)c->surface->width * (size_t)c->surface->height * 4);
}

// ---- Filling

static void edge(cairo_t *c, Point a, Point b)
{
    if (a.y == b.y || !room(c, &c->edge, c->edges, &c->edgeRoom, sizeof *c->edge)) return;
    c->edge[c->edges++] = a.y < b.y ? (Edge){a.x, a.y, b.x, b.y, 1} : (Edge){b.x, b.y, a.x, a.y, -1};
}

static int by_top(const void *a, const void *b)
{
    float x = ((const Edge *)a)->y0, y = ((const Edge *)b)->y0;
    return (x > y) - (x < y);
}

// Coverage of one sampled line between two places, as changes from pixel to pixel.
static void span(float *row, int width, float from, float to)
{
    if (from < 0) from = 0;
    if (to > (float)width) to = (float)width;
    if (!(to > from)) return;
    int a = (int)from, b = (int)to;
    const float full = 1.0f / LINES;
    if (a == b) { // within one pixel
        row[a] += full * (to - from);
        row[a + 1] -= full * (to - from);
        return;
    }
    float first = full * ((float)(a + 1) - from), last = full * (to - (float)b);
    row[a] += first;
    row[a + 1] += full - first;
    row[b] += last - full;
    row[b + 1] -= last;
}

static void blend(cairo_t *c, int y, int from, int to)
{
    unsigned char *pixel = c->surface->pixels + ((size_t)y * (size_t)c->surface->width + (size_t)from) * 4;
    unsigned char *mask = c->mask ? c->mask + (size_t)y * (size_t)c->surface->width : NULL;
    const Source *s = &c->source;
    float cover = 0, color[4];
    memcpy(color, s->color, sizeof color);
    if (s->shaded) {
        float at = ((float)y + 0.5f - s->shade.top) / fmaxf(s->shade.bottom - s->shade.top, 0.001f);
        at = fminf(1, fmaxf(0, at));
        for (int i = 0; i < 4; i++) color[i] = s->shade.color[0][i] * (1 - at) + s->shade.color[1][i] * at;
    }
    for (int x = from; x < to; x++, pixel += 4) {
        cover += c->row[x];
        c->row[x] = 0;
        if (cover < 0.002f) continue;
        float part = cover > 0.998f ? 1 : cover;
        if (c->masking) {
            mask[x] = (unsigned char)(part * 255 + 0.5f);
            continue;
        }
        if (mask) part *= (float)mask[x] / 255;
        float keep = 1 - color[3] * part;
        for (int i = 0; i < 4; i++) pixel[i] = (unsigned char)(color[i] * part * 255 + (float)pixel[i] * keep + 0.5f);
    }
    c->row[to] = c->row[to + 1 <= c->surface->width + 1 ? to + 1 : to] = 0;
}

// Fills the edges collected, wherever they go around a place at all, and forgets them.
static void fill_edges(cairo_t *c)
{
    typedef struct { float x; int turn; } Cross;
    static Cross *cross;
    static int crossRoom;
    int width = c->surface->width, height = c->surface->height, count = c->edges, begun = 0, active = 0;
    c->edges = 0;
    if (!count || !c->row) return;
    qsort(c->edge, (size_t)count, sizeof *c->edge, by_top);
    float left = 1e9f, right = -1e9f, bottom = -1e9f;
    for (int i = 0; i < count; i++) {
        const Edge *e = &c->edge[i];
        left = fminf(left, fminf(e->x0, e->x1));
        right = fmaxf(right, fmaxf(e->x0, e->x1));
        bottom = fmaxf(bottom, e->y1);
    }
    if (!(right > 0) || !(left < (float)width)) return;
    int x0 = left > 0 ? (int)left : 0, x1 = right < (float)width - 1 ? (int)right + 1 : width;
    int y0 = c->edge[0].y0 > 0 ? (int)c->edge[0].y0 : 0, y1 = bottom < (float)height ? (int)ceilf(bottom) : height;
    for (int y = y0; y < y1; y++) {
        for (int k = 0; k < LINES; k++) {
            float at = (float)y + ((float)k + 0.5f) / LINES;
            // The edges in use stay at the front of those begun.
            while (begun < count && c->edge[begun].y0 <= at) {
                Edge fresh = c->edge[begun];
                c->edge[begun++] = c->edge[active];
                c->edge[active++] = fresh;
            }
            int crossings = 0;
            for (int i = 0; i < active;) {
                const Edge *e = &c->edge[i];
                if (e->y1 <= at) {
                    c->edge[i] = c->edge[--active];
                    continue;
                }
                if (!room(c, &cross, crossings, &crossRoom, sizeof *cross)) return;
                Cross here = {e->x0 + (e->x1 - e->x0) * (at - e->y0) / (e->y1 - e->y0), e->turn};
                int place = crossings++;
                for (; place && cross[place - 1].x > here.x; place--) cross[place] = cross[place - 1];
                cross[place] = here;
                i++;
            }
            for (int i = 0, turns = 0; i < crossings; i++) {
                int before = turns;
                turns += cross[i].turn;
                static float from;
                if (!before) from = cross[i].x;
                else if (!turns) span(c->row, width, from, cross[i].x);
            }
        }
        blend(c, y, x0, x1);
    }
}

// ---- Paths, kept in pixels

static void add(cairo_t *c, float x, float y)
{
    if (room(c, &c->point, c->points, &c->pointRoom, sizeof *c->point)) c->point[c->points++] = (Point){x, y};
}
static void begin_part(cairo_t *c)
{
    if (c->parts && c->part[c->parts - 1].first == c->points) return; // still empty
    if (room(c, &c->part, c->parts, &c->partRoom, sizeof *c->part)) c->part[c->parts++] = (Part){c->points, 0};
}
void cairo_new_path(cairo_t *c) { c->points = c->parts = 0; }
void cairo_new_sub_path(cairo_t *c) { begin_part(c); }
void cairo_move_to(cairo_t *c, double x, double y)
{
    begin_part(c);
    add(c, (float)(x * c->scale), (float)(y * c->scale));
}
void cairo_line_to(cairo_t *c, double x, double y)
{
    if (!c->parts) begin_part(c);
    add(c, (float)(x * c->scale), (float)(y * c->scale));
}
static int arc_steps(double radius, double angle) // off by less than a twentieth of a pixel
{
    int steps = (int)ceil(fabs(angle) * sqrt(fmax(radius, 1)) * 1.6);
    return steps < 2 ? 2 : steps > 256 ? 256 : steps;
}
void cairo_arc(cairo_t *c, double x, double y, double r, double from, double to)
{
    if (!c->parts) begin_part(c);
    int steps = arc_steps(r * c->scale, to - from);
    for (int i = 0; i <= steps; i++) {
        double angle = from + (to - from) * i / steps;
        add(c, (float)((x + r * cos(angle)) * c->scale), (float)((y + r * sin(angle)) * c->scale));
    }
}
void cairo_close_path(cairo_t *c)
{
    if (c->parts) c->part[c->parts - 1].closed = 1;
}

static int part_end(const cairo_t *c, int part) { return part + 1 < c->parts ? c->part[part + 1].first : c->points; }

void cairo_fill_preserve(cairo_t *c)
{
    for (int i = 0; i < c->parts; i++) {
        int first = c->part[i].first, end = part_end(c, i);
        for (int k = first; k < end; k++) edge(c, c->point[k], c->point[k + 1 < end ? k + 1 : first]);
    }
    fill_edges(c);
}
void cairo_fill(cairo_t *c)
{
    cairo_fill_preserve(c);
    cairo_new_path(c);
}
void cairo_clip(cairo_t *c)
{
    free(c->mask);
    c->mask = calloc((size_t)c->surface->width * (size_t)c->surface->height + 1, 1);
    c->masking = c->mask != NULL;
    if (c->masking) cairo_fill_preserve(c);
    c->masking = 0;
    cairo_new_path(c);
}

// All shapes of a stroke turn the same way, so that together they cover each place once.
static void dot(cairo_t *c, Point at, float r)
{
    int steps = arc_steps(r, 2 * M_PI);
    Point last = {at.x + r, at.y};
    for (int i = 1; i <= steps; i++) {
        double angle = 2 * M_PI * i / steps;
        Point next = i == steps ? (Point){at.x + r, at.y} : (Point){at.x + r * (float)cos(angle), at.y + r * (float)sin(angle)};
        edge(c, last, next);
        last = next;
    }
}
void cairo_stroke(cairo_t *c)
{
    float r = (float)(c->line * c->scale / 2);
    for (int i = 0; i < c->parts; i++) {
        int first = c->part[i].first, end = part_end(c, i), closed = c->part[i].closed;
        for (int k = first; k < end; k++) {
            Point a = c->point[k], b = c->point[k + 1 < end ? k + 1 : first];
            int inside = closed || (k > first && k + 1 < end);
            if (inside || c->roundCap) dot(c, a, r);
            if (k + 1 == end && !closed) break;
            float x = b.x - a.x, y = b.y - a.y, length = hypotf(x, y);
            if (length < 1e-4f) continue;
            x *= r / length;
            y *= r / length;
            Point corner[4] = {{a.x + y, a.y - x}, {b.x + y, b.y - x}, {b.x - y, b.y + x}, {a.x - y, a.y + x}};
            for (int e = 0; e < 4; e++) edge(c, corner[e], corner[(e + 1) & 3]);
        }
    }
    fill_edges(c);
    cairo_new_path(c);
}

// ---- Text

cairo_font_options_t *cairo_font_options_create(void)
{
    static cairo_font_options_t only;
    only.weight = 400;
    return &only;
}
void cairo_font_options_destroy(cairo_font_options_t *o) { (void)o; }
void cairo_font_options_set_antialias(cairo_font_options_t *o, int unused) { (void)o; (void)unused; }
void cairo_font_options_set_hint_style(cairo_font_options_t *o, int unused) { (void)o; (void)unused; }
void cairo_font_options_set_hint_metrics(cairo_font_options_t *o, int unused) { (void)o; (void)unused; }
void cairo_font_options_set_variations(cairo_font_options_t *o, const char *text)
{
    const char *at = strstr(text, "wght=");
    if (at) o->weight = atoi(at + 5);
}
void cairo_set_font_options(cairo_t *c, const cairo_font_options_t *o) { c->weight = o->weight; }
void cairo_select_font_face(cairo_t *c, const char *family, int slant, int weight) { (void)c; (void)family; (void)slant; (void)weight; }
void cairo_set_font_size(cairo_t *c, double size) { c->size = size; }

static struct { unsigned char *data; int weights, letters, tried; size_t size, table, outlines; } font;
static unsigned word(size_t at) { return font.data[at] | (unsigned)font.data[at + 1] << 8; }
static unsigned number(size_t at) { return word(at) | word(at + 2) << 16; }

static int font_ready(void)
{
    if (font.tried) return font.data != NULL;
    font.tried = 1;
    font.data = (unsigned char *)read_file("fonts/cantarell.outlines", &font.size);
    if (font.data && font.size > 8 && !memcmp(font.data, "HFNT", 4)) {
        font.weights = (int)word(4);
        font.letters = (int)word(6);
        font.table = 8 + 2 * ((size_t)font.letters + (size_t)font.weights);
        font.outlines = font.table + 6 * (size_t)font.letters * (size_t)font.weights + 4;
        if (font.weights && font.letters && font.outlines <= font.size && font.outlines + number(font.outlines - 4) == font.size) return 1;
    }
    log_line(PROBLEM "menu: files/fonts/cantarell.outlines is missing or broken");
    free(font.data);
    font.data = NULL;
    return 0;
}

static unsigned next_letter(const char **text)
{
    const unsigned char *at = (const unsigned char *)*text;
    unsigned code = *at++;
    int more = code >= 0xF0 ? 3 : code >= 0xE0 ? 2 : code >= 0xC0 ? 1 : 0;
    if (more) code &= 0x3Fu >> more;
    while (more-- && (*at & 0xC0) == 0x80) code = code << 6 | (*at++ & 0x3F);
    *text = (const char *)at;
    return code;
}

// Where the letter is in the table for this weight; a question mark for one the font lacks.
static size_t entry(unsigned letter, int weight)
{
    int low = 0, high = font.letters - 1, best = 0;
    while (low < high) {
        int middle = (low + high) / 2;
        if (word(8 + 2 * (size_t)middle) < letter) low = middle + 1;
        else high = middle;
    }
    if (word(8 + 2 * (size_t)low) != letter) return letter == '?' ? 0 : entry('?', weight);
    for (int i = 1; i < font.weights; i++) {
        int now = (int)word(8 + 2 * (size_t)(font.letters + i)), then = (int)word(8 + 2 * (size_t)(font.letters + best));
        if (abs(now - weight) < abs(then - weight)) best = i;
    }
    return font.table + 6 * ((size_t)best * (size_t)font.letters + (size_t)low);
}

void cairo_text_extents(cairo_t *c, const char *text, cairo_text_extents_t *extents)
{
    unsigned width = 0;
    while (font_ready() && *text) {
        size_t at = entry(next_letter(&text), c->weight);
        if (at) width += word(at);
    }
    extents->x_advance = width * c->size / 1000;
}

static void letter(cairo_t *c, size_t at, float x, float y, float scale)
{
    const unsigned char *data = font.data + font.outlines;
    size_t from = number(at + 2), end = at + 12 <= font.outlines - 4 ? number(at + 8) : number(font.outlines - 4);
    Point start = {0, 0}, pen = {0, 0};
    while (from < end && end <= font.size - font.outlines) {
        int command = data[from++], points = command == 2 ? 3 : 1;
        Point p[3];
        for (int i = 0; i < points; i++, from += 4)
            p[i] = (Point){x + scale * (int16_t)(data[from] | data[from + 1] << 8), y + scale * (int16_t)(data[from + 2] | data[from + 3] << 8)};
        if (command == 0) {
            edge(c, pen, start);
            start = p[0];
        } else if (command == 1) edge(c, pen, p[0]);
        else {
            float bend = hypotf(pen.x - 2 * p[0].x + p[1].x, pen.y - 2 * p[0].y + p[1].y) + hypotf(p[0].x - 2 * p[1].x + p[2].x, p[0].y - 2 * p[1].y + p[2].y);
            int steps = 1 + (int)(sqrtf(bend) * 2);
            Point last = pen;
            for (int i = 1; i <= steps; i++) {
                float t = (float)i / (float)steps, u = 1 - t;
                float a = u * u * u, b = 3 * u * u * t, d = 3 * u * t * t, e = t * t * t;
                Point next = i == steps ? p[2] : (Point){a * pen.x + b * p[0].x + d * p[1].x + e * p[2].x, a * pen.y + b * p[0].y + d * p[1].y + e * p[2].y};
                edge(c, last, next);
                last = next;
            }
        }
        pen = p[points - 1];
    }
    edge(c, pen, start);
}

void cairo_show_text(cairo_t *c, const char *text)
{
    if (!c->points || !font_ready()) return;
    Point pen = c->point[c->points - 1];
    float scale = (float)(c->size * c->scale / 1000);
    while (*text) {
        size_t at = entry(next_letter(&text), c->weight);
        if (!at) continue;
        letter(c, at, pen.x, pen.y, scale);
        fill_edges(c);
        pen.x += scale * (float)word(at);
    }
    cairo_new_path(c);
}
