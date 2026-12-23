// The menu and the frame counter, drawn with Cairo: floating light panels, round buttons and one
// amber accent. All positions are in units of a screen 1,080 high; `scale` makes pixels of them.
#define _GNU_SOURCE
#include <cairo.h>
#include <dlfcn.h>
#include <limits.h>
#include <math.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "core/files.h"
#include "core/settings.h"
#include "framegen/framegen.h"
#include "menu/menu.h"

enum { INK = 0x343A42, MUTED = 0x666D78, FAINT = 0xA3A9B3, LINE = 0xDDE0E5, PAPER = 0xF6F7F9, WHITE = 0xFFFFFF, NIGHT = 0x12171E,
       AMBER = 0xE8930C, AMBER_INK = 0x9A5700, AMBER_TINT = 0xFDF0D9, RED = 0xC93A3A };
enum { MENU_W = 800, MENU_H = 640, TOP = 24, RAIL = 62, RADIUS = 31, STEP = 118, PANEL = 136, PANEL_W = 636, PANEL_H = 548,
       ROWS = TOP + 92, ROW = 50, CONTROL_W = 240, FOOT = TOP + 396, CLOSE = PANEL + PANEL_W - 38, KEYBAR = TOP + PANEL_H + 12 };

// ---- What the menu says

typedef const char *Text[2]; // English, French
#define SAME(text) {text, text}
enum { CHOICE, SWITCH, FACT };
enum { FACT_WORLD, FACT_HIDE, FACT_VIEW, FACT_FRAMES, FACT_STATUS };
typedef struct {
    int page, kind, which; // SET_* or FACT_*
    Text name, help;
    Text value[6];
} Row;
enum { PAGES = 3 };
static const Text pageName[PAGES] = {{"Horizon", "Horizon"}, {"Smoothness", "Fluidité"}, {"Interface", "Interface"}};
static const Text pageTitle[PAGES] = {{"Distant terrain", "Terrain lointain"}, {"Smooth motion", "Fluidité"}, {"Interface", "Interface"}};
static const Row rows[] = {
    {0, CHOICE, SET_TERRAIN, {"Distant terrain", "Terrain lointain"},
     {"Shows the terrain you have already seen beyond the game's view distance. Kept: saved on disk, apart for each world, "
      "server and dimension. This visit: forgotten when you leave the world.",
      "Affiche au-delà de la distance de vue le terrain que vous avez déjà vu. Conservé : gardé sur le disque, à part pour chaque "
      "monde, serveur et dimension. Cette visite : oublié quand vous quittez le monde."},
     {{"Off", "Désactivé"}, {"This visit", "Cette visite"}, {"Kept", "Conservé"}}},
    {0, CHOICE, SET_DISTANCE, {"Distance", "Distance"},
     {"How far the terrain you have seen is drawn. Farther takes more graphics memory.",
      "Jusqu'où le terrain déjà vu est affiché. Plus loin demande plus de mémoire graphique."},
     {{"1,024 blocks", "1 024 blocs"}, {"2,048 blocks", "2 048 blocs"}, {"4,096 blocks", "4 096 blocs"}}},
    {0, CHOICE, SET_DETAIL, {"Distant detail", "Détail au loin"},
     {"How soon the terrain gets coarser with distance. Higher keeps small blocks and leaves farther away, and takes more of the "
      "graphics card. Lower looks simpler and calmer.",
      "À quelle distance le terrain se simplifie. Plus haut garde les petits blocs et les feuilles plus loin, et demande plus à la "
      "carte graphique. Plus bas donne une image plus simple et plus calme."},
     {{"Low", "Bas"}, {"Medium", "Moyen"}, {"High", "Élevé"}, {"Ultra", "Ultra"}}},
    {0, FACT, FACT_WORLD, {"World", "Monde"}, SAME(""), {SAME("")}},
    {0, FACT, FACT_HIDE, {"With / without", "Avec / sans"}, SAME(""), {SAME("")}},
    {0, FACT, FACT_VIEW, {"Compare view", "Vue comparée"}, SAME(""), {SAME("")}},
    {1, CHOICE, SET_FRAMEGEN, {"Frame generation", "Génération d'images"},
     {"NVIDIA DLSS draws pictures between those of the game. Motion looks smoother, but the game does not react faster. "
      "Needs a GeForce RTX 40 or newer, 3x and more an RTX 50.",
      "NVIDIA DLSS ajoute des images entre celles du jeu. Le mouvement paraît plus fluide, mais le jeu ne réagit pas plus vite. "
      "Demande une GeForce RTX 40 ou plus récente, et une RTX 50 à partir de 3x."},
     {{"Off", "Désactivée"}, SAME("2x"), SAME("3x"), SAME("4x"), SAME("5x"), SAME("6x")}},
    {1, CHOICE, SET_REFLEX, {"NVIDIA Reflex", "NVIDIA Reflex"},
     {"Keeps finished frames from waiting, so that the picture follows your mouse sooner. Boost also keeps the graphics card at "
      "a high clock and uses more power. Always on with frame generation.",
      "Évite que des images prêtes attendent, pour que l'image suive plus tôt la souris. Boost garde aussi la carte graphique à une "
      "fréquence élevée et consomme plus. Toujours actif avec la génération d'images."},
     {{"Off", "Désactivé"}, {"On", "Activé"}, {"On + Boost", "Activé + Boost"}}},
    {1, FACT, FACT_FRAMES, {"Frames per second", "Images par seconde"}, SAME(""), {SAME("")}},
    {1, FACT, FACT_STATUS, {"Presentation", "Affichage"}, SAME(""), {SAME("")}},
    {2, SWITCH, SET_COUNTER, {"Frame counter", "Compteur d'images"},
     {"Frames of the game, frames on the screen, and the slowest hundredth. The bar shows how even they are: the fuller, the smoother.",
      "Images du jeu, images à l'écran, et le centième le plus lent. La barre montre leur régularité : plus elle est pleine, plus c'est fluide."}, {SAME("")}},
    {2, CHOICE, SET_KEY, {"Menu key", "Touche du menu"},
     {"The key that opens and closes this menu.", "La touche qui ouvre et ferme ce menu."},
     {{"Home", "Début"}, {"Insert", "Inser"}, SAME("F8"), SAME("F10")}},
    {2, CHOICE, SET_LANGUAGE, {"Language", "Langue"},
     {"The language of this menu.", "La langue de ce menu."},
     {SAME("English"), SAME("Français")}},
};
enum { ROWS_COUNT = sizeof rows / sizeof *rows };

