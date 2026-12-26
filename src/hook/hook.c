// Hytale Horizon: stands in for the game's SDL3 library, which stays beside it under another name,
// and sees the OpenGL calls of the game. It lets Horizons record and draw distant terrain, hands
// finished frames to frame generation and Reflex, and shows its menu. It never touches the game's
// files, memory or network.
#include <pthread.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>
#include "core/clock.h"
#include "core/crash.h"
#include "core/files.h"
#include "core/settings.h"
#include "hook/addon.h"
#include "hook/camera.h"
#include "hook/frame.h"
#include "hook/generator.h"
#include "hook/overlay.h"
#include "hook/pace.h"
#include "hook/programs.h"
#include "hook/settings_page.h"
#include "hook/terrain.h"
#include "hook/watch.h"
#include "horizons/horizons.h"
#include "menu/menu.h"

__attribute__((used)) static const char marker[] = "HYTALE_HORIZON_PROXY_V1"; // the installers look for it
int frame = 1;

// Averages over the last frames, twice a second.
static void measure(MenuFacts *facts, double now)
{
    enum { KEPT = 512 };
    static float took[KEPT], fps, low, ms;
    static int at;
    static double last, updated;
    if (last && now > last) took[at++ % KEPT] = (float)(now - last);
    last = now;
    int count = at < KEPT ? at : KEPT;
    if (now - updated > 0.5 && count > 10) {
        float sum = 0, slowest = 0;
        int recent = 0, worst = count / 100 + 1;
        while (recent < count && sum < 1) sum += took[(at - 1 - recent++) % KEPT];
        float sorted[KEPT];
        memcpy(sorted, took, sizeof sorted);
        for (int i = 0; i < worst; i++) { // the slowest hundredth
            int most = i;
            for (int k = i + 1; k < count; k++)
                if (sorted[k] > sorted[most]) most = k;
            float swap = sorted[i];
            sorted[i] = sorted[most];
            sorted[most] = swap;
            slowest += sorted[i];
        }
        fps = (float)recent / sum;
        ms = sum / (float)recent * 1000;
        low = (float)worst / slowest;
        updated = now;
    }
    facts->fps = fps;
    facts->low = low;
    facts->ms = ms;
}

static void window_size(void *target, int *width, int *height)
{
    static bool (*pixels)(void *, int *, int *), (*size)(void *, int *, int *);
    if (!pixels) {
        pixels = (bool (*)(void *, int *, int *))sdl_function("SDL_GetWindowSizeInPixels");
        size = (bool (*)(void *, int *, int *))sdl_function("SDL_GetWindowSize");
    }
    int w = 0, h = 0;
    if (pixels) pixels(target, width, height);
    if (size && size(target, &w, &h)) menu_window((float)w, (float)h);
}

#ifndef HORIZON_VERSION
#define HORIZON_VERSION "unknown"
#endif

static void log_start(void)
{
    log_line("Hytale Horizon %s started", HORIZON_VERSION);
    const char *card = (const char *)r_glGetString(GL_RENDERER), *vendor = (const char *)r_glGetString(GL_VENDOR),
               *version = (const char *)r_glGetString(GL_VERSION);
    log_line("graphics card: %s, %s, OpenGL %s", card ? card : "?", vendor ? vendor : "?", version ? version : "?");
    crash_watch();
}

// What the player changes, so that the log tells what was on when something went wrong.
static void log_changes(void *target, int width, int height)
{
    static int known[SETTINGS], started, wasWidth, wasHeight, wasHidden, wasCompared, wasFocused = 1;
    static uint64_t (*flags)(void *);
    if (!flags) flags = (uint64_t (*)(void *))sdl_function("SDL_GetWindowFlags");
    for (int i = 0; i < SETTINGS; i++) {
        if (!started || known[i] != setting[i]) log_line("setting: %s = %d", settingInfo[i].name, setting[i]);
        known[i] = setting[i];
    }
    started = 1;
    if (width != wasWidth || height != wasHeight) log_line("window: %dx%d", width, height);
    wasWidth = width;
    wasHeight = height;
    int hidden = menu_hides(), compared = menu_compares(), focused = !flags || flags(target) & 0x200;
    if (hidden != wasHidden) log_line("distant terrain %s with F9", hidden ? "hidden" : "shown");
    if (compared != wasCompared) log_line("map %s", compared ? "opened" : "closed");
    if (focused != wasFocused) log_line("the window %s", focused ? "is in front again" : "is not in front");
    wasHidden = hidden;
    wasCompared = compared;
    wasFocused = focused;
}

static void log_health(int detail)
{
    HzHealth h = hz_health();
    int dropped = terrain_dropped();
    if (h.pictures)
        log_line("terrain: %.1f ms of the game's time for each frame, %.1f at most; %d of %d frames with earlier nodes, %d in a row; "
                 "missing %d times; %d chunks known; detail %d",
                 h.spent * 1000 / h.pictures, h.spentMost * 1000, h.kept, h.pictures, h.keptMost, dropped, h.known, detail);
    if (h.timed)
        log_line("terrain: %.2f ms of the graphics card for each frame, %.2f at most; hidden parts left out in %d of %d frames",
                 h.card / h.timed, h.cardMost, h.culled, h.pictures);
    if (h.pictures)
        log_line("terrain on the card: %d of %d MB, no room in %d frames; saved %d files, %d MB, %.0f ms at most for one", h.used, h.room,
                 h.crowded, h.files, h.written, h.fileMost * 1000);
    if (h.pictures && h.passed > 0)
        log_line("terrain: the worker took %.1f%% of a core; %d meshes came again or anew, %d of them as before; nodes chosen for %d of %d frames",
                 h.worked * 100 / h.passed, h.meshes, h.alike, h.chosen, h.pictures);
    if (h.spentMost > 0.1) log_line(PROBLEM "distant terrain held up the game for %.0f ms", h.spentMost * 1000);
    if (h.pictures > 60 && h.kept == h.pictures) log_line(PROBLEM "the worker has kept the terrain to itself for %d frames", h.keptMost);
}

