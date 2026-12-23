// When the pictures of the optional part give way to the game's own window. No graphics card needed.
#include <assert.h>
#include "../src/hook/generator.c"

#define DEFINE(name, type) type r_gl##name;
GL_USED(DEFINE)
int setting[SETTINGS], frame;
static int stops, shows;

const char *mod_directory(void) { return "."; }
void log_line(const char *format, ...) { (void)format; }
void *sdl_function(const char *name) { (void)name; return NULL; }
Proc gl_function(const char *name) { (void)name; return NULL; }
const float *camera_scene(void) { return NULL; }
const float *camera_previous(void) { return NULL; }
int camera_cut(void) { return 0; }

static int init(HfLog log, HfGetProc get, const char *directory, void *target) { return 1; }
static int configure(int w, int h, int ow, int oh, int generated, int reflex, unsigned interval) { return 1; }
static int present(int reset) { return ++shows; }
static void stop(void) { stops++; }
static void end(void) {}
static int most(void) { return 1; }
static const char *status(void) { return "Reflex"; }

int main(void)
{
    static const FrameGenerator fake = {.init = init, .configure = configure, .present = present, .stop = stop, .shutdown = end,
                                        .max_generated = most, .status = status};
    part = &fake;
    window = &frame;
    swapInterval = 0;
    outputWidth = 1920, outputHeight = 1080;
    onScreen = setting[SET_REFLEX] = 1;
    assert(generator_present(0, 1) && shows == 1);
    // The compare view opens: the game swaps a few pictures of its own before the last one goes.
    for (int i = 0; i < SWAPS_BEFORE_LEAVING; i++) assert(!generator_present(0, 0) && !stops);
    assert(!generator_present(0, 0) && stops == 1);
    assert(!generator_present(0, 0) && stops == 1);
    // Closed again before that: nothing has to stop, and the next time counts from the start.
    assert(generator_present(0, 1) && !generator_present(0, 0) && generator_present(0, 1) && stops == 1);
    for (int i = 0; i < SWAPS_BEFORE_LEAVING; i++) assert(!generator_present(0, 0) && stops == 1);
    // A new size cannot wait, nor can a hidden window, not even in between.
    resized = 1;
    assert(!generator_present(0, 1) && stops == 2);
    resized = 0;
    assert(generator_present(0, 1));
    onScreen = 0;
    assert(!generator_present(0, 1) && stops == 3);
    puts("PASS: generator");
}
