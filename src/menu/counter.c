// The frame counter.
#include <math.h>
#include <stdio.h>
#include "menu/paint.h"
#include "menu/rows.h"
#include "menu/views.h"

// The outline of a gauge: thick at first, thin after a step, with a slanted end.
static void gauge(double x, double y, double w, double h, double grow)
{
    double step = x + w * 0.52, thin = h * 0.58;
    cairo_new_path(dc);
    cairo_move_to(dc, x - grow, y - grow);
    cairo_line_to(dc, x + w + grow * 1.6, y - grow);
    cairo_line_to(dc, x + w - thin * 0.6 + grow * 0.6, y + thin + grow);
    cairo_line_to(dc, step + grow * 0.5, y + thin + grow);
    cairo_line_to(dc, step - (h - thin) * 0.8 + grow * 0.5, y + h + grow);
    cairo_line_to(dc, x - grow, y + h + grow);
    cairo_close_path(dc);
}

// Frames of the game like the life of a player: the bar is full when every frame takes as long as
// the others, and shrinks and turns yellow, then red, the more the slowest ones fall behind.
void draw_counter(const MenuFacts *facts)
{
    char text[128];
    double x = 92, y = 12, w = 262, h = 21;
    float full = facts->fps > 0 ? fminf(1, fmaxf(0.03f, facts->low / facts->fps)) : 0;
    // The plate behind it all, cut like the bar.
    cairo_new_path(dc);
    cairo_move_to(dc, 6, 1);
    cairo_line_to(dc, COUNTER_W - 1, 1);
    cairo_line_to(dc, COUNTER_W - 20, 35);
    cairo_line_to(dc, COUNTER_W - 20, COUNTER_H - 1);
    cairo_line_to(dc, 6, COUNTER_H - 1);
    cairo_line_to(dc, 1, COUNTER_H - 6);
    cairo_line_to(dc, 1, 6);
    cairo_close_path(dc);
    ink(0x2B323B, 0.56);
    cairo_fill_preserve(dc);
    ink(WHITE, 0.45);
    cairo_set_line_width(dc, 1);
    cairo_stroke(dc);

    snprintf(text, sizeof text, facts->fps > 0 ? "%.0f" : "--", facts->fps);
    write_line(text, 8, 25, 74, 30, 500, WHITE, MIDDLE);
    write_line("FPS", 8, 51, 74, 12, 700, 0xDDE3EA, MIDDLE);
    box(85, 10, 1, COUNTER_H - 20, 0, WHITE, 0.4);

    gauge(x, y, w, h, 2.5);
    ink(WHITE, 0.92);
    cairo_fill(dc);
    gauge(x, y, w, h, 0.8);
    ink(0x39414B, 1);
    cairo_fill(dc);
    static const unsigned light[3] = {0xB9EE5B, 0xF8E05A, 0xF77C6C}, deep[3] = {0x6FBF1F, 0xDDAE17, 0xCB3527};
    int state = full >= 0.5f ? 0 : full >= 0.25f ? 1 : 2;
    cairo_save(dc);
    gauge(x, y, w, h, -0.6);
    cairo_clip(dc);
    cairo_pattern_t *fill = cairo_pattern_create_linear(0, y, 0, y + h);
    for (int i = 0; i < 2; i++) {
        unsigned c = i ? deep[state] : light[state];
        cairo_pattern_add_color_stop_rgb(fill, i, (c >> 16) / 255.0, (c >> 8 & 255) / 255.0, (c & 255) / 255.0);
    }
    cairo_new_path(dc);
    cairo_move_to(dc, x, y);
    cairo_line_to(dc, x + w * full, y);
    cairo_line_to(dc, x + w * full - h * 0.6, y + h);
    cairo_line_to(dc, x, y + h);
    cairo_close_path(dc);
    cairo_set_source(dc, fill);
    cairo_fill(dc);
    cairo_pattern_destroy(fill);
    cairo_restore(dc);

    if (facts->fps > 0) {
        snprintf(text, sizeof text, "%.1f ms", facts->ms);
        write_line(text, x, 51, 70, 13, 600, WHITE, LEFT_OF);
        snprintf(text, sizeof text, "1%% low %.0f", facts->low);
        write_line(text, x + 70, 51, 86, 13, 600, WHITE, LEFT_OF);
        if (facts->shown > 1) {
            snprintf(text, sizeof text, french() ? "écran %.0f" : "shown %.0f", facts->fps * (float)facts->shown);
            write_line(text, x + 156, 51, COUNTER_W - x - 186, 13, 600, WHITE, RIGHT_OF);
        }
    } else write_line(french() ? "mesure…" : "measuring…", x, 51, 160, 13, 600, WHITE, LEFT_OF);
}
