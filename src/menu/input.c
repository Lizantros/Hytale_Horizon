// What the mouse and the keyboard do in the menu.
#include <math.h>
#include "menu/menu.h"
#include "menu/state.h"

struct Menu menu = {.dirty = 1};
pthread_mutex_t menuLock = PTHREAD_MUTEX_INITIALIZER;

int first_row(int page)
{
    int row = 0;
    while (rows[row].page != page) row++;
    return row;
}

int row_index(int which)
{
    const Setting *info = &settingInfo[which];
    const int last = row_last(which);
    for (int i = 0; i < info->count; i++)
        if (info->value[i] == setting[which]) return i < last ? i : last;
    return 0;
}

int row_last(int which)
{
    if (which == SET_FRAMEGEN && menu.most > 0) return menu.most;
    return settingInfo[which].count - 1;
}

int page_shown(int page) { return page != PAGE_SMOOTHNESS || menu.most || menu.reflex; }

int row_shown(int row)
{
    if (rows[row].kind != FACT && rows[row].which == SET_FRAMEGEN) return menu.most != 0;
    if (rows[row].kind != FACT && rows[row].which == SET_REFLEX) return menu.reflex;
    return page_shown(rows[row].page);
}

int row_high(int row) { return rows[row].kind == FACT ? FACT_ROW : ROW; }

int row_top(int row)
{
    int top = ROWS;
    for (int i = first_row(rows[row].page); i < row; i++) top += row_shown(i) ? row_high(i) : 0;
    return top;
}

int chosen_row(int page)
{
    int row = menu.selected[page];
    if (rows[row].page != page) row = first_row(page); // none yet
    while ((!row_shown(row) || rows[row].kind == FACT) && row + 1 < ROWS_COUNT && rows[row + 1].page == page) row++;
    return row;
}

static Hit find(void);

static int row_at(double y) // on the open page, -1 for none
{
    for (int i = first_row(menu.page); i < ROWS_COUNT && rows[i].page == menu.page; i++)
        if (row_shown(i) && y >= row_top(i) && y < row_top(i) + row_high(i)) return i;
    return -1;
}

void menu_settle(void)
{
    if (!page_shown(menu.page)) menu.page = 0;
    menu.hover = find();
}

// Whatever else the player does answers the question with no, and what was done is no longer news.
static void forget(void) { menu.asking = menu.sure = menu.did = 0; }

static void turn_page(int by)
{
    forget();
    do menu.page = (menu.page + PAGES + by) % PAGES;
    while (!page_shown(menu.page));
    menu.hover = find();
}

// `yes`: with the button that clears, not the one that cancels.
static void act(int row, int yes)
{
    int asked = menu.asking;
    forget();
    if (rows[row].which == ACT_COPY) menu.copies = 1;
    else if (menu.visit && !asked) menu.asking = 1;
    else if (menu.visit && yes) menu.clears = menu.visit;
}

static void change(int row, int by)
{
    if (rows[row].kind >= FACT) return;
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
    if (rows[row].kind >= FACT) return;
    setting[rows[row].which] = settingInfo[rows[row].which].standard;
    settings_save();
    menu.dirty = 1;
}

double rail_y(int page)
{
    int before = 0, all = 0;
    for (int i = 0; i < PAGES; i++) all += page_shown(i), before += i < page && page_shown(i);
    return TOP + PANEL_H / 2.0 + (before - (all - 1) / 2.0) * STEP - 10;
}

static Hit find(void)
{
    if (!menu.scale || menu.windowW <= 0) return (Hit){HIT_NONE, 0};
    double x = (menu.x * menu.width / menu.windowW - menu.left) / menu.scale;
    double y = (menu.y * menu.height / menu.windowH - menu.top) / menu.scale;
    if (hypot(x - CLOSE, y - (TOP + 42)) < 19) return (Hit){HIT_CLOSE, 0};
    for (int page = 0; page < PAGES; page++)
        if (page_shown(page) && hypot(x - RAIL, y - rail_y(page)) < RADIUS + 5) return (Hit){HIT_PAGE, page};
    if (x < PANEL + 16 || x > PANEL + PANEL_W - 16 || y < ROWS) return (Hit){HIT_NONE, 0};
    int row = row_at(y);
    if (row < 0) return (Hit){HIT_NONE, 0};
    double right = PANEL + PANEL_W - 32;
    if (rows[row].kind == CHOICE && x >= right - CONTROL_W) return (Hit){x < right - CONTROL_W / 2.0 ? HIT_LESS : HIT_MORE, row};
    // The button is on the right. To the question, that place says no: a double click must not clear anything.
    if (rows[row].kind == ACTION && x >= right - CONTROL_W / 2.0) return (Hit){HIT_MORE, row};
    if (rows[row].kind == ACTION && x >= right - CONTROL_W && menu.asking && rows[row].which == ACT_CLEAR) return (Hit){HIT_LESS, row};
    return (Hit){HIT_ROW, row};
}

static void hover(void)
{
    Hit now = find();
    if (now.part == menu.hover.part && now.index == menu.hover.index) return;
    menu.hover = now;
    menu.dirty = 1;
}

void open_menu(int open)
{
    menu.open = open;
    forget();
    menu.lent = 0;
    menu.dirty = 1;
    if (open) menu.x = menu.windowW / 2, menu.y = menu.windowH / 2, hover();
}

