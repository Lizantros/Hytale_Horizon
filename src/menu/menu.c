// Decides what to show, and draws it anew when it has changed.
#include <math.h>
#include "menu/menu.h"
#include "menu/paint.h"
#include "menu/state.h"
#include "menu/views.h"

MenuPicture menu_draw(int width, int height, const MenuFacts *facts, double now)
{
    static float alpha;
    static double last, drawn;
    static cairo_surface_t *surface;
    static int showing; // 0 nothing, 1 the counter, 2 the menu
    pthread_mutex_lock(&menuLock);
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
    if (menu.most != facts->generated || menu.reflex != facts->reflex) {
        menu.most = facts->generated;
        menu.reflex = facts->reflex;
        menu.dirty = 1;
        menu_settle();
    }
    if (menu.visit != facts->visit) { // the question was about another world
        menu.visit = facts->visit;
        menu.asking = 0;
        menu.dirty = 1;
    }
    int changed = show && (menu.dirty || show != showing || now - drawn > 0.5);
    showing = show;
    if (changed) {
        menu.dirty = 0;
        drawn = now;
        if (!paint_begin(PICTURE_MENU, show == 2 ? MENU_W : COUNTER_W, show == 2 ? MENU_H : COUNTER_H, scale)) showing = show = 0;
        else {
            (show == 2 ? draw_menu : draw_counter)(facts);
            surface = paint_end();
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
    pthread_mutex_unlock(&menuLock);
    return picture;
}
