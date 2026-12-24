// Finds the game's settings page among what the game draws, and nothing else, at many sizes of the window.
#include <assert.h>
#include <stdio.h>
#include "../src/hook/settings_page.c"

#define DEFINE(name, type) type r_gl##name;
GL_USED(DEFINE)
#undef DEFINE
Proc gl_function(const char *name) { (void)name; return NULL; }
GLuint programs_current_id(void) { return 0; }
int input_free(void) { return 1; }
void log_line(const char *format, ...) { (void)format; }

typedef struct { float top, right, width; } Layout; // where the tabs begin, and the button at the lower right ends
static const Layout PAUSE = {110, 50, 220}, MAIN = {100, 80, 200};

// As the page is drawn: its background, a list with thin lines, the two lines around the tabs and the button.
static int page(Quad *quad, float w, float h, float s, const Layout *a)
{
    int n = 0;
    quad[n++] = (Quad){0, 0, w, h};
    for (int i = 0; i < 12; i++) quad[n++] = (Quad){(w - 920 * s) / 2, (200 + 46 * i) * s, (w + 920 * s) / 2, (201 + 46 * i) * s};
    quad[n++] = (Quad){0, roundf(a->top * s), w, roundf((a->top + 2) * s)};
    quad[n++] = (Quad){0, roundf((a->top + 46) * s), w, roundf((a->top + 48) * s)};
    quad[n++] = (Quad){w - (a->right + a->width) * s, h - 94 * s, w - a->right * s, h - 50 * s};
    return n;
}

// The page for a new world: a title of unknown height, three kinds of world between two lines, and what is below them.
static int new_world(Quad *quad, float w, float h, float s, float title)
{
    const float left = (w - 1319 * s) / 2, top = (204 + title) * s;
    int n = 0;
    quad[n++] = (Quad){0, 0, w, h};
    for (int i = 0; i < 3; i++) quad[n++] = (Quad){left + (float)i * 444 * s, top + 46 * s, left + ((float)i * 444 + 431) * s, top + 531 * s};
    quad[n++] = (Quad){w / 2 - 337 * s, top + 606 * s, w / 2 + 337 * s, top + 650 * s};
    quad[n++] = (Quad){roundf(left), roundf(top), roundf(left + 1319 * s), roundf(top + 2 * s)};
    quad[n++] = (Quad){roundf(left), roundf(top + 579 * s), roundf(left + 1319 * s), roundf(top + 581 * s)};
    return n;
}

int main(void)
{
    static const int size[][2] = {{1280, 720}, {1920, 1080}, {2560, 1440}, {3440, 1440}, {3840, 2160}, {1600, 1200}};
    Quad quad[32];
    SettingsPage found;
    for (int i = 0; i < 6; i++)
        for (int main = 0; main < 2; main++) {
            const float w = (float)size[i][0], h = (float)size[i][1], s = fminf(w / 1920, h / 1080);
            const int n = page(quad, w, h, s, main ? &MAIN : &PAUSE);
            assert(settings_page_from(quad, n, size[i][0], size[i][1], &found) && found.shown == PAGE_SETTINGS);
            printf("%dx%d: %.1f, %.1f, one unit is %.3f pixels\n", size[i][0], size[i][1], found.x, found.y, found.scale);
            assert(fabsf(found.scale - s) < 0.001f && fabsf(found.x - (w - 920 * s) / 2) < 1 && fabsf(found.y - (h - 94 * s)) < 1);
            for (int without = n - 3; without < n; without++) { // each of the three has to be there
                const Quad kept = quad[without];
                quad[without] = (Quad){0};
                assert(!settings_page_from(quad, n, size[i][0], size[i][1], &found));
                quad[without] = kept;
            }
        }
    for (int i = 0; i < 6; i++) {
        const float w = (float)size[i][0], h = (float)size[i][1], s = fminf(w / 1920, h / 1080);
        const int n = new_world(quad, w, h, s, 46);
        assert(settings_page_from(quad, n, size[i][0], size[i][1], &found) && found.shown == PAGE_NEW_WORLD);
        assert(fabsf(found.scale - s) < 0.001f && fabsf(found.x - w / 2 - 347 * s) < 1 && fabsf(found.y - (204 + 46 + 579 + 85) * s) < 1);
        assert(!settings_page_from(quad, n - 1, size[i][0], size[i][1], &found)); // the list of worlds has one line
    }
    assert(!settings_page_from(quad, 0, 1920, 1080, &found));
    puts("PASS: page");
}