static int french(void) { return setting[SET_LANGUAGE] == 2; }
#define SAY(text) ((text)[french()])

// ---- State, shared by the thread of the events and the one that draws

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
enum { HIT_NONE, HIT_CLOSE, HIT_PAGE, HIT_ROW, HIT_LESS, HIT_MORE };
typedef struct {
    int part, index;
} Hit;
static struct {
    int open, lent, compares, hides, page, selected[PAGES], dirty, most; // lent: Ctrl gives the controls back to the game
    float windowW, windowH, x, y;                       // of the window; the pointer in it
    int width, height;                                  // the window in pixels
    double scale, left, top;                            // of the menu, in pixels
    Hit hover;
    uint8_t keys[512], buttons[32]; // pressed for the menu: the game sees neither press nor release
} menu = {.selected = {0, 6, 10}, .dirty = 1, .most = -1};

static int first_row(int page)
{
    int row = 0;
    while (rows[row].page != page) row++;
    return row;
}

static int row_index(int which) // position of a value among those of the setting
{
    const Setting *info = &settingInfo[which];
    for (int i = 0; i < info->count; i++)
        if (info->value[i] == setting[which]) return i;
    return 0;
}

static int row_last(int which)
{
    if (which == SET_FRAMEGEN && menu.most > 0) return menu.most;
    return settingInfo[which].count - 1;
}

static int works(int row) // on this system
{
    return HAS_VULKAN || (rows[row].which != SET_FRAMEGEN && rows[row].which != SET_REFLEX) || rows[row].kind == FACT;
}

