// See paint.h.
#define _GNU_SOURCE
#include <dlfcn.h>
#include <limits.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "core/files.h"
#include "menu/paint.h"

cairo_t *dc;
static cairo_surface_t *surface;
static struct {
    cairo_t *dc;
    cairo_surface_t *surface;
} pictures[PICTURES];
static double scaled = 1; // of the one being drawn

int paint_begin(int picture, double width, double height, double scale)
{
    dc = pictures[picture].dc;
    surface = pictures[picture].surface;
    scaled = scale;
    int w = (int)ceil(width * scale), h = (int)ceil(height * scale);
    if (!surface || cairo_image_surface_get_width(surface) != w || cairo_image_surface_get_height(surface) != h) {
        if (dc) cairo_destroy(dc);
        if (surface) cairo_surface_destroy(surface);
        surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, w, h);
        dc = cairo_create(surface);
        pictures[picture].dc = dc;
        pictures[picture].surface = surface;
        if (cairo_status(dc) != CAIRO_STATUS_SUCCESS) return 0;
    }
    cairo_identity_matrix(dc);
    cairo_set_operator(dc, CAIRO_OPERATOR_CLEAR);
    cairo_paint(dc);
    cairo_set_operator(dc, CAIRO_OPERATOR_OVER);
    cairo_scale(dc, scale, scale);
    return 1;
}

cairo_surface_t *paint_end(void)
{
    cairo_surface_flush(surface);
    return surface;
}

void ink(unsigned color, double alpha)
{
    cairo_set_source_rgba(dc, (color >> 16) / 255.0, (color >> 8 & 255) / 255.0, (color & 255) / 255.0, alpha);
}

static void outline(double x, double y, double w, double h, double r)
{
    r = fmin(r, fmin(w, h) / 2);
    cairo_new_sub_path(dc);
    for (int corner = 0; corner < 4; corner++) {
        double cx = corner == 0 || corner == 3 ? x + w - r : x + r, cy = corner < 2 ? y + h - r : y + r;
        cairo_arc(dc, cx, cy, r, corner * M_PI_2, (corner + 1) * M_PI_2);
    }
    cairo_close_path(dc);
}

void box(double x, double y, double w, double h, double r, unsigned color, double alpha)
{
    outline(x, y, w, h, r);
    ink(color, alpha);
    cairo_fill(dc);
}

void border(double x, double y, double w, double h, double r, unsigned color, double alpha, double line)
{
    outline(x + line / 2, y + line / 2, w - line, h - line, r);
    ink(color, alpha);
    cairo_set_line_width(dc, line);
    cairo_stroke(dc);
}

void disc(double x, double y, double r, unsigned color, double alpha)
{
    cairo_new_path(dc);
    cairo_arc(dc, x, y, r, 0, 2 * M_PI);
    ink(color, alpha);
    cairo_fill(dc);
}

void stroke(const double (*point)[2], int points, double x, double y, unsigned color, double line)
{
    cairo_new_path(dc);
    for (int i = 0; i < points; i++) cairo_line_to(dc, x + point[i][0], y + point[i][1]);
    ink(color, 1);
    cairo_set_line_width(dc, line);
    cairo_stroke(dc);
}

void panel(double x, double y, double w, double h, double r)
{
    for (int i = 5; i; i--) box(x - i * 1.6, y - i * 1.6 + 3, w + i * 3.2, h + i * 3.2, r + i * 1.6, 0x0B1016, 0.045);
    box(x, y, w, h, r, PAPER, 0.955);
    border(x, y, w, h, r, WHITE, 0.9, 1.2);
}