void menu_select(int which)
{
    for (int i = 0; i < ROWS_COUNT; i++)
        if (rows[i].kind == CHOICE && rows[i].which == which) {
            menu.page = rows[i].page;
            menu.selected[menu.page] = i;
            menu.dirty = 1;
        }
}

static void click(void)
{
    hover();
    Hit hit = menu.hover;
    if (hit.part >= HIT_ROW && rows[hit.index].kind == ACTION) {
        menu.selected[menu.page] = hit.index;
        if (hit.part != HIT_ROW) act(hit.index, hit.part == HIT_LESS);
        menu.dirty = 1;
        hover();
        return;
    }
    forget();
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
    int row = chosen_row(menu.page);
    menu.dirty = 1;
    if (key == ESCAPE && menu.asking) forget();
    else if (key == ESCAPE) open_menu(0);
    else if (key == TAB || key == PAGE_DOWN) turn_page(1);
    else if (key == PAGE_UP) turn_page(-1);
    else if (rows[row].kind == ACTION && (key == LEFT || key == RIGHT)) menu.sure = menu.asking && key == LEFT;
    else if (rows[row].kind == ACTION && (key == ENTER || key == SPACE)) act(row, menu.sure);
    else if (key == LEFT || key == RIGHT) change(row, key == LEFT ? -1 : 1);
    else if (key == ENTER || key == SPACE) {
        int which = rows[row].which;
        if (rows[row].kind == CHOICE && row_index(which) >= row_last(which)) change(row, -row_index(which)); // round again
        else change(row, 1);
    } else if (key == DELETE) reset(row);
    else if (key == UP || key == DOWN)
        for (int next = row + (key == UP ? -1 : 1); next >= 0 && next < ROWS_COUNT && rows[next].page == menu.page; next += key == UP ? -1 : 1)
            if (rows[next].kind != FACT && row_shown(next)) { menu.selected[menu.page] = next; forget(); break; }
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
            if (menu.open && !menu.lent && key != (unsigned)setting[SET_KEY] &&
                ((key != 40 && key != 44) || rows[chosen_row(menu.page)].kind != ACTION)) // held Enter presses a button once
                press((int)key);
            return 1;
        }
        if (event->key.repeat) return menu.open && !menu.lent; // of a key that went down for the game: its release is too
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
    if (!captures && event->type == MOUSE_MOTION) {
        int over = button_at(event->motion.x, event->motion.y);
        menu.renewed |= over != menu.over;
        menu.over = over;
        return 0; // the game follows the pointer all the same
    }
    if (!captures && event->type == BUTTON_DOWN && event->button.button == 1 && (menu.pressed = button_at(event->button.x, event->button.y))) {
        menu.buttons[1] = 1;
        menu.renewed = 1;
        return 1;
    }
    if (event->type == BUTTON_UP && event->button.button == 1 && menu.pressed) { // as in the game: where it was pressed
        int pressed = menu.pressed;
        menu.pressed = 0;
        menu.buttons[1] = 0;
        menu.renewed = 1;
        if (button_at(event->button.x, event->button.y) == pressed) button_press(pressed);
        return 1;
    }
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
    pthread_mutex_lock(&menuLock);
    int ours = event_locked(event);
    pthread_mutex_unlock(&menuLock);
    return ours;
}

int menu_captures(void)
{
    pthread_mutex_lock(&menuLock);
    int captures = menu.open && !menu.lent;
    pthread_mutex_unlock(&menuLock);
    return captures;
}

int menu_measures(void)
{
    pthread_mutex_lock(&menuLock);
    int measures = menu.open && menu.page == PAGE_DATA;
    pthread_mutex_unlock(&menuLock);
    return measures;
}

int menu_copies(void)
{
    pthread_mutex_lock(&menuLock);
    int copies = menu.copies;
    menu.copies = 0;
    pthread_mutex_unlock(&menuLock);
    return copies;
}

unsigned menu_clears(void)
{
    pthread_mutex_lock(&menuLock);
    unsigned clears = menu.clears;
    menu.clears = 0;
    pthread_mutex_unlock(&menuLock);
    return clears;
}

void menu_did(int what, int well)
{
    pthread_mutex_lock(&menuLock);
    menu.did = what;
    menu.well = well;
    menu.dirty = 1;
    pthread_mutex_unlock(&menuLock);
}

int menu_hides(void)
{
    pthread_mutex_lock(&menuLock);
    int hides = menu.hides;
    pthread_mutex_unlock(&menuLock);
    return hides;
}

int menu_compares(void)
{
    pthread_mutex_lock(&menuLock);
    int compares = menu.compares;
    pthread_mutex_unlock(&menuLock);
    return compares;
}

void menu_keys(unsigned char *keys, int count)
{
    pthread_mutex_lock(&menuLock);
    int captures = menu.open && !menu.lent;
    for (int i = 0; i < count && i < 512; i++)
        if (captures || menu.keys[i]) keys[i] = 0;
    pthread_mutex_unlock(&menuLock);
}

void menu_window(float width, float height)
{
    pthread_mutex_lock(&menuLock);
    menu.windowW = width;
    menu.windowH = height;
    pthread_mutex_unlock(&menuLock);
}
