// See settings_page.h.
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include "core/clock.h"
#include "core/log.h"
#include "hook/input.h"
#include "hook/settings_page.h"

enum { QUADS = 1 << 14, MOST_INDICES = QUADS * 6 };
static const double LOOK = 0.25, WATCH = 1.0 / 30; // seconds between two looks: until it is there, and until it is gone

static struct {
    SettingsPage page;
    Quad quad[QUADS]; // of the picture being looked at, from 0 to 1 across the window
    int count, looking;
    double looked;
} s;

SettingsPage settings_page(void) { return s.page; }

static float usual_scale(float found, int units, float width, float height)
{
    const float whole = fminf(width / 1920, height / 1080); // the lines were rounded to pixels
    return fabsf(found - whole) * (float)units < 1.01f ? whole : found;
}

static int new_world_from(const Quad *quad, int count, float w, float h, SettingsPage *page)
{
    enum { LINES = 64, WIDE = 1319, APART = 579 };
    const Quad *line[LINES];
    int lines = 0;
    for (int i = 0; i < count && lines < LINES; i++) {
        const Quad *q = &quad[i];
        const float high = q->y1 - q->y0;
        if (high > 0.5f && high < 9 && q->x1 - q->x0 > w * 0.25f && fabsf(q->x0 + q->x1 - w) < 3)
            line[lines++] = q;
    }
    for (int i = 0; i < lines * lines; i++) {
        const Quad *upper = line[i / lines], *lower = line[i % lines];
        const float found = (lower->y0 - upper->y0) / APART;
        if (found < 0.4f || found > 4 || fabsf(upper->x1 - upper->x0 - WIDE * found) > 4 || fabsf(lower->x1 - lower->x0 - WIDE * found) > 4)
            continue;
        const float scale = usual_scale(found, APART, w, h);
        *page = (SettingsPage){PAGE_NEW_WORLD, w / 2 + 347 * scale, lower->y0 + 85 * scale, scale};
        return 1;
    }
    return 0;
}

static int settings_from(const Quad *quad, int count, float w, float h, SettingsPage *page)
{
    enum { LINES = 64 };
    const Quad *line[LINES];
    int lines = 0;
    for (int i = 0; i < count && lines < LINES; i++) {
        const Quad *q = &quad[i];
        const float high = q->y1 - q->y0;
        if (high > 0.5f && high < 9 && q->x1 - q->x0 > w * 0.5f && q->y1 < h * 0.4f)
            line[lines++] = q;
    }
    for (int i = 0; i < lines * lines; i++) {
        const Quad *upper = line[i / lines], *lower = line[i % lines];
        const float scale = usual_scale((lower->y0 - upper->y0) / 46, 46, w, h);
        if (scale < 0.4f || scale > 4 || fabsf(upper->y1 - upper->y0 - 2 * scale) > 1.01f || fabsf(lower->y1 - lower->y0 - 2 * scale) > 1.01f ||
            fabsf(upper->x0 - lower->x0) > 1 || fabsf(upper->x1 - lower->x1) > 1)
            continue;
        // A button ends at the lower right: 50 from the edge, or 80 in the main menu.
        for (int k = 0; k < count; k++) {
            const Quad *q = &quad[k];
            const float room = (w - q->x1) / scale;
            if (fabsf(h - q->y1 - 50 * scale) > 2 || (fabsf(room - 50) > 2 && fabsf(room - 80) > 2) || q->y1 - q->y0 > 46 * scale)
                continue;
            *page = (SettingsPage){PAGE_SETTINGS, (w - 920 * scale) / 2, h - 94 * scale, scale};
            return 1;
        }
    }
    return 0;
}

int settings_page_from(const Quad *quad, int count, int width, int height, SettingsPage *page)
{
    const float w = (float)width, h = (float)height;
    return settings_from(quad, count, w, h, page) || new_world_from(quad, count, w, h, page);
}

// ---- The quads of the game

