// The menu without a game: events, what the game sees of them, and pictures of every page.
// Usage: menu <folder of the mod> [folder for PNG files] [folder with pictures as those of the game]
#define _GNU_SOURCE
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/menu/input.c" // for its Event
#include "../src/menu/paint.h"
#include "../src/framegen/cards.h"

typedef union { Event event; char room[128]; } Any;
static double now = 1;
static MenuFacts facts = {.fps = 72, .low = 58, .ms = 13.9f, .shown = 2, .generated = 5, .reflex = 1, .status = "Reflex + DLSS", .cost = 0.84f, .detail = 64,
                          .world = "solo-Mon_monde-default-1a2b3c4d", .here = 431ll << 20, .all = 2362232013ll, .visit = 7};

static int key(int code, int down)
{
    Any any = {.event = {.type = down ? KEY_DOWN : KEY_UP, .key = {.code = (uint32_t)code, .down = (uint8_t)down}}};
    return menu_event(&any);
}
static void tap(int code) { assert(key(code, 1) && key(code, 0)); }
static int mouse(uint32_t type, double x, double y) // in units of the menu
{
    Any any = {.event = {.type = type}};
    float px = (float)(menu.left + x * menu.scale), py = (float)(menu.top + y * menu.scale);
    if (type == MOUSE_MOTION) any.event.motion.x = px, any.event.motion.y = py;
    else any.event.button.button = 1, any.event.button.x = px, any.event.button.y = py;
    return menu_event(&any);
}
static int row_of(int which)
{
    int row = 0;
    while (rows[row].kind == FACT || rows[row].which != which) row++;
    return row;
}
static MenuPicture settle(int w, int h)
{
    MenuPicture picture = {0};
    menu_window((float)w, (float)h);
    for (int i = 0; i < 30; i++) picture = menu_draw(w, h, &facts, now += 0.016);
    return picture;
}
#ifdef CANVAS
// The picture over the same sky, as a PPM file.
static void save(const char *folder, const char *name, int w, int h)
{
    MenuPicture picture = settle(w, h);
    if (!folder) return;
    char path[4200];
    snprintf(path, sizeof path, "%s/%s.ppm", folder, name);
    FILE *file = fopen(path, "wb");
    assert(file);
    fprintf(file, "P6 %d %d 255\n", w, h);
    static const float stop[4][4] = {{0, 0.38f, 0.6f, 0.84f}, {0.55f, 0.8f, 0.88f, 0.93f}, {0.56f, 0.42f, 0.56f, 0.36f}, {1, 0.24f, 0.38f, 0.2f}};
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            float at = ((float)y + 0.5f) / (float)h, over[4] = {0};
            int s = at < stop[1][0] ? 0 : at < stop[2][0] ? 1 : 2, px = x - picture.x - (int)picture.shift, py = y - picture.y;
            if (picture.pixels && px >= 0 && py >= 0 && px < picture.width && py < picture.height)
                for (int i = 0; i < 4; i++) over[i] = picture.pixels[py * picture.stride + px * 4 + i] * picture.alpha;
            for (int i = 0; i < 3; i++) {
                float sky = stop[s][i + 1] + (stop[s + 1][i + 1] - stop[s][i + 1]) * (at - stop[s][0]) / (stop[s + 1][0] - stop[s][0]);
                fputc((int)(sky * (255 - over[3]) + over[2 - i] + 0.5f), file);
            }
        }
    assert(!fclose(file));
}
#else
static void save(const char *folder, const char *name, int w, int h)
{
    MenuPicture picture = settle(w, h);
    if (!folder) return;
    cairo_surface_t *image = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, w, h);
    cairo_t *to = cairo_create(image);
    cairo_pattern_t *sky = cairo_pattern_create_linear(0, 0, 0, h); // a stand-in for the game
    cairo_pattern_add_color_stop_rgb(sky, 0, 0.38, 0.6, 0.84);
    cairo_pattern_add_color_stop_rgb(sky, 0.55, 0.8, 0.88, 0.93);
    cairo_pattern_add_color_stop_rgb(sky, 0.56, 0.42, 0.56, 0.36);
    cairo_pattern_add_color_stop_rgb(sky, 1, 0.24, 0.38, 0.2);
    cairo_set_source(to, sky);
    cairo_paint(to);
    if (picture.pixels) {
        cairo_set_source_surface(to, paint_end(), picture.x + picture.shift, picture.y);
        cairo_paint_with_alpha(to, picture.alpha);
    }
    char path[4200];
    snprintf(path, sizeof path, "%s/%s.png", folder, name);
    assert(cairo_surface_write_to_png(image, path) == CAIRO_STATUS_SUCCESS);
    cairo_pattern_destroy(sky);
    cairo_destroy(to);
    cairo_surface_destroy(image);
}
#endif

