// The menu: floating light panels, round buttons and one amber accent.
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "menu/paint.h"
#include "menu/state.h"
#include "menu/views.h"

static void icon(int page, double x, double y, unsigned color)
{
    cairo_set_line_cap(dc, CAIRO_LINE_CAP_ROUND);
    cairo_set_line_join(dc, CAIRO_LINE_JOIN_ROUND);
    if (page == PAGE_TERRAIN) { // hills under a sun
        static const double far[][2] = {{-14, 9}, {-5, -6}, {1, 3}, {5, -2}, {14, 9}, {-14, 9}};
        stroke(far, 6, x, y, color, 2.3);
        disc(x + 7, y - 9, 2.8, color, 1);
    } else if (page == PAGE_LOOKS) { // an eye
        static const double lid[][2] = {{-14, 0}, {-8, -6}, {0, -8.5}, {8, -6}, {14, 0}, {8, 6}, {0, 8.5}, {-8, 6}, {-14, 0}};
        stroke(lid, 9, x, y, color, 2.3);
        disc(x, y, 4, color, 1);
    } else if (page == PAGE_SMOOTHNESS) { // frames, one after the other
        for (int i = 0; i < 3; i++) border(x - 14 + i * 6, y - 10 + i * 3, 16, 14, 3, color, 0.4 + i * 0.3, 2.2);
    } else if (page == PAGE_DATA) { // a disk of two layers
        static const double side[][2] = {{-12, -7}, {-12, 7}}, other[][2] = {{12, -7}, {12, 7}};
        static const double turn[][2] = {{-12, 0}, {-8.5, 3}, {0, 4.5}, {8.5, 3}, {12, 0}}, lid[][2] = {{-12, 0}, {-8.5, -3}, {0, -4.5}, {8.5, -3}, {12, 0}};
        stroke(side, 2, x, y, color, 2.3);
        stroke(other, 2, x, y, color, 2.3);
        stroke(lid, 5, x, y - 7, color, 2.3);
        for (int i = 0; i < 3; i++) stroke(turn, 5, x, y - 7 + i * 7, color, 2.3);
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

static void world_text(char *text, size_t size, const MenuFacts *facts)
{
    snprintf(text, size, "%s", *facts->world ? facts->world : french() ? "aucun" : "none");
    char *hash = strrchr(text, '-'); // tells apart worlds of the same name, not for people
    if (hash && strlen(hash) == 9) *hash = 0;
}

static void ahead_text(char *text, size_t size, const MenuFacts *facts)
{
    if (!setting[SET_AHEAD]) snprintf(text, size, "–");
    else if (facts->ahead == AHEAD_NOT_HERE) snprintf(text, size, "%s", french() ? "seulement dans vos mondes solo" : "only in your solo worlds");
    else if (facts->ahead == AHEAD_WAITS) snprintf(text, size, "%s", french() ? "à la prochaine ouverture du monde" : "when you open the world again");
    else if (facts->ahead >= 100) snprintf(text, size, "%s", french() ? "terminé" : "done");
    else snprintf(text, size, french() ? "%d %%" : "%d%%", facts->ahead);
}

static void size_text(char *text, size_t size, long long bytes)
{
    double n = (double)bytes / 1024;
    int unit = 0;
    if (bytes < 0) { snprintf(text, size, "%s", french() ? "mesure…" : "measuring…"); return; }
    for (; n >= 1000 && unit < 2; unit++) n /= 1024;
    snprintf(text, size, "%.*f %c%c", unit == 2 && n < 100 ? 1 : 0, n, "KMG"[unit], french() ? 'o' : 'B');
    char *point = french() ? strchr(text, '.') : NULL;
    if (point) *point = ',';
}

// The status words of framegen.c, for people.
static void status_text(char *text, size_t size, const MenuFacts *facts)
{
    const char *status = facts->status;
    if (!*status || !strcmp(status, "Off")) status = french() ? "Par le jeu" : "By the game";
    else if (!strcmp(status, "Vulkan")) status = french() ? "Par Horizon" : "By Horizon";
    snprintf(text, size, "%s", status);
}

static void button(const char *text, double x, double y, double w, unsigned color, int full)
{
    box(x, y - 17, w, 34, 17, full ? color : WHITE, 1);
    border(x, y - 17, w, 34, 17, color, 1, 1.2);
    write_line(text, x + 8, y, w - 16, 15, 600, full ? WHITE : color, MIDDLE);
}

// Below the rows, for one with a button: what it does, the question it asks, and how it went.
static void draw_act(const Row *it, const MenuFacts *facts, double x, double w)
{
    char world[200], size[32], title[300], help[400];
    if (it->which == ACT_CLEAR && menu.asking) {
        world_text(world, sizeof world, facts);
        size_text(size, sizeof size, facts->here);
        snprintf(title, sizeof title, french() ? "Effacer « %s » ?" : "Clear \"%s\"?", world);
        snprintf(help, sizeof help, french() ? "Son terrain lointain (%s) sera supprimé, sans retour possible. Il ne reviendra que là où vous repasserez."
                                             : "Its distant terrain (%s) is deleted for good. It only comes back where you go again.",
                 facts->here < 0 ? "…" : size);
        write_line(title, x, FOOT + 24, w, 16, 700, RED, LEFT_OF);
        write_lines(help, x, FOOT + 50, w, HELP_LINES, 14, INK);
        return;
    }
    write_line(SAY(it->name), x, FOOT + 24, w, 16, 700, INK, LEFT_OF);
    write_lines(SAY(it->help), x, FOOT + 50, w, HELP_LINES, 14, MUTED);
    const char *news = "";
    if (menu.did == it->which && !menu.well) news = french() ? "Cela n'a pas fonctionné." : "That did not work.";
    else if (menu.did == ACT_COPY && it->which == ACT_COPY) news = french() ? "Copié : vous pouvez le coller." : "Copied: you can paste it now.";
    else if (menu.did == ACT_CLEAR && it->which == ACT_CLEAR)
        news = french() ? "Effacé. Le terrain autour de vous est déjà enregistré à nouveau." : "Cleared. The land around you is already being recorded again.";
    else if (it->which == ACT_CLEAR && !facts->visit)
        news = french() ? "Possible dans un monde, avec le terrain lointain activé." : "Possible in a world, with distant terrain on.";
    write_line(news, x, FOOT + 126, w, 13.5, 600, AMBER_INK, LEFT_OF);
}

static void draw_row(int row, const MenuFacts *facts)
{
    const Row *it = &rows[row];
    double y = row_top(row), middle = y + row_high(row) / 2.0, x = PANEL + 20, right = PANEL + PANEL_W - 32;
    int chosen = row == chosen_row(menu.page), over = menu.hover.part >= HIT_ROW && menu.hover.index == row;
    char text[256];
    if (it->kind == FACT) {
        if (it->which == FACT_WORLD) world_text(text, sizeof text, facts);
        else if (it->which == FACT_AHEAD) ahead_text(text, sizeof text, facts);
        else if (it->which == FACT_ALL) size_text(text, sizeof text, facts->all);
        else if (it->which == FACT_HERE && !facts->visit) snprintf(text, sizeof text, "–");
        else if (it->which == FACT_HERE) size_text(text, sizeof text, facts->here);
        else if (it->which == FACT_HIDE) {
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
    if (it->kind == ACTION) {
        double w = CONTROL_W / 2.0;
        int asking = it->which == ACT_CLEAR && menu.asking, can = it->which != ACT_CLEAR || facts->visit;
        write_line(SAY(it->name), x + 16, middle, right - CONTROL_W - x - 28, 16.5, chosen ? 600 : 500, can ? INK : FAINT, LEFT_OF);
        if (asking) button(SAY(it->value[0]), right - 2 * w, middle, w - 5, RED, menu.sure || (over && menu.hover.part == HIT_LESS));
        button(asking ? french() ? "Annuler" : "Cancel" : SAY(it->value[0]), right - w, middle, w, can ? AMBER_INK : FAINT,
               can && (over ? menu.hover.part == HIT_MORE : asking && !menu.sure));
        return;
    }
    int at = row_index(it->which), last = row_last(it->which);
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
    int row = menu.hover.part >= HIT_ROW && rows[menu.hover.index].kind != FACT ? menu.hover.index : chosen_row(menu.page);
    const Row *it = &rows[row];
    double x = PANEL + 32, w = PANEL_W - 64;
    char text[200];
    box(PANEL + 16, FOOT, PANEL_W - 32, 1, 0, LINE, 1);
    if (it->kind == ACTION) { draw_act(it, facts, x, w); return; }
    write_line(SAY(it->name), x, FOOT + 24, w, 16, 700, INK, LEFT_OF);
    write_lines(SAY(it->help), x, FOOT + 50, w, HELP_LINES, 14, MUTED);
    unsigned color = MUTED;
    int standard = 0;
    while (settingInfo[it->which].value[standard] != settingInfo[it->which].standard) standard++;
    const char *value = it->kind != SWITCH ? SAY(it->value[standard]) : settingInfo[it->which].standard ? (french() ? "Activé" : "On") : french() ? "Désactivé" : "Off";
    snprintf(text, sizeof text, french() ? "Par défaut : %s" : "Default: %s", value);
    if (it->which == SET_REFLEX && facts->generated && setting[SET_FRAMEGEN] && !setting[SET_REFLEX]) {
        snprintf(text, sizeof text, "%s", french() ? "Actif, car la génération d'images l'est." : "On, because frame generation is.");
        color = AMBER_INK;
    }
    if (it->which == SET_TARGET && setting[SET_TARGET]) {
        snprintf(text, sizeof text, french() ? "Détail en ce moment : %d %%" : "Detail right now: %d%%", facts->detail);
        color = AMBER_INK;
    }
    write_line(text, x, FOOT + 126, w, 13.5, 600, color, LEFT_OF);
    if (menu.page > PAGE_LOOKS || facts->cost < 0) return;
    snprintf(text, sizeof text, french() ? "Carte graphique : %.2f ms par image" : "Graphics card: %.2f ms per frame", facts->cost);
    write_line(text, x + w / 2, FOOT + 126, w / 2, 13.5, 600, INK, RIGHT_OF);
}

void draw_menu(const MenuFacts *facts)
{
    for (int page = 0; page < PAGES; page++) {
        if (!page_shown(page)) continue;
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
        if (rows[row].page == menu.page && row_shown(row)) draw_row(row, facts);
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
