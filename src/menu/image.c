// See image.h. Written from the specifications of PNG and of DEFLATE (RFC 1951).
#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "menu/image.h"

typedef struct {
    const unsigned char *at, *end;
    unsigned char *out;
    size_t written, room;
    uint32_t bits;
    int have, failed;
} Stream;

static unsigned take(Stream *s, int count)
{
    while (s->have < count) {
        if (s->at == s->end) {
            s->failed = 1;
            return 0;
        }
        s->bits |= (uint32_t)*s->at++ << s->have;
        s->have += 8;
    }
    unsigned value = s->bits & ((1u << count) - 1);
    s->bits >>= count;
    s->have -= count;
    return value;
}

typedef struct {
    uint16_t count[16], symbol[288];
} Codes;

static void make_codes(Codes *c, const uint8_t *length, int symbols)
{
    int first[16] = {0};
    memset(c->count, 0, sizeof c->count);
    for (int i = 0; i < symbols; i++) c->count[length[i]]++;
    c->count[0] = 0;
    for (int i = 1; i < 16; i++) first[i] = first[i - 1] + c->count[i - 1];
    for (int i = 0; i < symbols; i++)
        if (length[i]) c->symbol[first[length[i]]++] = (uint16_t)i;
}

static int decode(Stream *s, const Codes *c)
{
    int code = 0, first = 0, index = 0;
    for (int length = 1; length < 16 && !s->failed; length++) {
        code |= (int)take(s, 1);
        if (code - first < c->count[length]) return c->symbol[index + code - first];
        index += c->count[length];
        first = (first + c->count[length]) << 1;
        code <<= 1;
    }
    s->failed = 1;
    return 0;
}

static void put(Stream *s, unsigned char byte)
{
    if (s->written < s->room) s->out[s->written++] = byte;
    else s->failed = 1;
}

static void read_codes(Stream *s, Codes *text, Codes *way)
{
    static const uint8_t order[19] = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};
    uint8_t length[320] = {0};
    int texts = (int)take(s, 5) + 257, ways = (int)take(s, 5) + 1, count = (int)take(s, 4) + 4;
    for (int i = 0; i < count; i++) length[order[i]] = (uint8_t)take(s, 3);
    Codes codes;
    make_codes(&codes, length, 19);
    memset(length, 0, sizeof length);
    for (int i = 0; i < texts + ways && !s->failed;) {
        int symbol = decode(s, &codes), again = 1;
        uint8_t value = (uint8_t)symbol;
        if (symbol == 16) value = i ? length[i - 1] : 0, again = 3 + (int)take(s, 2);
        else if (symbol == 17) value = 0, again = 3 + (int)take(s, 3);
        else if (symbol == 18) value = 0, again = 11 + (int)take(s, 7);
        if (i + again > texts + ways) s->failed = 1;
        while (!s->failed && again--) length[i++] = value;
    }
    make_codes(text, length, texts < 288 ? texts : 288);
    make_codes(way, length + texts, ways);
}

static void inflate(Stream *s)
{
    static const uint16_t base[29] = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258};
    static const uint8_t more[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0};
    static const uint16_t far[30] = {1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145,
                                     8193, 12289, 16385, 24577};
    for (int last = 0; !last && !s->failed;) {
        last = (int)take(s, 1);
        unsigned kind = take(s, 2);
        if (kind == 0) {
            s->bits = 0, s->have = 0;
            unsigned length = take(s, 16);
            take(s, 16);
            while (!s->failed && length--) put(s, (unsigned char)take(s, 8));
            continue;
        }
        Codes text = {0}, way = {0};
        if (kind == 1) {
            uint8_t length[288];
            for (int i = 0; i < 288; i++) length[i] = i < 144 ? 8 : i < 256 ? 9 : i < 280 ? 7 : 8;
            make_codes(&text, length, 288);
            memset(length, 5, 30);
            make_codes(&way, length, 30);
        } else if (kind == 2) read_codes(s, &text, &way);
        else s->failed = 1;
        while (!s->failed) {
            int symbol = decode(s, &text);
            if (symbol < 256) put(s, (unsigned char)symbol);
            else if (symbol == 256) break;
            else if (symbol > 285) s->failed = 1;
            else {
                int length = base[symbol - 257] + (int)take(s, more[symbol - 257]), from = decode(s, &way);
                if (from > 29) { s->failed = 1; break; }
                size_t back = far[from] + take(s, from < 2 ? 0 : from / 2 - 1);
                if (back > s->written) s->failed = 1;
                while (!s->failed && length--) put(s, s->out[s->written - back]);
            }
        }
    }
}

