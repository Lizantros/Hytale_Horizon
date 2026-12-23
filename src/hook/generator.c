// See generator.h.
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "core/clock.h"
#include "core/files.h"
#include "core/settings.h"
#include "framegen/framegen.h"
#include "hook/camera.h"
#include "hook/frame.h"
#include "hook/generator.h"
#include "hook/gl.h"

enum { FAILED = -1, UNTRIED, READY };
static int state, running;
static void *window;
static int swapInterval = 1, outputWidth, outputHeight, renderWidth, renderHeight;
static int resized;     // in this frame; the game's window takes its new size only when the game swaps it
static int onScreen;    // the game's window
static int sceneCopied; // the frame whose picture without the interface was taken

int generator_wanted(void) { return HAS_VULKAN && (setting[SET_FRAMEGEN] || setting[SET_REFLEX]); }
int generator_running(void) { return running; }
int generator_most(void) { return !HAS_VULKAN ? 0 : state == READY ? hf_max_generated() : -1; }
int generator_shown(void) { return running ? (int)hf_shown() : 1; }
const char *generator_status(void) { return generator_wanted() ? hf_status() : ""; }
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

static void give_up(void)
{
    log_line("framegen: %s", hf_status());
    hf_shutdown();
    state = FAILED;
    running = 0;
}

static int prepare(int width, int height)
{
    static int tried;
    int wanted = setting[SET_FRAMEGEN] << 4 | setting[SET_REFLEX];
    if (tried != wanted) {
        tried = wanted;
        if (state == FAILED) state = UNTRIED;
    }
    if (state == FAILED || !window || !outputWidth || !onScreen) return 0;
    if (state == UNTRIED) {
        char directory[4200];
        snprintf(directory, sizeof directory, "%s/files/dlss", mod_directory());
        if (!hf_init(log_line, gl_function, directory, window)) {
            give_up();
            return 0;
        }
        state = READY;
    }
    int generated = setting[SET_FRAMEGEN] < hf_max_generated() ? setting[SET_FRAMEGEN] : hf_max_generated();
    if (hf_configure(width, height, outputWidth, outputHeight, generated, setting[SET_REFLEX], frame_interval(generated))) {
        running = 1;
        return 1;
    }
    give_up();
    return 0;
}

void generator_window(void *target, int width, int height, double now)
{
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
    if (running) hf_render_begins();
}

void generator_scene(int width, int height, int depthUnit, unsigned horizon)
{
    if (!HAS_VULKAN || !setting[SET_FRAMEGEN]) return;
    renderWidth = width;
    renderHeight = height;
    if (!prepare(renderWidth, renderHeight) || depthUnit < 0) return;
    GLint depth = 0;
    r_glGetIntegeri_v(GL_TEXTURE_BINDING_2D, (GLuint)depthUnit, &depth);
    hf_inputs((GLuint)depth, horizon, camera_scene(), camera_previous());
}

void generator_before_interface(void)
{
    if (sceneCopied == frame || !running) return;
    GLint target = -1;
    r_glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &target);
    if (target) return;
    sceneCopied = frame;
    hf_hudless();
}

void generator_scene_ends(void)
{
    if (running && sceneCopied != frame) hf_hudless();
}

int generator_present(int scene, int allowed)
{
    if (!generator_wanted() || !onScreen || resized || !allowed) {
        if (running) hf_stop();
        running = 0;
        return 0;
    }
    if (!renderWidth || !setting[SET_FRAMEGEN]) renderWidth = outputWidth, renderHeight = outputHeight;
    // In a menu of the game there is no scene, and no picture is generated.
    if (!(scene && setting[SET_FRAMEGEN] ? running : prepare(renderWidth, renderHeight))) return 0;
    int shown = hf_present(camera_cut());
    if (!shown && strstr(hf_status(), "failed")) give_up();
    return shown;
}