static void change(int row, int by)
{
    if (rows[row].kind == FACT || !works(row)) return;
    int which = rows[row].which, at = row_index(which), last = row_last(which);
    if (rows[row].kind == SWITCH) at = !at;
    else at += by;
    if (at < 0 || at > last) return;
    setting[which] = settingInfo[which].value[at];
    settings_save();
    menu.dirty = 1;
}

static void reset(int row)
{
    if (rows[row].kind == FACT) return;
    setting[rows[row].which] = settingInfo[rows[row].which].standard;
    settings_save();
    menu.dirty = 1;
}

static double rail_y(int page) { return TOP + PANEL_H / 2.0 + (page - 1) * STEP - 10; }

static Hit find(void)
{
    if (!menu.scale || menu.windowW <= 0) return (Hit){HIT_NONE, 0};
    double x = (menu.x * menu.width / menu.windowW - menu.left) / menu.scale;
    double y = (menu.y * menu.height / menu.windowH - menu.top) / menu.scale;
    if (hypot(x - CLOSE, y - (TOP + 42)) < 19) return (Hit){HIT_CLOSE, 0};
    for (int page = 0; page < PAGES; page++)
        if (hypot(x - RAIL, y - rail_y(page)) < RADIUS + 5) return (Hit){HIT_PAGE, page};
    if (x < PANEL + 16 || x > PANEL + PANEL_W - 16 || y < ROWS) return (Hit){HIT_NONE, 0};
    int row = first_row(menu.page) + (int)((y - ROWS) / ROW);
    if (row >= ROWS_COUNT || rows[row].page != menu.page) return (Hit){HIT_NONE, 0};
    double right = PANEL + PANEL_W - 32;
    if (rows[row].kind == CHOICE && x >= right - CONTROL_W) return (Hit){x < right - CONTROL_W / 2.0 ? HIT_LESS : HIT_MORE, row};
    return (Hit){HIT_ROW, row};
}

static void hover(void)
{
    Hit now = find();
    if (now.part == menu.hover.part && now.index == menu.hover.index) return;
    menu.hover = now;
    menu.dirty = 1;
}

static void open_menu(int open)
{
    menu.open = open;
    menu.lent = 0;
    menu.dirty = 1;
    if (open) menu.x = menu.windowW / 2, menu.y = menu.windowH / 2, hover();
}

static void click(void)
{
    hover();
    Hit hit = menu.hover;
    if (hit.part == HIT_CLOSE) open_menu(0);
    else if (hit.part == HIT_PAGE) menu.page = hit.index;
    else if (hit.part >= HIT_ROW && rows[hit.index].kind != FACT) {
        menu.selected[menu.page] = hit.index;
        if (hit.part != HIT_ROW) change(hit.index, hit.part == HIT_LESS ? -1 : 1);
        else if (rows[hit.index].kind == SWITCH) change(hit.index, 1);
    }
    menu.dirty = 1;
}

static void press(int key)
{
    enum { ENTER = 40, ESCAPE = 41, TAB = 43, SPACE = 44, PAGE_UP = 75, DELETE = 76, PAGE_DOWN = 78, RIGHT = 79, LEFT = 80, DOWN = 81, UP = 82 };
    int row = menu.selected[menu.page];
    menu.dirty = 1;
    if (key == ESCAPE) open_menu(0);
    else if (key == TAB || key == PAGE_DOWN) menu.page = (menu.page + 1) % PAGES;
    else if (key == PAGE_UP) menu.page = (menu.page + PAGES - 1) % PAGES;
    else if (key == LEFT || key == RIGHT) change(row, key == LEFT ? -1 : 1);
    else if (key == ENTER || key == SPACE) {
        int which = rows[row].which;
        if (rows[row].kind == CHOICE && row_index(which) >= row_last(which)) change(row, -row_index(which)); // round again
        else change(row, 1);
    } else if (key == DELETE) reset(row);
    else if (key == UP || key == DOWN)
        for (int next = row + (key == UP ? -1 : 1); next >= 0 && next < ROWS_COUNT && rows[next].page == menu.page; next += key == UP ? -1 : 1)
            if (rows[next].kind != FACT) { menu.selected[menu.page] = next; break; }
}

