// See generator.h.
#include <dlfcn.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "core/clock.h"
#include "core/files.h"
#include "core/settings.h"
#include "framegen/framegen.h"
#include "framegen/cards.h"
#include "hook/camera.h"
#include "hook/frame.h"
#include "hook/generator.h"
#include "hook/gl.h"

enum { FAILED = -1, UNTRIED, READY };
enum { SWAPS_BEFORE_LEAVING = 3 };
static int state, running;
static int leaving; // swaps of the game's own window since the last picture shown over it, 0 for none
static void *window;
static int swapInterval = 1, outputWidth, outputHeight, renderWidth, renderHeight;
static int resized;     // in this frame; the game's window takes its new size only when the game swaps it
static int onScreen;    // the game's window
static int sceneCopied; // the frame whose picture without the interface was taken

// ---- The optional part

#ifdef _WIN32
#define PART "horizon-framegen.dll"
#else
#define PART "horizon-framegen.so"
#endif
static const FrameGenerator *part; // NULL: not installed, or not for this graphics card
static int cardGenerates;

static const char *part_directory(void)
{
    static char directory[4200];
    if (!*directory) snprintf(directory, sizeof directory, "%s/framegen", mod_directory());
    return directory;
}

static void look_for_part(void)
{
    char path[4300];
    snprintf(path, sizeof path, "%s/" PART, part_directory());
    FILE *file = fopen(path, "rb");
    if (!file) return;
    fclose(file);
    const char *vendor = (const char *)r_glGetString(GL_VENDOR), *card = (const char *)r_glGetString(GL_RENDERER);
    if (!vendor || !card || !strstr(vendor, "NVIDIA")) {
        log_line("framegen: not for this graphics card, %s", card ? card : "unknown");
        return;
    }
    void *library = dlopen(path, RTLD_NOW | RTLD_LOCAL);
    HfPart get = library ? (HfPart)dlsym(library, "horizon_framegen") : NULL;
    if (!get || get()->version != HF_VERSION) {
        log_line(PROBLEM "framegen: %s cannot be used, install the mod again", path);
        return;
    }
    part = get();
    cardGenerates = card_generates(card);
}

static int wants_generation(void) { return generator_most() ? setting[SET_FRAMEGEN] : 0; }

int generator_wanted(void) { return part && (wants_generation() || setting[SET_REFLEX]); }
int generator_reflex(void) { return part != NULL; }
int generator_most(void) { return !part || !cardGenerates ? 0 : state == READY ? part->max_generated() : -1; }
int generator_shown(void) { return running ? (int)part->shown() : 1; }
const char *generator_status(void) { return generator_wanted() ? part->status() : ""; }
void generator_swap_interval(int interval) { swapInterval = interval; }

// Vulkan does not wait for the screen as the game's vertical sync does: Reflex keeps the pace.
static unsigned frame_interval(int generated)
{
    if (!swapInterval) return 0;
    typedef struct { uint32_t display, format; int w, h; float density, rate; } Mode;
    SDL(uint32_t, "SDL_GetDisplayForWindow", void *);
    static const Mode *(*mode)(uint32_t);
    if (!mode) mode = (const Mode *(*)(uint32_t))sdl_function("SDL_GetCurrentDisplayMode");
    static double checked;
    static float rate;
    if (seconds() - checked > 2 && real && mode) {
        const Mode *now = mode(real(window));
        checked = seconds();
        rate = now ? now->rate : 0;
    }
    return rate > 20 ? (unsigned)((float)(generated + 1) * 1e6f / rate) : 0;
}

// The game's window still holds what it showed long ago. The last picture stays over it until the
// game has swapped new ones, or the old one would flash.
static void leave(int atOnce)
{
    if (running) leaving = 1;
    running = 0;
    if (leaving && (atOnce || leaving++ > SWAPS_BEFORE_LEAVING)) {
        part->stop();
        leaving = 0;
    }
}

static void give_up(void)
{
    log_line(PROBLEM "framegen: %s", part->status());
    part->shutdown();
    state = FAILED;
    running = leaving = 0;
}

static int prepare(int width, int height)
{
    static int tried;
    int wanted = wants_generation() << 4 | setting[SET_REFLEX];
    if (tried != wanted) {
        tried = wanted;
        if (state == FAILED) state = UNTRIED;
    }
    if (state == FAILED || !window || !outputWidth || !onScreen) return 0;
    if (state == UNTRIED) {
        if (!part->init(log_line, gl_function, part_directory(), window)) {
            give_up();
            return 0;
        }
        state = READY;
    }
    int generated = wants_generation() < part->max_generated() ? wants_generation() : part->max_generated();
    if (part->configure(width, height, outputWidth, outputHeight, generated, setting[SET_REFLEX], frame_interval(generated))) {
        running = 1;
        leaving = 0;
        return 1;
    }
    give_up();
    return 0;
}

void generator_window(void *target, int width, int height, double now)
{
    if (!window) look_for_part();
    window = target;
    resized = width != outputWidth || height != outputHeight;
    outputWidth = width;
    outputHeight = height;
    // Pictures shown over the game's window need that window on the screen, and Wayland opens it with
    // the first picture that the game itself swaps while it is not hidden. The game starts hidden.
    static uint64_t (*flags)(void *);
    static int own;
    static double since;
    if (!flags) flags = (uint64_t (*)(void *))sdl_function("SDL_GetWindowFlags");
    if (!since || (flags && flags(target) & (0x8 | 0x40))) own = 0, since = now; // hidden, minimized
    onScreen = own >= 10 && now - since > 0.5;
    if (!onScreen) own++;
}

void generator_render_begins(void)
{
    if (running) part->render_begins();
}

void generator_scene(int width, int height, int depthUnit, unsigned horizon)
{
    if (!wants_generation()) return;
    renderWidth = width;
    renderHeight = height;
    if (!prepare(renderWidth, renderHeight) || depthUnit < 0) return;
    GLint depth = 0;
    r_glGetIntegeri_v(GL_TEXTURE_BINDING_2D, (GLuint)depthUnit, &depth);
    part->inputs((GLuint)depth, horizon, camera_scene(), camera_previous());
}

void generator_before_interface(void)
{
    if (sceneCopied == frame || !running) return;
    GLint target = -1;
    r_glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &target);
    if (target) return;
    sceneCopied = frame;
    part->hudless();
}

void generator_scene_ends(void)
{
    if (running && sceneCopied != frame) part->hudless();
}

int generator_present(int scene, int allowed)
{
    if (!generator_wanted() || !onScreen || resized || !allowed) {
        leave(!onScreen || resized);
        return 0;
    }
    if (!renderWidth || !wants_generation()) renderWidth = outputWidth, renderHeight = outputHeight;
    // In a menu of the game there is no scene, and no picture is generated.
    if (!(scene && wants_generation() ? running : prepare(renderWidth, renderHeight))) return 0;
    int shown = part->present(camera_cut());
    if (!shown && strstr(part->status(), "failed")) give_up();
    return shown;
}
