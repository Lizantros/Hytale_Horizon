// Pictures of the game's interface, read from its own files on the player's computer.
#pragma once
#include <stddef.h>

typedef struct {
    int width, height;
    double density;        // pixels for each unit of the game's interface: 2 for files named @2x
    unsigned char *pixels; // red, green, blue, alpha
} Image;

// PNG with 8 bits for each channel, not interlaced: all that the game has. 0 for anything else.
int image_read(Image *image, const unsigned char *file, size_t size);
void image_sample(const Image *image, double x, double y, float color[4]); // smoothly, premultiplied, from 0 to 1