// The events of SDL3 that matter here, as laid out in its public headers.
typedef struct {
    uint32_t type, reserved;
    uint64_t time;
    uint32_t window, device;
    union {
        struct { uint32_t code, key; uint16_t modifiers, raw; uint8_t down, repeat; } key;
        struct { uint32_t state; float x, y; } motion;
        struct { uint8_t button, down, clicks, padding; float x, y; } button;
        struct { float x, y; } wheel;
    };
} Event;
enum { KEY_DOWN = 0x300, KEY_UP, TEXT_EDITING, TEXT_INPUT, MOUSE_MOTION = 0x400, BUTTON_DOWN, BUTTON_UP, WHEEL };

static int event_locked(const Event *event)
{
    if (event->type == KEY_DOWN || event->type == KEY_UP) {
        unsigned key = event->key.code;
        if (key >= 512) return menu.open && !menu.lent;
        if (event->type == KEY_UP) {
            if ((key == 224 || key == 228) && menu.lent) { menu.lent = 0; menu.dirty = 1; }
            int ours = menu.keys[key];
            menu.keys[key] = 0;
            return ours; // what the game has seen go down it must see go up
        }
        if (event->key.repeat && menu.keys[key]) {
            if (menu.open && !menu.lent && key != (unsigned)setting[SET_KEY]) press((int)key);
            return 1;
        }
        if (key == (unsigned)setting[SET_KEY]) {
            menu.keys[key] = 1;
            open_menu(!menu.open);
            return 1;
        }
        if (key == 66 && (event->key.modifiers & 0xC0)) { // Ctrl+F9
            menu.keys[key] = 1;
            menu.compares = !menu.compares;
            return 1;
        }
        if (key == 66 && !(event->key.modifiers & 0xFC3)) { // F9 alone
            menu.keys[key] = 1;
            menu.hides = !menu.hides;
            menu.dirty = 1;
            return 1;
        }
        if (!menu.open) return 0;
        if (key == 224 || key == 228) {
            menu.keys[key] = 1;
            menu.lent = menu.dirty = 1;
            return 1;
        }
        if (menu.lent) return 0;
        menu.keys[key] = 1;
        press((int)key);
        return 1;
    }
    int captures = menu.open && !menu.lent;
    switch (event->type) {
    case TEXT_EDITING:
    case TEXT_INPUT:
        return captures;
    case MOUSE_MOTION:
        if (!captures) return 0;
        menu.x = event->motion.x;
        menu.y = event->motion.y;
        hover();
        return 1;
    case BUTTON_DOWN:
        if (!captures) return 0;
        menu.buttons[event->button.button & 31] = 1;
        menu.x = event->button.x;
        menu.y = event->button.y;
        if (event->button.button == 1) click();
        return 1;
    case BUTTON_UP: {
        int ours = menu.buttons[event->button.button & 31];
        menu.buttons[event->button.button & 31] = 0;
        return ours;
    }
    case WHEEL:
        return captures;
    }
    return 0;
}

int menu_event(const void *event)
{
    pthread_mutex_lock(&lock);
    int ours = event_locked(event);
    pthread_mutex_unlock(&lock);
    return ours;
}

int menu_captures(void)
{
    pthread_mutex_lock(&lock);
    int captures = menu.open && !menu.lent;
    pthread_mutex_unlock(&lock);
    return captures;
}

int menu_hides(void)
{
    pthread_mutex_lock(&lock);
    int hides = menu.hides;
    pthread_mutex_unlock(&lock);
    return hides;
}

int menu_compares(void)
{
    pthread_mutex_lock(&lock);
    int compares = menu.compares;
    pthread_mutex_unlock(&lock);
    return compares;
}

void menu_keys(unsigned char *keys, int count)
{
    pthread_mutex_lock(&lock);
    int captures = menu.open && !menu.lent;
    for (int i = 0; i < count && i < 512; i++)
        if (captures || menu.keys[i]) keys[i] = 0;
    pthread_mutex_unlock(&lock);
}

void menu_window(float width, float height)
{
    pthread_mutex_lock(&lock);
    menu.windowW = width;
    menu.windowH = height;
    pthread_mutex_unlock(&lock);
}