static const char *picture; // a folder with the pictures of the game, or NULL
static char *from_folder(const char *name, size_t *size)
{
    char path[4200];
    snprintf(path, sizeof path, "%s/%s", picture, name);
    FILE *file = fopen(path, "rb");
    if (!file) return NULL;
    char *text = malloc(1 << 16);
    *size = fread(text, 1, 1 << 16, file);
    fclose(file);
    return text;
}
static int others, shows;
static void note_open(void) { others++; }
static int tell_open(void) { return shows; }
static int at(uint32_t type, float x, float y)
{
    Any any = {.event = {.type = type}};
    if (type == MOUSE_MOTION) any.event.motion.x = x, any.event.motion.y = y;
    else any.event.button.button = 1, any.event.button.x = x, any.event.button.y = y;
    return menu_event(&any);
}
static void save_buttons(const char *folder, const char *name, const MenuPicture *p)
{
    char path[4200];
    snprintf(path, sizeof path, "%s/%s.ppm", folder, name);
    FILE *file = fopen(path, "wb");
    assert(file);
    fprintf(file, "P6 %d %d 255\n", p->width, p->height);
    for (int i = 0; i < p->width * p->height; i++) {
        const unsigned char *from = p->pixels + i / p->width * p->stride + i % p->width * 4;
        for (int c = 2; c >= 0; c--) fputc(from[c] + 20 * (255 - from[3]) / 255, file);
    }
    fclose(file);
}