static uint32_t big(const unsigned char *at) { return (uint32_t)at[0] << 24 | (uint32_t)at[1] << 16 | (uint32_t)at[2] << 8 | at[3]; }

static int nearest(int a, int b, int c)
{
    int p = a + b - c, x = abs(p - a), y = abs(p - b), z = abs(p - c);
    return x <= y && x <= z ? a : y <= z ? b : c;
}

int image_read(Image *image, const unsigned char *file, size_t size)
{
    static const unsigned char name[8] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n'};
    const unsigned char *palette = NULL, *clear = NULL;
    size_t colors = 0, clears = 0, packed = 0;
    *image = (Image){.density = 1};
    if (size < 45 || memcmp(file, name, 8) || big(file + 8) != 13) return 0;
    const uint32_t width = big(file + 16), height = big(file + 20);
    const int kind = file[25], channels = kind == 6 ? 4 : kind == 2 ? 3 : kind == 4 ? 2 : 1;
    if (!width || !height || width > 4096 || height > 4096 || file[24] != 8 || file[28] || (kind != 0 && kind != 2 && kind != 3 && kind != 4 && kind != 6)) return 0;
    unsigned char *data = malloc(size);
    for (size_t at = 8; data && at + 12 <= size;) {
        const size_t length = big(file + at);
        if (length > size - at - 12) break;
        const unsigned char *part = file + at + 8;
        if (!memcmp(file + at + 4, "PLTE", 4)) palette = part, colors = length / 3;
        else if (!memcmp(file + at + 4, "tRNS", 4)) clear = part, clears = length;
        else if (!memcmp(file + at + 4, "IDAT", 4)) memcpy(data + packed, part, length), packed += length;
        at += length + 12;
    }
    const size_t row = (size_t)width * (size_t)channels, all = (row + 1) * height;
    unsigned char *raw = malloc(all), *pixels = malloc((size_t)width * height * 4);
    int ok = data && raw && pixels && packed > 6 && (kind != 3 || palette);
    if (ok) {
        Stream s = {.at = data + 2, .end = data + packed, .out = raw, .room = all};
        inflate(&s);
        ok = !s.failed && s.written == all;
    }
    for (uint32_t y = 0; ok && y < height; y++) {
        unsigned char *line = raw + y * (row + 1) + 1, *above = y ? line - row - 1 : NULL;
        const int filter = line[-1];
        for (size_t i = 0; i < row; i++) {
            const int a = i >= (size_t)channels ? line[i - (size_t)channels] : 0, b = above ? above[i] : 0, c = above && i >= (size_t)channels ? above[i - (size_t)channels] : 0;
            line[i] = (unsigned char)(line[i] + (filter == 1 ? a : filter == 2 ? b : filter == 3 ? (a + b) / 2 : filter == 4 ? nearest(a, b, c) : 0));
        }
        for (uint32_t x = 0; x < width; x++) {
            const unsigned char *from = line + (size_t)x * (size_t)channels;
            unsigned char *to = pixels + ((size_t)y * width + x) * 4;
            to[3] = channels == 4 ? from[3] : channels == 2 ? from[1] : 255;
            if (kind == 3) {
                if (from[0] < colors) memcpy(to, palette + from[0] * 3, 3);
                else memset(to, 0, 3);
                if (from[0] < clears) to[3] = clear[from[0]];
            } else
                for (int i = 0; i < 3; i++) to[i] = from[channels >= 3 ? i : 0];
        }
    }
    free(data);
    free(raw);
    if (!ok) {
        free(pixels);
        return 0;
    }
    image->width = (int)width, image->height = (int)height, image->pixels = pixels;
    return 1;
}

void image_sample(const Image *image, double x, double y, float color[4])
{
    const double fx = floor(x - 0.5), fy = floor(y - 0.5);
    memset(color, 0, 4 * sizeof *color);
    for (int i = 0; i < 4; i++) {
        int px = (int)fx + (i & 1), py = (int)fy + (i >> 1);
        const float share = (float)(((i & 1) ? x - 0.5 - fx : 1 - (x - 0.5 - fx)) * ((i >> 1) ? y - 0.5 - fy : 1 - (y - 0.5 - fy)));
        px = px < 0 ? 0 : px >= image->width ? image->width - 1 : px;
        py = py < 0 ? 0 : py >= image->height ? image->height - 1 : py;
        const unsigned char *p = image->pixels + ((size_t)py * (size_t)image->width + (size_t)px) * 4;
        const float alpha = (float)p[3] / 255;
        for (int c = 0; c < 3; c++) color[c] += share * alpha * (float)p[c] / 255;
        color[3] += share * alpha;
    }
}