// ---- Drawing

static cairo_t *dc;
static cairo_surface_t *surface;

static void ink(unsigned color, double alpha)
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

static void box(double x, double y, double w, double h, double r, unsigned color, double alpha)
{
    outline(x, y, w, h, r);
    ink(color, alpha);
    cairo_fill(dc);
}

static void border(double x, double y, double w, double h, double r, unsigned color, double alpha, double line)
{
    outline(x + line / 2, y + line / 2, w - line, h - line, r);
    ink(color, alpha);
    cairo_set_line_width(dc, line);
    cairo_stroke(dc);
}

static void disc(double x, double y, double r, unsigned color, double alpha)
{
    cairo_new_path(dc);
    cairo_arc(dc, x, y, r, 0, 2 * M_PI);
    ink(color, alpha);
    cairo_fill(dc);
}

static void stroke(const double (*point)[2], int points, double x, double y, unsigned color, double line)
{
    cairo_new_path(dc);
    for (int i = 0; i < points; i++) cairo_line_to(dc, x + point[i][0], y + point[i][1]);
    ink(color, 1);
    cairo_set_line_width(dc, line);
    cairo_stroke(dc);
}

static void panel(double x, double y, double w, double h, double r)
{
    for (int i = 5; i; i--) box(x - i * 1.6, y - i * 1.6 + 3, w + i * 3.2, h + i * 3.2, r + i * 1.6, 0x0B1016, 0.045);
    box(x, y, w, h, r, PAPER, 0.955);
    border(x, y, w, h, r, WHITE, 0.9, 1.2);
}

static void font(double size, int weight)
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

static double wide(const char *text)
{
    cairo_text_extents_t extents;
    cairo_text_extents(dc, text, &extents);
    return extents.x_advance;
}

enum { LEFT_OF, MIDDLE, RIGHT_OF };
// One line centred on `y`, in a room of `w`, shortened when it does not fit. Returns its width.
static double write_line(const char *text, double x, double y, double w, double size, int weight, unsigned color, int side)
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

static void write_lines(const char *text, double x, double y, double w, int lines, double size, unsigned color)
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
}

static void icon(int page, double x, double y, unsigned color)
{
    cairo_set_line_cap(dc, CAIRO_LINE_CAP_ROUND);
    cairo_set_line_join(dc, CAIRO_LINE_JOIN_ROUND);
    if (page == 0) { // hills under a sun
        static const double far[][2] = {{-14, 9}, {-5, -6}, {1, 3}, {5, -2}, {14, 9}, {-14, 9}};
        stroke(far, 6, x, y, color, 2.3);
        disc(x + 7, y - 9, 2.8, color, 1);
    } else if (page == 1) { // frames, one after the other
        for (int i = 0; i < 3; i++) border(x - 14 + i * 6, y - 10 + i * 3, 16, 14, 3, color, 0.4 + i * 0.3, 2.2);
    } else { // sliders
        static const double knob[] = {5, -5, 2};
        for (int i = 0; i < 3; i++) {
            const double bar[][2] = {{-12, i * 8 - 8}, {12, i * 8 - 8}};
            stroke(bar, 2, x, y, color, 2.2);
            disc(x + knob[i], y + i * 8 - 8, 3.5, color, 1);
        }
    }
}

static void chevron(double x, double y, int side, unsigned color)
{
    const double point[][2] = {{-2.5 * side, -5}, {2.5 * side, 0}, {-2.5 * side, 5}};
    stroke(point, 3, x, y, color, 2);
}

static void frames_text(char *text, size_t size, const MenuFacts *facts)
{
    if (facts->fps <= 0) snprintf(text, size, "%s", french() ? "mesure…" : "measuring…");
    else if (facts->shown > 1)
        snprintf(text, size, french() ? "%.0f du jeu, %.0f à l'écran" : "%.0f by the game, %.0f shown", facts->fps, facts->fps * (float)facts->shown);
    else snprintf(text, size, "%.0f", facts->fps);
}