static struct {
    PFNGLGETATTRIBLOCATIONPROC attribute;
    PFNGLGETVERTEXATTRIBIVPROC about;
    PFNGLGETVERTEXATTRIBPOINTERVPROC pointer;
    PFNGLGETBUFFERPARAMETERIVPROC buffer;
} get;

static int ready(void)
{
    static int is;
    if (!is) {
        get.attribute = (PFNGLGETATTRIBLOCATIONPROC)gl_function("glGetAttribLocation");
        get.about = (PFNGLGETVERTEXATTRIBIVPROC)gl_function("glGetVertexAttribiv");
        get.pointer = (PFNGLGETVERTEXATTRIBPOINTERVPROC)gl_function("glGetVertexAttribPointerv");
        get.buffer = (PFNGLGETBUFFERPARAMETERIVPROC)gl_function("glGetBufferParameteriv");
        is = get.attribute && get.about && get.pointer && get.buffer ? 1 : -1;
    }
    return is > 0;
}

// Part of a buffer, for the caller to free. NULL when that is not possible now.
static void *read_buffer(GLuint buffer, size_t from, size_t size)
{
    GLint size64 = 0, mapped = 0;
    void *data = NULL;
    r_glBindBuffer(GL_COPY_READ_BUFFER, buffer);
    get.buffer(GL_COPY_READ_BUFFER, GL_BUFFER_SIZE, &size64);
    get.buffer(GL_COPY_READ_BUFFER, GL_BUFFER_MAPPED, &mapped);
    if (!mapped && size && from + size <= (size_t)size64 && (data = malloc(size)))
        r_glGetBufferSubData(GL_COPY_READ_BUFFER, (GLintptr)from, (GLsizeiptr)size, data);
    return data;
}

typedef struct {
    GLint buffer, stride, type, normal, size;
    size_t offset;
} Attribute;

static int read_attribute(GLuint program, const char *name, Attribute *a)
{
    GLint at = get.attribute(program, name);
    void *offset = NULL;
    *a = (Attribute){0};
    if (at < 0) return 0;
    get.about((GLuint)at, GL_VERTEX_ATTRIB_ARRAY_BUFFER_BINDING, &a->buffer);
    get.about((GLuint)at, GL_VERTEX_ATTRIB_ARRAY_STRIDE, &a->stride);
    get.about((GLuint)at, GL_VERTEX_ATTRIB_ARRAY_TYPE, &a->type);
    get.about((GLuint)at, GL_VERTEX_ATTRIB_ARRAY_NORMALIZED, &a->normal);
    get.about((GLuint)at, GL_VERTEX_ATTRIB_ARRAY_SIZE, &a->size);
    get.pointer((GLuint)at, GL_VERTEX_ATTRIB_ARRAY_POINTER, &offset);
    a->offset = (size_t)offset;
    return a->buffer > 0 && a->stride > 0;
}

static float number(const char *at, const Attribute *a, int i)
{
    float f;
    int16_t n;
    uint16_t u;
    switch (a->type) {
    case GL_FLOAT: memcpy(&f, at + i * 4, 4); return f;
    case GL_SHORT: memcpy(&n, at + i * 2, 2); return a->normal ? (float)n / 32767 : (float)n;
    case GL_UNSIGNED_SHORT: memcpy(&u, at + i * 2, 2); return a->normal ? (float)u / 65535 : (float)u;
    default: return NAN;
    }
}

static void add_quads(const char *vertices, const Attribute *a, uint32_t least, const uint32_t *index, int count, const float *m)
{
    for (int i = 0; i + 6 <= count && s.count < QUADS; i += 6) {
        Quad q = {1e9f, 1e9f, -1e9f, -1e9f};
        for (int k = 0; k < 6; k++) {
            const char *at = vertices + (size_t)(index[i + k] - least) * (size_t)a->stride;
            const float x = number(at, a, 0), y = number(at, a, 1), w = m[3] * x + m[7] * y + m[15];
            const float px = ((m[0] * x + m[4] * y + m[12]) / w + 1) / 2, py = (1 - (m[1] * x + m[5] * y + m[13]) / w) / 2;
            q.x0 = fminf(q.x0, px), q.y0 = fminf(q.y0, py), q.x1 = fmaxf(q.x1, px), q.y1 = fmaxf(q.y1, py);
        }
        s.quad[s.count++] = q;
    }
}