int main(int argc, char **argv)
{
    assert(argc > 1 && sizeof(Event) <= 128);
    const char *folder = argc > 2 ? argv[2] : NULL;
    picture = argc > 3 ? argv[3] : NULL;
#ifdef _WIN32
    _putenv_s("HORIZON_DIR", argv[1]);
#else
    setenv("HORIZON_DIR", argv[1], 1);
#endif
    enum { HOME = 74, W = 26, CTRL = 224, ESC = 41 };
    unsigned char keys[512] = {[W] = 1};

    // Closed: everything is the game's.
    assert(!settle(1920, 1080).pixels && !key(W, 1) && !menu_captures() && !mouse(BUTTON_DOWN, 0, 0));
    // Open: the game sees nothing, except the release of what it saw pressed.
    tap(HOME);
    assert(menu_captures() && settle(1920, 1080).alpha == 1 && !key(W, 0) && !mouse(BUTTON_UP, 0, 0));
    assert(key(W, 1) && mouse(MOUSE_MOTION, 300, 300));
    menu_keys(keys, 512);
    assert(!keys[W]);
    // Held Ctrl lends the controls to the game, which never sees Ctrl.
    assert(key(CTRL, 1) && !menu_captures() && key(W, 0) && !key(W, 1) && !mouse(BUTTON_DOWN, 300, 300));
    keys[W] = keys[CTRL] = 1;
    menu_keys(keys, 512);
    assert(keys[W] && !keys[CTRL] && settle(1920, 1080).alpha < 0.5f);
    assert(key(CTRL, 0) && menu_captures() && !key(W, 0));

    // A key that the game has seen go down stays the game's when Ctrl is let go first, or the menu opens meanwhile: it
    // sees none of the repeats, but the release.
    Any repeats = {.event = {.type = KEY_DOWN, .key = {.code = W, .down = 1, .repeat = 1}}};
    assert(key(CTRL, 1) && !key(W, 1) && !menu_event(&repeats) && key(CTRL, 0) && menu_event(&repeats) && !key(W, 0));
    tap(HOME);
    assert(!key(W, 1) && !menu_event(&repeats));
    tap(HOME);
    assert(menu_captures() && menu_event(&repeats) && !key(W, 0));

    // F9 hides distant terrain and Ctrl+F9 compares, with the menu open or not; the game sees neither.
    assert(key(66, 1) && key(66, 0) && menu_hides() && !menu_compares() && key(66, 1) && key(66, 0) && !menu_hides());

    // Each help text has room, in both languages, and a little more: other computers have wider fonts.
    assert(wide("a") > 1); // while something is drawn on
    for (int language = 1; language <= 2; language++) {
        setting[SET_LANGUAGE] = language;
        for (int row = 0; row < ROWS_COUNT; row++) {
            if (rows[row].kind == FACT || write_lines(SAY(rows[row].help), PANEL + 32, FOOT + 50, (PANEL_W - 64) * 0.92, HELP_LINES, 14, MUTED)) continue;
            fprintf(stderr, "too long: %s\n", SAY(rows[row].help));
            assert(0);
        }
    }
    setting[SET_LANGUAGE] = 1;

    // The mouse: arrows of a choice, a page, a switch.
    settle(1920, 1080);
    double middle = PANEL + PANEL_W - 32 - CONTROL_W / 2.0, distance = ROWS + ROW * 1.5;
    mouse(BUTTON_DOWN, middle + 100, distance);
    assert(setting[SET_DISTANCE] == 4096);
    mouse(BUTTON_DOWN, middle + 100, distance);
    mouse(BUTTON_DOWN, middle + 100, distance);
    assert(setting[SET_DISTANCE] == 8192); // the last one
    mouse(BUTTON_DOWN, middle - 100, distance);
    mouse(BUTTON_DOWN, middle - 100, distance);
    assert(setting[SET_DISTANCE] == 2048);
    // A row of its own for each part of the looks.
    mouse(BUTTON_DOWN, RAIL, rail_y(PAGE_LOOKS));
    assert(menu.page == PAGE_LOOKS && setting[SET_SMOOTH] == 1);
    mouse(BUTTON_DOWN, middle, row_top(row_of(SET_SMOOTH)) + ROW / 2.0);
    assert(setting[SET_SMOOTH] == 0 && chosen_row(PAGE_LOOKS) == row_of(SET_SMOOTH));
    tap(76);
    assert(setting[SET_SMOOTH] == 1);
    mouse(BUTTON_DOWN, RAIL, rail_y(PAGE_INTERFACE));
    assert(menu.page == PAGE_INTERFACE);
    mouse(BUTTON_DOWN, middle, ROWS + ROW * 0.5);
    assert(setting[SET_COUNTER] == 1);
    mouse(BUTTON_UP, 0, 0);

    // The keyboard: pages, choices, the limit of the graphics card, default.
    for (int i = 0; i < 4; i++) tap(43);
    assert(menu.page == PAGE_SMOOTHNESS && chosen_row(menu.page) == row_of(SET_FRAMEGEN));
    facts.generated = 1;
    settle(1920, 1080);
    tap(79); tap(79);
    assert(setting[SET_FRAMEGEN] == 1);
    setting[SET_FRAMEGEN] = 5; // chosen with another card: it counts as the most that this one can do
    assert(row_index(SET_FRAMEGEN) == 1);
    tap(80);
    assert(setting[SET_FRAMEGEN] == 0);
    tap(79);
    facts.generated = 5;
    settle(1920, 1080);
    tap(79);
    assert(setting[SET_FRAMEGEN] == 2);
    tap(76);
    assert(setting[SET_FRAMEGEN] == 0);
    tap(81);
    assert(chosen_row(menu.page) == row_of(SET_REFLEX));
    tap(79);
    assert(setting[SET_REFLEX] == 1);
    assert(card_generates("NVIDIA GeForce RTX 5070 Ti Laptop GPU/PCIe/SSE2") && card_generates("NVIDIA RTX PRO 6000") &&
           !card_generates("NVIDIA GeForce RTX 3080/PCIe/SSE2") && !card_generates("Quadro RTX 6000/PCIe/SSE2") &&
           !card_generates("NVIDIA GeForce GTX 1660/PCIe/SSE2"));
    // Without the optional part its page is gone, and with Reflex alone the row of generation.
    facts.generated = 0;
    settle(1920, 1080);
    assert(menu.page == PAGE_SMOOTHNESS && chosen_row(menu.page) == row_of(SET_REFLEX) && row_top(row_of(SET_REFLEX)) == ROWS && !row_shown(row_of(SET_FRAMEGEN)));
    facts.reflex = 0;
    settle(1920, 1080);
    assert(menu.page == PAGE_TERRAIN);
    tap(43); tap(43);
    assert(menu.page == PAGE_INTERFACE && rail_y(PAGE_LOOKS) + STEP == rail_y(PAGE_INTERFACE));
    save(folder, "without", 1920, 1080);
    facts.generated = 5;
    facts.reflex = 1;
    settle(1920, 1080);

    // The page of the data. Nothing is cleared without a yes to the question, and a double click is a no.
    enum { ENTER = 40, LEFT = 80, RIGHT = 79, DOWN = 81, UP = 82 };
    assert(!menu_measures());
    mouse(BUTTON_DOWN, RAIL, rail_y(PAGE_DATA));
    assert(menu_measures() && chosen_row(PAGE_DATA) == row_of(ACT_CLEAR));
    double clear = row_top(row_of(ACT_CLEAR)) + ROW / 2.0, no = middle + 60, yes = middle - 60;
    mouse(BUTTON_DOWN, yes, clear);
    assert(!menu.asking);
    mouse(BUTTON_DOWN, no, clear);
    assert(menu.asking && !menu_clears());
    mouse(BUTTON_DOWN, no, clear);
    assert(!menu.asking && !menu_clears());
    mouse(BUTTON_DOWN, no, clear);
    mouse(BUTTON_DOWN, yes, clear);
    assert(!menu.asking && menu_clears() == 7 && !menu_clears());
    tap(ENTER); tap(ENTER);
    assert(!menu.asking && !menu_clears());
    tap(ENTER); tap(LEFT); tap(RIGHT); tap(ENTER);
    assert(!menu.asking && !menu_clears());
    assert(key(ENTER, 1));
    Any held = {.event = {.type = KEY_DOWN, .key = {.code = ENTER, .down = 1, .repeat = 1}}};
    assert(menu_event(&held) && menu.asking && key(ENTER, 0));
    tap(ESC);
    assert(menu_captures() && !menu.asking);
    tap(ENTER); tap(LEFT); tap(ENTER);
    assert(menu_clears() == 7);
    // The question is about one world: in the next one it is gone. Without a world there is nothing to clear.
    tap(ENTER); tap(LEFT);
    facts.visit = 8;
    settle(1920, 1080);
    assert(!menu.asking);
    tap(ENTER); tap(LEFT); tap(43); tap(75); tap(ENTER);
    assert(menu.asking && !menu_clears());
    facts.visit = 0;
    settle(1920, 1080);
    tap(ENTER); tap(LEFT); tap(ENTER);
    assert(!menu.asking && !menu_clears());
    facts.visit = 7;
    settle(1920, 1080);
    tap(DOWN);
    assert(!menu_copies());
    tap(ENTER);
    assert(menu_copies() && !menu_copies());
    menu_did(ACT_COPY, 1);
    assert(menu.did == ACT_COPY);
    tap(76); tap(UP);
    assert(!menu.did && chosen_row(PAGE_DATA) == row_of(ACT_CLEAR));

    // Everything is on disk.
    int kept[SETTINGS];
    memcpy(kept, setting, sizeof kept);
    memset(setting, 0, sizeof setting);
    settings_load();
    setting[SET_FRAMEGEN] = kept[SET_FRAMEGEN];
    assert(setting[SET_DISTANCE] == 2048 && setting[SET_REFLEX] == 1 && setting[SET_KEY] == HOME);
    setting[SET_FRAMEGEN] = 1;

    mouse(MOUSE_MOTION, 0, 0);
    for (int language = 1; language < 3; language++)
        for (int page = 0; page < PAGES; page++) {
            char name[32];
            setting[SET_LANGUAGE] = language;
            menu.page = page;
            menu.dirty = 1;
            snprintf(name, sizeof name, "%s-%d", language == 1 ? "en" : "fr", page + 1);
            save(folder, name, 1920, 1080);
        }
    for (int row = 0; row < ROWS_COUNT; row++) // no row may lie over the text at the foot, nor over another one
        assert(row_top(row) + row_high(row) <= FOOT && (!row || rows[row].page != rows[row - 1].page || row_top(row) >= row_top(row - 1)));
    // It fits every window.
    const int sizes[][2] = {{800, 600}, {1280, 720}, {2560, 1440}, {3440, 1440}, {1080, 1920}, {3840, 2160}};
    for (int i = 0; i < 6; i++) {
        MenuPicture picture = settle(sizes[i][0], sizes[i][1]);
        assert(picture.x >= 0 && picture.y >= 0 && picture.x + picture.width <= sizes[i][0] + 1 && picture.y + picture.height <= sizes[i][1] + 1);
    }
    save(folder, "small", 800, 600);
    for (int language = 1; language < 3; language++) {
        setting[SET_LANGUAGE] = language;
        menu.page = PAGE_DATA;
        menu.selected[PAGE_DATA] = row_of(ACT_CLEAR);
        menu.asking = menu.dirty = 1;
        save(folder, language == 1 ? "en-asking" : "fr-asking", 1920, 1080);
        menu.selected[PAGE_DATA] = row_of(ACT_COPY);
        menu.asking = 0;
        menu_did(ACT_COPY, 1);
        save(folder, language == 1 ? "en-copied" : "fr-copied", 1920, 1080);
    }
    for (int language = 1; language < 3; language++) {
        setting[SET_LANGUAGE] = language;
        menu_select(SET_AHEAD);
        save(folder, language == 1 ? "en-ahead" : "fr-ahead", 1920, 1080);
    }
    setting[SET_LANGUAGE] = 1;
    setting[SET_TARGET] = 60;
    menu.page = PAGE_LOOKS;
    menu.selected[PAGE_LOOKS] = row_of(SET_TARGET);
    menu.dirty = 1;
    save(folder, "automatic", 1920, 1080);
    setting[SET_TARGET] = 0;
    // Escape closes it, and the game does not see that Escape.
    assert(key(ESC, 1) && !menu_captures());
    keys[ESC] = 1;
    menu_keys(keys, 512);
    assert(!keys[ESC] && key(ESC, 0) && !key(ESC, 1));
    save(folder, "counter", 1920, 1080);

    // A picture of the game, and what cannot be one.
    Image image;
    size_t size = 0;
    unsigned char *file = picture ? (unsigned char *)from_folder("Buttons/Secondary@2x.png", &size) : NULL;
    if (picture) {
        assert(file && image_read(&image, file, size) && image.width == 60 && image.height == 88);
        for (int i = 0; i < 60 * 88; i++) { // as tests/menu.sh made it
            const int x = i % 60, y = i / 60, expected[4] = {x * 4, y * 2, (x * y) & 255, x < 4 ? 0 : 255};
            for (int c = 0; c < 4; c++) assert(image.pixels[i * 4 + c] == expected[c]);
        }
        free(image.pixels);
        for (size_t cut = 0; cut + 24 < size; cut += 7) assert(!image_read(&image, file, cut));
        for (size_t i = 41; i < size; i += 3) { // damaged: anything but a crash
            file[i] ^= 0x55;
            if (image_read(&image, file, size)) free(image.pixels);
            file[i] ^= 0x55;
        }
        free(file);
        menu_game_files(from_folder);
    }
    // The buttons on the settings page: hidden without it, and while another mod shows its menu.
    MenuButtons place = {1, 500, 986, 1};
    at(BUTTON_UP, 0, 0); // still held from before
    assert(!menu_register("", note_open, tell_open) && !menu_register("Mizue", NULL, tell_open));
    assert(menu_register("Mizue", note_open, tell_open) && menu_register("Mizue", note_open, tell_open));
    settle(1920, 1080);
    assert(!menu_buttons(&(MenuButtons){0}).pixels);
    MenuPicture buttons = menu_buttons(&place);
    assert(buttons.pixels && buttons.changed && buttons.x == 500 && buttons.y == 986 && buttons.height == 44 && buttons.width == 364);
    assert(!menu_buttons(&place).changed);
    if (folder) save_buttons(folder, "buttons", &buttons);
    assert(!at(MOUSE_MOTION, 520, 1000) && menu_buttons(&place).changed); // lit up, and the game sees the pointer too
    assert(!at(BUTTON_DOWN, 677, 1000) && !at(BUTTON_UP, 677, 1000));     // between the two
    assert(at(BUTTON_DOWN, 700, 1000) && !others && at(BUTTON_UP, 700, 1000) && others == 1);
    assert(at(BUTTON_DOWN, 700, 1000) && at(BUTTON_UP, 10, 10) && others == 1); // let go elsewhere
    shows = 1;
    assert(!menu_buttons(&place).pixels && !at(BUTTON_DOWN, 700, 1000) && !at(BUTTON_UP, 700, 1000) && others == 1);
    shows = 0;
    assert(menu_buttons(&place).pixels && at(BUTTON_DOWN, 520, 1000) && at(BUTTON_UP, 520, 1000) && menu_captures());
    assert(!menu_buttons(&place).pixels);
    // Where a new world is made, there is one button, which tells how much land comes and leads to that choice.
    menu.open = 0;
    menu.page = PAGE_DATA;
    MenuButtons creating = {BUTTONS_NEW_WORLD, 1307, 868, 1};
    for (int chunks = 0; chunks <= 128; chunks += 128) {
        setting[SET_AHEAD] = chunks;
        buttons = menu_buttons(&creating);
        assert(buttons.pixels && buttons.changed && buttons.width == 274 && buttons.x == 1307);
        if (folder) save_buttons(folder, chunks ? "ahead" : "ahead-off", &buttons);
    }
    assert(!at(BUTTON_DOWN, 1307 + 290, 880) && !at(BUTTON_UP, 1307 + 290, 880));
    assert(at(BUTTON_DOWN, 1500, 880) && at(BUTTON_UP, 1500, 880) && menu_captures());
    assert(menu.page == PAGE_TERRAIN && chosen_row(menu.page) == row_of(SET_AHEAD));
    puts("PASS: menu");
}