// The status words of framegen.c, for people.
static void status_text(char *text, size_t size, const MenuFacts *facts)
{
    const char *status = facts->status;
    if (!*status || !strcmp(status, "Off")) status = french() ? "Par le jeu" : "By the game";
    else if (!strcmp(status, "Vulkan")) status = french() ? "Par Horizon" : "By Horizon";
    snprintf(text, size, "%s", status);
}

static void draw_row(int row, const MenuFacts *facts)
{
    const Row *it = &rows[row];
    double y = ROWS + (row - first_row(it->page)) * ROW, middle = y + ROW / 2.0, x = PANEL + 20, right = PANEL + PANEL_W - 32;
    int chosen = row == menu.selected[menu.page], over = menu.hover.part >= HIT_ROW && menu.hover.index == row;
    char text[256];
    if (it->kind == FACT) {
        if (it->which == FACT_WORLD) {
            const char *none = french() ? "aucun" : "none";
            snprintf(text, sizeof text, "%s", *facts->world ? facts->world : none);
            char *hash = strrchr(text, '-'); // tells apart worlds of the same name, not for people
            if (hash && strlen(hash) == 9) *hash = 0;
        } else if (it->which == FACT_HIDE) {
            snprintf(text, sizeof text, "F9   %s", facts->hidden ? (french() ? "masqué" : "hidden") : (french() ? "affiché" : "shown"));
        } else if (it->which == FACT_VIEW) snprintf(text, sizeof text, "Ctrl + F9");
        else (it->which == FACT_FRAMES ? frames_text : status_text)(text, sizeof text, facts);
        write_line(SAY(it->name), x + 16, middle, 220, 15, 500, MUTED, LEFT_OF);
        write_line(text, x + 240, middle, right - x - 240, 15, 600, INK, RIGHT_OF);
        return;
    }
    if (chosen || over) box(x - 4, y + 4, PANEL_W - 32, ROW - 8, 8, chosen ? AMBER_TINT : WHITE, 1);
    if (chosen) box(x - 4, y + 14, 3.5, ROW - 28, 2, AMBER, 1);
    else if (!over) box(x + 8, y + ROW - 1, PANEL_W - 56, 1, 0, LINE, 0.8);
    int at = works(row) ? row_index(it->which) : 0, last = works(row) ? row_last(it->which) : 0;
    if (it->kind == SWITCH) {
        write_line(SAY(it->name), x + 16, middle, 380, 16.5, chosen ? 600 : 500, INK, LEFT_OF);
        box(right - 50, middle - 13, 50, 26, 13, at ? AMBER : 0xB9BEC7, 1);
        disc(at ? right - 13 : right - 37, middle, 10, WHITE, 1);
        return;
    }
    double left = right - CONTROL_W;
    write_line(SAY(it->name), x + 16, middle, left - x - 28, 16.5, chosen ? 600 : 500, INK, LEFT_OF);
    box(left, middle - 17, CONTROL_W, 34, 17, WHITE, 1);
    border(left, middle - 17, CONTROL_W, 34, 17, chosen ? AMBER : LINE, 1, 1.2);
    int less = over && menu.hover.part == HIT_LESS && at > 0, more = over && menu.hover.part == HIT_MORE && at < last;
    if (less) disc(left + 17, middle, 14, AMBER, 1);
    if (more) disc(right - 17, middle, 14, AMBER, 1);
    chevron(left + 17, middle, -1, at <= 0 ? LINE : less ? WHITE : AMBER_INK);
    chevron(right - 17, middle, 1, at >= last ? LINE : more ? WHITE : AMBER_INK);
    write_line(SAY(it->value[at]), left + 36, middle, CONTROL_W - 72, 15, 600, INK, MIDDLE);
}

