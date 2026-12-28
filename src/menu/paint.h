// Shapes and text, drawn with Cairo or with src/canvas in its place.
#pragma once
#include <cairo.h>
#include "menu/image.h"

enum { INK = 0x343A42, MUTED = 0x666D78, FAINT = 0xA3A9B3, LINE = 0xDDE0E5, PAPER = 0xF6F7F9, WHITE = 0xFFFFFF, NIGHT = 0x12171E,
       AMBER = 0xE8930C, AMBER_INK = 0x9A5700, AMBER_TINT = 0xFDF0D9, RED = 0xC93A3A };
enum { LEFT_OF, MIDDLE, RIGHT_OF };
extern cairo_t *dc; // of the picture being drawn

enum { PICTURE_MENU, PICTURE_BUTTONS, PICTURES };
int paint_begin(int picture, double width, double height, double scale); // empties that picture and draws on it
cairo_surface_t *paint_end(void);
void ink(unsigned color, double alpha);
void box(double x, double y, double w, double h, double r, unsigned color, double alpha);
void border(double x, double y, double w, double h, double r, unsigned color, double alpha, double line);
void disc(double x, double y, double r, unsigned color, double alpha);
void stroke(const double (*point)[2], int points, double x, double y, unsigned color, double line);
void panel(double x, double y, double w, double h, double r);
void font(double size, int weight);
double wide(const char *text);
// One line centred on `y`, in a room of `w`, shortened when it does not fit. Returns its width.
double write_line(const char *text, double x, double y, double w, double size, int weight, unsigned color, int side);
void paint_image(const Image *image, double x, double y, double w, double h, double side, double top); // its borders keep their size
int write_lines(const char *text, double x, double y, double w, int lines, double size, unsigned color); // returns 0 when not all of it fits