// Between the borders it is stretched: `side` and `top` are what the borders measure in the picture that is drawn.
void paint_image(const Image *image, double x, double y, double w, double h, double side, double top)
{
    cairo_surface_flush(surface);
    unsigned char *to = cairo_image_surface_get_data(surface);
    const int stride = cairo_image_surface_get_stride(surface), wide = cairo_image_surface_get_width(surface), high = cairo_image_surface_get_height(surface);
    const double borderX = side * image->density, borderY = top * image->density;
    for (int py = (int)fmax(ceil(y * scaled - 0.5), 0); py < high && py + 0.5 < (y + h) * scaled; py++)
        for (int px = (int)fmax(ceil(x * scaled - 0.5), 0); px < wide && px + 0.5 < (x + w) * scaled; px++) {
            double at[2] = {(px + 0.5) / scaled - x, (py + 0.5) / scaled - y}, room[2] = {w, h}, edge[2] = {side, top}, wideEdge[2] = {borderX, borderY};
            const double size[2] = {image->width, image->height};
            for (int i = 0; i < 2; i++) {
                if (at[i] < edge[i]) at[i] *= image->density;
                else if (at[i] > room[i] - edge[i]) at[i] = size[i] - (room[i] - at[i]) * image->density;
                else at[i] = wideEdge[i] + (at[i] - edge[i]) / fmax(room[i] - 2 * edge[i], 1e-6) * (size[i] - 2 * wideEdge[i]);
            }
            float color[4];
            image_sample(image, at[0], at[1], color); // premultiplied
            unsigned char *p = to + py * stride + px * 4;
            for (int i = 0; i < 4; i++) p[i] = (unsigned char)fmin(p[i] * (1 - color[3]) + color[i == 3 ? 3 : 2 - i] * 255 + 0.5, 255);
        }
    cairo_surface_mark_dirty(surface);
}

void font(double size, int weight)
{
#ifdef __linux__
    static int tried;
    if (!tried++) {
        // Cairo already uses fontconfig: the font of the mod needs no installation.
        char path[PATH_MAX + 64];
        snprintf(path, sizeof path, "%s/files/fonts/Cantarell-VF.otf", mod_directory());
        void *library = dlopen("libfontconfig.so.1", RTLD_LAZY | RTLD_LOCAL);
        int (*add)(void *, const unsigned char *) = library ? (int (*)(void *, const unsigned char *))dlsym(library, "FcConfigAppFontAddFile") : NULL;
        if (!add || !add(NULL, (unsigned char *)path)) log_line("menu: using a font of the system");
    }
#endif
    char variation[16];
    snprintf(variation, sizeof variation, "wght=%d", weight);
    cairo_font_options_t *options = cairo_font_options_create();
    cairo_font_options_set_antialias(options, CAIRO_ANTIALIAS_GRAY);
    cairo_font_options_set_hint_style(options, CAIRO_HINT_STYLE_NONE);
    cairo_font_options_set_hint_metrics(options, CAIRO_HINT_METRICS_OFF);
    cairo_font_options_set_variations(options, variation);
    cairo_set_font_options(dc, options);
    cairo_font_options_destroy(options);
    cairo_select_font_face(dc, "Cantarell", CAIRO_FONT_SLANT_NORMAL, weight >= 600 ? CAIRO_FONT_WEIGHT_BOLD : CAIRO_FONT_WEIGHT_NORMAL);
    cairo_set_font_size(dc, size);
}

double wide(const char *text)
{
    cairo_text_extents_t extents;
    cairo_text_extents(dc, text, &extents);
    return extents.x_advance;
}

double write_line(const char *text, double x, double y, double w, double size, int weight, unsigned color, int side)
{
    char shorter[256];
    font(size, weight);
    double width = wide(text);
    if (width > w) {
        size_t length = strnlen(text, sizeof shorter - 4);
        memcpy(shorter, text, length);
        do {
            while (length && ((unsigned char)shorter[--length] & 0xC0) == 0x80) {}
            strcpy(shorter + length, "…");
        } while (length && (width = wide(shorter)) > w);
        text = shorter;
    }
    ink(color, 1);
    cairo_move_to(dc, side == LEFT_OF ? x : side == MIDDLE ? x + (w - width) / 2 : x + w - width, y + size * 0.345);
    cairo_show_text(dc, text);
    return width;
}

int write_lines(const char *text, double x, double y, double w, int lines, double size, unsigned color)
{
    font(size, 400);
    while (*text && lines--) {
        size_t fits = 0;
        char line[512];
        for (size_t at = 0; at < sizeof line - 1; at++) {
            if (text[at] && text[at] != ' ') { line[at] = text[at]; continue; }
            line[at] = 0;
            if (wide(line) > w && fits) break;
            fits = at;
            if (!text[at]) break;
            line[at] = ' ';
        }
        memcpy(line, text, fits);
        line[fits] = 0;
        write_line(line, x, y, w + 4, size, 400, color, LEFT_OF);
        y += size * 1.45;
        text += fits;
        while (*text == ' ') text++;
    }
    return !*text;
}