static void draw_foot(const MenuFacts *facts)
{
    int row = menu.hover.part >= HIT_ROW && rows[menu.hover.index].kind != FACT ? menu.hover.index : menu.selected[menu.page];
    const Row *it = &rows[row];
    double x = PANEL + 32, w = PANEL_W - 64;
    char text[200];
    box(PANEL + 16, FOOT, PANEL_W - 32, 1, 0, LINE, 1);
    write_line(SAY(it->name), x, FOOT + 24, w, 16, 700, INK, LEFT_OF);
    write_lines(SAY(it->help), x, FOOT + 50, w, 3, 14, MUTED);
    unsigned color = MUTED;
    int standard = 0;
    while (settingInfo[it->which].value[standard] != settingInfo[it->which].standard) standard++;
    const char *value = it->kind == SWITCH ? (french() ? "Désactivé" : "Off") : SAY(it->value[standard]);
    snprintf(text, sizeof text, french() ? "Par défaut : %s" : "Default: %s", value);
    if (!works(row)) snprintf(text, sizeof text, "%s", french() ? "Seulement sur Linux pour l'instant." : "Only on Linux for now.");
    else if (it->which == SET_FRAMEGEN && facts->generated == 0) {
        snprintf(text, sizeof text, "%s", french() ? "Cet ordinateur ne peut pas générer d'images." : "This computer cannot generate frames.");
        color = RED;
    } else if (it->which == SET_REFLEX && setting[SET_FRAMEGEN] && !setting[SET_REFLEX]) {
        snprintf(text, sizeof text, "%s", french() ? "Actif, car la génération d'images l'est." : "On, because frame generation is.");
        color = AMBER_INK;
    }
    write_line(text, x, FOOT + 126, w, 13.5, 600, color, LEFT_OF);
}

static void draw_menu(const MenuFacts *facts)
{
    for (int page = 0; page < PAGES; page++) {
        double y = rail_y(page);
        int on = page == menu.page, over = menu.hover.part == HIT_PAGE && menu.hover.index == page;
        for (int i = 4; i; i--) disc(RAIL, y + 2, RADIUS + i * 1.5, 0x0B1016, 0.05);
        disc(RAIL, y, RADIUS, on ? AMBER : PAPER, on ? 1 : 0.955);
        cairo_new_path(dc);
        cairo_arc(dc, RAIL, y, on ? RADIUS + 5 : RADIUS - 1, 0, 2 * M_PI);
        ink(on || over ? AMBER : WHITE, 1);
        cairo_set_line_width(dc, 2);
        cairo_stroke(dc);
        icon(page, RAIL, y, on ? WHITE : over ? AMBER_INK : MUTED);
        box(RAIL - 47, y + RADIUS + 11, 94, 22, 11, NIGHT, 0.62);
        write_line(SAY(pageName[page]), RAIL - 45, y + RADIUS + 22, 90, 13, on ? 700 : 500, WHITE, MIDDLE);
    }
    panel(PANEL, TOP, PANEL_W, PANEL_H, 9);
    double y = rail_y(menu.page);
    cairo_new_path(dc); // points at the button it belongs to
    cairo_move_to(dc, PANEL, y - 10);
    cairo_line_to(dc, PANEL - 12, y);
    cairo_line_to(dc, PANEL, y + 10);
    ink(PAPER, 0.955);
    cairo_fill(dc);
    write_line(SAY(pageTitle[menu.page]), PANEL + 32, TOP + 42, 360, 27, 300, INK, LEFT_OF);
    write_line("HYTALE HORIZON", CLOSE - 220, TOP + 42, 190, 11.5, 700, FAINT, RIGHT_OF);
    int closing = menu.hover.part == HIT_CLOSE;
    static const double cross[2][2][2] = {{{-5, -5}, {5, 5}}, {{5, -5}, {-5, 5}}};
    disc(CLOSE, TOP + 42, 17, closing ? RED : 0xE6E8EC, 1);
    for (int i = 0; i < 2; i++) stroke(cross[i], 2, CLOSE, TOP + 42, closing ? WHITE : MUTED, 2);
    box(PANEL + 16, TOP + 80, PANEL_W - 32, 1, 0, LINE, 1);
    for (int row = 0; row < ROWS_COUNT; row++)
        if (rows[row].page == menu.page) draw_row(row, facts);
    draw_foot(facts);

    static const Text keys[][2] = {{SAME("Ctrl"), {"hold to play", "maintenir pour jouer"}},
                                   {{"Arrows", "Flèches"}, {"choose", "choisir"}},
                                   {{"Tab", "Tab"}, {"page", "page"}},
                                   {{"Del", "Suppr"}, {"default", "par défaut"}},
                                   {{"Esc", "Échap"}, {"close", "fermer"}}};
    double x = PANEL + 14;
    box(PANEL, KEYBAR, PANEL_W, 32, 16, NIGHT, 0.66);
    for (int i = 0; i < 5; i++) {
        font(12, 700);
        double width = wide(SAY(keys[i][0])) + 12;
        box(x, KEYBAR + 7, width, 18, 4, WHITE, 0.9);
        write_line(SAY(keys[i][0]), x, KEYBAR + 16, width, 12, 700, INK, MIDDLE);
        x += width + 6;
        x += write_line(SAY(keys[i][1]), x, KEYBAR + 16, 180, 12.5, 500, WHITE, LEFT_OF) + 14;
    }
}

