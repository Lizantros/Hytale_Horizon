// The buttons on pages of the game, in the look of the game's own second kind of button there.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "menu/paint.h"
#include "menu/state.h"

enum { MODS = 4, NAME = 32, WIDE = 172, WIDER = 264, HIGH = 44, APART = 10, BORDER = 12 }; // units of the game's interface
static struct {
    char name[NAME];
    void (*open)(void);
    int (*is_open)(void);
} mod[MODS];
static int mods;
static char *(*read_game)(const char *name, size_t *size);
enum { AS_IS, HOVERED, PRESSED, STATES };

void menu_game_files(char *(*read)(const char *name, size_t *size)) { read_game = read; }

int menu_register(const char *name, void (*open)(void), int (*is_open)(void))
{
    if (!name || !*name || strlen(name) >= NAME || !open || !is_open) return 0;
    pthread_mutex_lock(&menuLock);
    int at = 0;
    while (at < mods && strcmp(mod[at].name, name)) at++;
    int fits = at < MODS;
    if (fits) {
        snprintf(mod[at].name, sizeof mod[at].name, "%s", name);
        mod[at].open = open;
        mod[at].is_open = is_open;
        mods = at == mods ? mods + 1 : mods;
        menu.renewed = 1;
    }
    pthread_mutex_unlock(&menuLock);
    return fits;
}

static int hidden(void)
{
    if (!menu.place.shown || menu.open) return 1;
    for (int i = 0; i < mods; i++)
        if (mod[i].is_open()) return 1;
    return 0;
}

static int is_new_world(void) { return menu.place.shown == BUTTONS_NEW_WORLD; }
static int width(void) { return is_new_world() ? WIDER : WIDE; }
static int buttons(void) { return is_new_world() ? 1 : mods + 1; }

int button_at(float x, float y)
{
    if (menu.windowW <= 0 || menu.windowH <= 0 || hidden()) return 0;
    const float u = (x * (float)menu.width / menu.windowW - menu.place.x) / menu.place.scale,
                v = (y * (float)menu.height / menu.windowH - menu.place.y) / menu.place.scale;
    const int at = (int)floorf(u / (float)(width() + APART));
    return u >= 0 && v >= 0 && v < HIGH && at < buttons() && u - (float)(at * (width() + APART)) < (float)width() ? at + 1 : 0;
}

void button_press(int button)
{
    if (button == 1) {
        const int leads = is_new_world();
        open_menu(1);
        if (leads) menu_select(SET_AHEAD);
    }
    else mod[button - 2].open();
}

static const Image *look(int state)
{
    static const char *const end[STATES] = {"", "_Hovered", "_Pressed"};
    static Image image[STATES];
    static int tried;
    for (int i = 0; !tried && read_game && i < STATES; i++)
        for (int dense = 2; dense && !image[i].pixels; dense--) {
            char name[64];
            size_t size = 0;
            snprintf(name, sizeof name, "Buttons/Secondary%s%s.png", end[i], dense == 2 ? "@2x" : "");
            char *file = read_game(name, &size);
            if (file && image_read(&image[i], (const unsigned char *)file, size)) image[i].density = dense;
            free(file);
        }
    tried = 1;
    return image[state].pixels ? &image[state] : image[AS_IS].pixels ? &image[AS_IS] : NULL;
}

static const char *label(int i)
{
    static char text[NAME];
    if (!is_new_world()) return i ? mod[i - 1].name : "Horizon";
    const int fr = french(), chunks = setting[SET_AHEAD];
    if (chunks) snprintf(text, sizeof text, fr ? "Avance : %d chunks" : "Land ahead: %d chunks", chunks);
    else snprintf(text, sizeof text, "%s", fr ? "Avance : non" : "Land ahead: off");
    return text;
}

static void draw_button(int i)
{
    const char *name = label(i);
    const int state = menu.pressed == i + 1 ? PRESSED : menu.over == i + 1 && !menu.pressed ? HOVERED : AS_IS;
    const double x = i * (width() + APART), wide = width();
    const Image *image = look(state);
    if (image) paint_image(image, x, 0, wide, HIGH, BORDER, BORDER);
    else {
        static const unsigned fill[STATES] = {0x1C2836, 0x26364A, 0x141D28};
        box(x, 0, wide, HIGH, 3, fill[state], 0.95);
        border(x, 0, wide, HIGH, 3, 0x6B7E93, 0.7, 1.5);
    }
    char capitals[NAME];
    size_t k = 0;
    for (; name[k]; k++) capitals[k] = (char)(name[k] >= 'a' && name[k] <= 'z' ? name[k] - 32 : name[k]);
    capitals[k] = 0;
    write_line(capitals, x + BORDER, HIGH / 2.0, wide - 2 * BORDER, 17, 700, 0xBDCBD3, MIDDLE);
}

MenuPicture menu_buttons(const MenuButtons *place)
{
    static cairo_surface_t *surface;
    static MenuButtons drawn;
    static int ahead;
    MenuPicture picture = {0};
    pthread_mutex_lock(&menuLock);
    menu.place = *place;
    if (hidden()) {
        menu.over = menu.pressed = 0;
        pthread_mutex_unlock(&menuLock);
        return picture;
    }
    int changed = menu.renewed || !surface || fabsf(drawn.scale - place->scale) > 0.001f || drawn.shown != place->shown || ahead != setting[SET_AHEAD];
    if (changed && paint_begin(PICTURE_BUTTONS, buttons() * (width() + APART), HIGH, place->scale)) {
        for (int i = 0; i < buttons(); i++) draw_button(i);
        surface = paint_end();
        drawn = *place;
        ahead = setting[SET_AHEAD];
        menu.renewed = 0;
    }
    if (surface)
        picture = (MenuPicture){.pixels = cairo_image_surface_get_data(surface), .width = cairo_image_surface_get_width(surface),
                                .height = cairo_image_surface_get_height(surface), .stride = cairo_image_surface_get_stride(surface),
                                .changed = changed, .alpha = 1, .x = (int)lroundf(place->x), .y = (int)lroundf(place->y)};
    pthread_mutex_unlock(&menuLock);
    return picture;
}
