// The part of Cairo's interface that the menu uses, for systems that do not have Cairo. See canvas.c.
#pragma once
typedef struct Surface cairo_surface_t;
typedef struct Canvas cairo_t;
typedef struct Pattern cairo_pattern_t;
typedef struct { int weight; } cairo_font_options_t;
typedef struct { double x_advance; } cairo_text_extents_t;
enum { CAIRO_ANTIALIAS_GRAY, CAIRO_HINT_STYLE_NONE, CAIRO_HINT_METRICS_OFF, CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_NORMAL,
       CAIRO_FONT_WEIGHT_BOLD, CAIRO_FORMAT_ARGB32, CAIRO_LINE_CAP_ROUND, CAIRO_LINE_JOIN_ROUND, CAIRO_STATUS_SUCCESS = 0,
       CAIRO_STATUS_NO_MEMORY = 1, CAIRO_OPERATOR_CLEAR = 0, CAIRO_OPERATOR_OVER = 2 };

cairo_surface_t *cairo_image_surface_create(int format, int width, int height);
unsigned char *cairo_image_surface_get_data(cairo_surface_t *surface);
int cairo_image_surface_get_width(cairo_surface_t *surface);
int cairo_image_surface_get_height(cairo_surface_t *surface);
int cairo_image_surface_get_stride(cairo_surface_t *surface);
void cairo_surface_flush(cairo_surface_t *surface);
static inline void cairo_surface_mark_dirty(cairo_surface_t *surface) { (void)surface; } // it keeps no copy
void cairo_surface_destroy(cairo_surface_t *surface);
cairo_t *cairo_create(cairo_surface_t *surface);
void cairo_destroy(cairo_t *c);
int cairo_status(cairo_t *c);
void cairo_identity_matrix(cairo_t *c);
void cairo_scale(cairo_t *c, double x, double y); // the same for both
void cairo_set_operator(cairo_t *c, int operator);
void cairo_set_source_rgba(cairo_t *c, double r, double g, double b, double a);
void cairo_paint(cairo_t *c);
void cairo_new_path(cairo_t *c);
void cairo_new_sub_path(cairo_t *c);
void cairo_move_to(cairo_t *c, double x, double y);
void cairo_line_to(cairo_t *c, double x, double y);
void cairo_arc(cairo_t *c, double x, double y, double r, double from, double to);
void cairo_close_path(cairo_t *c);
void cairo_fill(cairo_t *c);
void cairo_fill_preserve(cairo_t *c);
void cairo_save(cairo_t *c); // the source and the clip, one level deep
void cairo_restore(cairo_t *c);
void cairo_clip(cairo_t *c); // once between save and restore
cairo_pattern_t *cairo_pattern_create_linear(double x0, double y0, double x1, double y1); // from top to bottom
void cairo_pattern_add_color_stop_rgb(cairo_pattern_t *p, double at, double r, double g, double b); // at 0 and 1
void cairo_pattern_destroy(cairo_pattern_t *p);
void cairo_set_source(cairo_t *c, cairo_pattern_t *p);
void cairo_stroke(cairo_t *c);
void cairo_set_line_width(cairo_t *c, double width);
void cairo_set_line_cap(cairo_t *c, int cap);
void cairo_set_line_join(cairo_t *c, int join); // always round
cairo_font_options_t *cairo_font_options_create(void);
void cairo_font_options_destroy(cairo_font_options_t *options);
void cairo_font_options_set_antialias(cairo_font_options_t *options, int unused);
void cairo_font_options_set_hint_style(cairo_font_options_t *options, int unused);
void cairo_font_options_set_hint_metrics(cairo_font_options_t *options, int unused);
void cairo_font_options_set_variations(cairo_font_options_t *options, const char *variations); // "wght=500"
void cairo_set_font_options(cairo_t *c, const cairo_font_options_t *options);
void cairo_select_font_face(cairo_t *c, const char *family, int slant, int weight);
void cairo_set_font_size(cairo_t *c, double size);
void cairo_text_extents(cairo_t *c, const char *text, cairo_text_extents_t *extents);
void cairo_show_text(cairo_t *c, const char *text);