enum { COUNTER_W = 372, COUNTER_H = 66 };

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
static void draw_counter(const MenuFacts *facts)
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

static int begin(double width, double height)
{
    int w = (int)ceil(width * menu.scale), h = (int)ceil(height * menu.scale);
    if (!surface || cairo_image_surface_get_width(surface) != w || cairo_image_surface_get_height(surface) != h) {
        if (dc) cairo_destroy(dc);
        if (surface) cairo_surface_destroy(surface);
        surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, w, h);
        dc = cairo_create(surface);
        if (cairo_status(dc) != CAIRO_STATUS_SUCCESS) return 0;
    }
    cairo_identity_matrix(dc);
    cairo_set_operator(dc, CAIRO_OPERATOR_CLEAR);
    cairo_paint(dc);
    cairo_set_operator(dc, CAIRO_OPERATOR_OVER);
    cairo_scale(dc, menu.scale, menu.scale);
    return 1;
}

MenuPicture menu_draw(int width, int height, const MenuFacts *facts, double now)
{
    static float alpha;
    static double last, drawn;
    static int showing; // 0 nothing, 1 the counter, 2 the menu
    pthread_mutex_lock(&lock);
    float passed = (float)fmin(now - last, 0.05) / 0.16f; // a short slide and fade
    last = now;
    float aim = !menu.open ? 0 : menu.lent ? 0.3f : 1;
    alpha = alpha < aim ? fminf(aim, alpha + passed) : fmaxf(aim, alpha - passed);
    int show = alpha > 0 ? 2 : setting[SET_COUNTER] ? 1 : 0;
    MenuPicture picture = {0};
    double scale = fmin(height / 1080.0, width / 1500.0);
    if (scale < 0.8) scale = fmin(0.8, fmin(height / (double)MENU_H, width / (double)MENU_W));
    if (scale != menu.scale || width != menu.width || height != menu.height) menu.dirty = 1;
    menu.scale = scale;
    menu.width = width;
    menu.height = height;
    menu.left = fmin(30 * scale, fmax(0, width - MENU_W * scale));
    menu.top = fmax(0, (height - MENU_H * scale) / 2);
    if (menu.most != facts->generated) menu.most = facts->generated, menu.dirty = 1;
    int changed = show && (menu.dirty || show != showing || now - drawn > 0.5);
    showing = show;
    if (changed) {
        menu.dirty = 0;
        drawn = now;
        if (!begin(show == 2 ? MENU_W : COUNTER_W, show == 2 ? MENU_H : COUNTER_H)) showing = show = 0;
        else {
            (show == 2 ? draw_menu : draw_counter)(facts);
            cairo_surface_flush(surface);
        }
    }
    if (show) {
        float slide = 1 - fminf(1, alpha / (menu.lent ? 0.3f : 1));
        picture = (MenuPicture){.pixels = cairo_image_surface_get_data(surface), .width = cairo_image_surface_get_width(surface),
                                .height = cairo_image_surface_get_height(surface), .stride = cairo_image_surface_get_stride(surface),
                                .changed = changed, .alpha = show == 2 ? alpha : 1};
        picture.x = (int)(show == 2 ? menu.left : 14 * scale);
        picture.y = (int)(show == 2 ? menu.top : 48 * scale);
        picture.shift = show == 2 ? -28 * (float)scale * slide * slide : 0;
    }
    pthread_mutex_unlock(&lock);
    return picture;
}