void settings_page_draw(GLsizei count, GLenum type, const void *indices)
{
    if (!s.looking || count < 6 || count > MOST_INDICES || !ready()) return;
    const GLuint program = programs_current_id();
    const int wide = type == GL_UNSIGNED_INT ? 4 : 2, elements = type != 0;
    GLint before = 0, matrix = r_glGetUniformLocation(program, "uMVPMatrix"), list = 0;
    Attribute place = {0};
    static int told;
    const int fits = matrix >= 0 && read_attribute(program, "vertPosition", &place) && place.size >= 2 &&
                     (place.type == GL_FLOAT || place.type == GL_SHORT || place.type == GL_UNSIGNED_SHORT) &&
                     (!elements || type == GL_UNSIGNED_INT || type == GL_UNSIGNED_SHORT);
    if (!told++) log_line("interface of the game: places of type %x, %d apart, %s", (unsigned)place.type, place.stride, fits ? "read" : "not known");
    if (!fits) return;
    float m[16];
    r_glGetUniformfv(program, matrix, m);
    r_glGetIntegerv(GL_COPY_READ_BUFFER_BINDING, &before);
    uint32_t *index = malloc((size_t)count * sizeof *index), least = UINT32_MAX, most = 0;
    char *raw = NULL;
    if (elements) {
        r_glGetIntegerv(GL_ELEMENT_ARRAY_BUFFER_BINDING, &list);
        raw = list > 0 ? read_buffer((GLuint)list, (size_t)indices, (size_t)count * (size_t)wide) : NULL;
    }
    for (int i = 0; index && (raw || !elements) && i < count; i++) {
        uint16_t narrow = 0;
        if (!elements) index[i] = (uint32_t)(size_t)indices + (uint32_t)i;
        else if (wide == 4) memcpy(&index[i], raw + (size_t)i * 4, 4);
        else memcpy(&narrow, raw + (size_t)i * 2, 2), index[i] = narrow;
        least = index[i] < least ? index[i] : least;
        most = index[i] > most ? index[i] : most;
    }
    if (least <= most && most - least < (1 << 17)) {
        const size_t end = place.type == GL_FLOAT ? 8 : 4;
        char *vertices = read_buffer((GLuint)place.buffer, place.offset + (size_t)least * (size_t)place.stride, (size_t)(most - least) * (size_t)place.stride + end);
        if (vertices) add_quads(vertices, &place, least, index, count, m);
        free(vertices);
    }
    free(raw);
    free(index);
    r_glBindBuffer(GL_COPY_READ_BUFFER, (GLuint)before);
}

void settings_page_frame(int width, int height)
{
    const double now = seconds();
    if (s.looking) {
        const int was = s.page.shown;
        for (int i = 0; i < s.count; i++) {
            Quad *q = &s.quad[i];
            q->x0 *= (float)width, q->x1 *= (float)width, q->y0 *= (float)height, q->y1 *= (float)height;
        }
        if (!settings_page_from(s.quad, s.count, width, height, &s.page)) s.page = (SettingsPage){0};
        static int told[PAGE_NEW_WORLD + 1];
        if (s.page.shown && !was && !told[s.page.shown]++)
            log_line("%s of the game: found among %d quads, one unit is %.2f pixels, buttons at %.0f, %.0f", s.page.shown == PAGE_SETTINGS ? "settings page" : "page for a new world", s.count, s.page.scale, s.page.x, s.page.y);
        s.looked = now;
    }
    if (!input_free()) s.page = (SettingsPage){0};
    s.looking = input_free() && now - s.looked > (s.page.shown ? WATCH : LOOK);
    s.count = 0;
}