EXPORT bool SDL_GL_SwapWindow(void *target)
{
    SDL(bool, "SDL_GL_SwapWindow", void *);
    if (!gl_ready()) return real(target);
    static int started;
    if (!started++) {
        log_start();
        menu_game_files(read_interface);
    }
    static double told;
    int width = 0, height = 0;
    double now = seconds();
    window_size(target, &width, &height);
    log_changes(target, width, height);
    if (!setting[SET_HOOK]) { // the game as it is, but watched
        watch_game(width, height);
        watch_final(width, height);
        double handed = seconds();
        bool ok = real(target);
        watch_swapped(target, ok, now, handed, seconds(), 0, 0, 0);
        if (now - told > 5) told = now, watch_report();
        frame++;
        return ok;
    }
    int scene = terrain_lit();
    watch_game(width, height);
    watch_state_before();
    generator_window(target, width, height, now);

    MenuFacts facts = {.shown = generator_shown(), .generated = generator_most(), .reflex = generator_reflex(), .status = generator_status(),
                       .world = terrain_world(), .hidden = menu_hides(), .cost = hz_cost(), .here = -1, .all = -1, .visit = hz_visit()};
    HzAhead ahead = hz_ahead_state();
    facts.ahead = !ahead.here ? AHEAD_NOT_HERE : !ahead.answers ? AHEAD_WAITS : (int)(ahead.part * 100);
    addon_follow();
    if (menu_measures()) {
        HzDisk disk = hz_disk();
        facts.here = disk.here;
        facts.all = disk.all;
    }
    static int detail = 100;
    if (terrain_lit()) detail = pace_detail(setting[SET_TERRAIN] ? setting[SET_TARGET] : 0, setting[SET_DETAIL], facts.cost, now);
    terrain_detail(facts.detail = detail);
    measure(&facts, now);
    if (terrain_lit()) generator_scene_ends();
    int compares = terrain_compare(width, height);
    int menu = 0;
    if (width > 0 && height > 0 && setting[SET_OVERLAY]) {
        MenuPicture picture = menu_draw(width, height, &facts, now);
        menu = picture.pixels != NULL;
        settings_page_frame(width, height);
        SettingsPage page = settings_page();
        MenuPicture buttons = menu_buttons(&(MenuButtons){page.shown, page.x, page.y, page.scale});
        overlay_show(OVERLAY_BUTTONS, &buttons, width, height);
        overlay_show(OVERLAY_MENU, &picture, width, height);
    }
    watch_state_after();
    watch_final(width, height);
    // The view of the recorded terrain covers the game: nothing to generate pictures between.
    int shown = generator_present(terrain_lit(), !compares);
    if (now - told > 5) {
        told = now;
        log_line("%.0f fps, slowest hundredth %.0f, %d shown for each, %s", facts.fps, facts.low, generator_shown(),
                 generator_wanted() ? generator_status() : "shown by the game");
        log_health(facts.detail);
        watch_report();
    }
    unsigned clears = menu_clears(); // last, when nothing of this frame needs the terrain any more
    if (clears) menu_did(ACT_CLEAR, clears == hz_visit() && hz_clear());
    double handed = seconds();
    bool ok = shown ? true : real(target);
    watch_swapped(target, ok, now, handed, seconds(), scene, terrain_drawn(), menu);
    frame++;
    return ok;
}

// For other mods that share the game with this one, such as Mizue: a button for their menu on the game's settings page,
// beside the one of this menu. See menu_register for what the two functions may do. Returns 1 when the button is drawn here.
EXPORT int HorizonRegisterMod(const char *name, void (*open)(void), int (*is_open)(void))
{
    addon_for_companion();
    int fits = setting[SET_HOOK] && setting[SET_OVERLAY] && menu_register(name, open, is_open);
    log_line("the mod %.31s asks for a button on the settings page: %s", name ? name : "?", fits ? "yes" : "no room");
    return fits;
}

EXPORT bool SDL_GL_SetAttribute(int attribute, int value)
{
    SDL(bool, "SDL_GL_SetAttribute", int, int);
    watch_asked(attribute, value);
    return real(attribute, value);
}

EXPORT bool SDL_GL_SetSwapInterval(int interval)
{
    SDL(bool, "SDL_GL_SetSwapInterval", int);
    generator_swap_interval(interval);
    return real(interval);
}

EXPORT void SDL_Quit(void)
{
    SDL(void, "SDL_Quit", void);
    hz_leave();
    real();
}

EXPORT Proc SDL_GL_GetProcAddress(const char *name)
{
    static pthread_once_t once = PTHREAD_ONCE_INIT;
    pthread_once(&once, settings_load);
    Proc found = gl_function(name), ours = NULL;
    if (setting[SET_HOOK] && found && !strncmp(name, "gl", 2) && !(ours = programs_hook(name, found)) && !(ours = camera_hook(name, found)))
        ours = terrain_hook(name, found);
    return ours ? ours : found;
}
