// See watch.h.
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "core/clock.h"
#include "core/files.h"
#include "core/settings.h"
#include "hook/driver.h"
#include "hook/frame.h"
#include "hook/gl.h"
#include "hook/watch.h"
#include "horizons/horizons.h"

// Its own functions, so that the mod works where one of them is missing.
#define WATCH_USED(X)                                                                                              \
    X(GetError, PFNGLGETERRORPROC) X(ReadPixels, PFNGLREADPIXELSPROC) X(BlitFramebuffer, PFNGLBLITFRAMEBUFFERPROC) \
    X(FenceSync, PFNGLFENCESYNCPROC) X(ClientWaitSync, PFNGLCLIENTWAITSYNCPROC) X(DeleteSync, PFNGLDELETESYNCPROC) \
    X(GenBuffers, PFNGLGENBUFFERSPROC) X(GenFramebuffers, PFNGLGENFRAMEBUFFERSPROC)                                \
    X(GenRenderbuffers, PFNGLGENRENDERBUFFERSPROC) X(BindRenderbuffer, PFNGLBINDRENDERBUFFERPROC)                  \
    X(RenderbufferStorage, PFNGLRENDERBUFFERSTORAGEPROC) X(CheckFramebufferStatus, PFNGLCHECKFRAMEBUFFERSTATUSPROC) \
    X(FramebufferRenderbuffer, PFNGLFRAMEBUFFERRENDERBUFFERPROC) X(GetIndexed, PFNGLGETINTEGERI_VPROC)             \
    X(IsEnabledi, PFNGLISENABLEDIPROC) X(GetTexParameteriv, PFNGLGETTEXPARAMETERIVPROC)                            \
    X(GetTexParameterfv, PFNGLGETTEXPARAMETERFVPROC) X(GetSamplerParameteriv, PFNGLGETSAMPLERPARAMETERIVPROC)      \
    X(GetSamplerParameterfv, PFNGLGETSAMPLERPARAMETERFVPROC) X(GetStringi, PFNGLGETSTRINGIPROC)
#define DEFINE(name, type) static type w_##name;
WATCH_USED(DEFINE)
#undef DEFINE

enum { ACROSS = 64, DOWN = 36, CELLS = ACROSS * DOWN, SLOTS = 6, KEPT = 64, LINES = 1500 };
typedef struct {
    int frame, scene, terrain, menu, ok;
    double apart, own, swap; // milliseconds: since the swap before, for the mod at the swap, for the swap
    unsigned error;          // of the game or of the mod, seen at this swap
} Fact;
static Fact fact[KEPT];
static struct {
    GLsync fence;
    GLuint buffer;
    int frame;
} slot[SLOTS];
static int state; // 0 not tried, 1 works, -1 not
static int at, oldest, waiting, taken; // taken: the slot of this frame, or -1
static GLuint picture, storage;
static GLuint whole, wholeStorage; // the window with a single sample for each pixel, when it has several
static int samples, wholeWidth, wholeHeight, asked[2]; // asked: by the game, for the window
static int lines, looked, missed, black, flashes, slow, failed;
static double spent, spentMost, spentNow, ownAll, swapAll; // seconds of the checks; milliseconds of the mod and of the swap
static int swaps;
static int dark[2], darkSince[2], lit[2]; // the game's picture, the final one
static unsigned char cells[3][CELLS];
static int cellsFrame[3];

static void note(const char *what, int of)
{
    const Fact *f = &fact[of % KEPT];
    if (lines++ >= LINES) return;
    if (f->frame != of) { log_line("check: frame %d, %d frames ago: %s", of, frame - of, what); return; }
    log_line("check: frame %d, %d frames ago: %s (scene %d, distant terrain %d, menu %d; %.1f ms after the one before, mod %.1f ms, swap %.1f ms%s)",
             of, frame - of, what, f->scene, f->terrain, f->menu, f->apart, f->own, f->swap, f->ok ? "" : ", swap failed");
}

// The log counts these.
static void wrong(const char *what) { log_line(PROBLEM "check: frame %d: %s", frame, what); }

static int setup(void)
{
    if (state) return state > 0;
    state = -1;
#define LOAD(name, type) if (!(w_##name = (type)gl_function(strcmp(#name, "GetIndexed") ? "gl" #name : "glGetIntegeri_v"))) return 0;
    WATCH_USED(LOAD)
#undef LOAD
    GLint draw, bound, pack;
    r_glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &draw);
    r_glGetIntegerv(GL_RENDERBUFFER_BINDING, &bound);
    r_glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING, &pack);
    r_glBindFramebuffer(GL_DRAW_FRAMEBUFFER, 0);
    r_glGetIntegerv(GL_SAMPLES, &samples);
    w_GenRenderbuffers(1, &storage);
    w_BindRenderbuffer(GL_RENDERBUFFER, storage);
    w_RenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, ACROSS, DOWN * 2);
    w_BindRenderbuffer(GL_RENDERBUFFER, (GLuint)bound);
    w_GenFramebuffers(1, &picture);
    r_glBindFramebuffer(GL_DRAW_FRAMEBUFFER, picture);
    w_FramebufferRenderbuffer(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, storage);
    int complete = w_CheckFramebufferStatus(GL_DRAW_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
    r_glBindFramebuffer(GL_DRAW_FRAMEBUFFER, (GLuint)draw);
    for (int i = 0; i < SLOTS; i++) {
        w_GenBuffers(1, &slot[i].buffer);
        r_glBindBuffer(GL_PIXEL_PACK_BUFFER, slot[i].buffer);
        r_glBufferData(GL_PIXEL_PACK_BUFFER, CELLS * 2 * 4, NULL, GL_STREAM_READ);
    }
    r_glBindBuffer(GL_PIXEL_PACK_BUFFER, (GLuint)pack);
    log_line("check: the window has %d samples, looking at pictures: %s", samples, complete ? "yes" : "no");
    log_line("check: the game asked for a window with %d samples in %d buffers", asked[1], asked[0]);
    driver_forces_filtering();
    if (complete) state = 1;
    return state > 0;
}

// ---- Looking at pictures, without ever waiting for the graphics card

static void judge(int which, int of, const unsigned char *pixel)
{
    static const char *const whose[2] = {"the game's picture", "the finished picture"};
    unsigned char now[CELLS];
    int sum = 0;
    for (int i = 0; i < CELLS; i++) {
        const unsigned char *p = pixel + i * 4;
        now[i] = p[0] > p[1] ? (p[0] > p[2] ? p[0] : p[2]) : p[1] > p[2] ? p[1] : p[2];
        sum += now[i];
    }
    int mean = sum / CELLS;
    char text[160];
    if (mean < 5 && !dark[which] && lit[which]) {
        dark[which] = 1;
        darkSince[which] = of;
        black += which;
        snprintf(text, sizeof text, "%s turns black, brightness %d after %d", whose[which], mean, lit[which]);
        note(text, of);
    } else if (mean >= 5 && dark[which]) {
        dark[which] = 0;
        snprintf(text, sizeof text, "%s is back after %d black frames", whose[which], of - darkSince[which]);
        note(text, of);
    }
    if (mean >= 5) lit[which] = mean;
    if (!which) return;
    // Parts that were black for a single picture.
    memcpy(cells[of % 3], now, sizeof now);
    cellsFrame[of % 3] = of;
    const unsigned char *first = cells[(of + 1) % 3], *middle = cells[(of + 2) % 3];
    if (cellsFrame[(of + 1) % 3] != of - 2 || cellsFrame[(of + 2) % 3] != of - 1) return;
    int count = 0;
    for (int i = 0; i < CELLS; i++) count += middle[i] < 8 && first[i] > 40 && now[i] > 40;
    if (count < CELLS / 20) return;
    flashes++;
    snprintf(text, sizeof text, "%d%% of the finished picture was black for this frame only", count * 100 / CELLS);
    note(text, of - 1);
}

static void collect(void)
{
    while (waiting) {
        GLenum done = w_ClientWaitSync(slot[oldest].fence, 0, 0);
        if (done != GL_ALREADY_SIGNALED && done != GL_CONDITION_SATISFIED) return;
        w_DeleteSync(slot[oldest].fence);
        GLint pack;
        r_glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING, &pack);
        r_glBindBuffer(GL_PIXEL_PACK_BUFFER, slot[oldest].buffer);
        const unsigned char *pixel = r_glMapBufferRange(GL_PIXEL_PACK_BUFFER, 0, CELLS * 2 * 4, GL_MAP_READ_BIT);
        if (pixel) {
            static unsigned char copy[CELLS * 2 * 4];
            memcpy(copy, pixel, sizeof copy);
            r_glUnmapBuffer(GL_PIXEL_PACK_BUFFER);
            looked++;
            judge(0, slot[oldest].frame, copy);
            judge(1, slot[oldest].frame, copy + CELLS * 4);
        }
        r_glBindBuffer(GL_PIXEL_PACK_BUFFER, (GLuint)pack);
        oldest = (oldest + 1) % SLOTS;
        waiting--;
    }
}

// Pictures with several samples can only be copied at their own size.
static void resolve(int width, int height)
{
    if (!whole) {
        w_GenFramebuffers(1, &whole);
        w_GenRenderbuffers(1, &wholeStorage);
    }
    r_glBindFramebuffer(GL_DRAW_FRAMEBUFFER, whole);
    if (width != wholeWidth || height != wholeHeight) {
        GLint bound;
        r_glGetIntegerv(GL_RENDERBUFFER_BINDING, &bound);
        w_BindRenderbuffer(GL_RENDERBUFFER, wholeStorage);
        w_RenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, width, height);
        w_BindRenderbuffer(GL_RENDERBUFFER, (GLuint)bound);
        w_FramebufferRenderbuffer(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, wholeStorage);
        wholeWidth = width;
        wholeHeight = height;
    }
    w_BlitFramebuffer(0, 0, width, height, 0, 0, width, height, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    r_glBindFramebuffer(GL_READ_FRAMEBUFFER, whole);
}

static void look(int width, int height, int half)
{
    GLint draw, read;
    GLboolean scissor = r_glIsEnabled(GL_SCISSOR_TEST), srgb = r_glIsEnabled(GL_FRAMEBUFFER_SRGB);
    r_glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &draw);
    r_glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &read);
    if (scissor) r_glDisable(GL_SCISSOR_TEST);
    if (srgb) r_glDisable(GL_FRAMEBUFFER_SRGB);
    r_glBindFramebuffer(GL_READ_FRAMEBUFFER, 0);
    if (samples > 1) resolve(width, height);
    r_glBindFramebuffer(GL_DRAW_FRAMEBUFFER, picture);
    w_BlitFramebuffer(0, 0, width, height, 0, DOWN * half, ACROSS, DOWN * (half + 1), GL_COLOR_BUFFER_BIT, GL_NEAREST);
    if (half) {
        static const GLenum packing[] = {GL_PACK_ALIGNMENT, GL_PACK_ROW_LENGTH, GL_PACK_SKIP_ROWS, GL_PACK_SKIP_PIXELS};
        GLint packed[4], pack;
        for (int i = 0; i < 4; i++) {
            r_glGetIntegerv(packing[i], &packed[i]);
            r_glPixelStorei(packing[i], i ? 0 : 4);
        }
        r_glGetIntegerv(GL_PIXEL_PACK_BUFFER_BINDING, &pack);
        r_glBindFramebuffer(GL_READ_FRAMEBUFFER, picture);
        r_glBindBuffer(GL_PIXEL_PACK_BUFFER, slot[taken].buffer);
        w_ReadPixels(0, 0, ACROSS, DOWN * 2, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
        r_glBindBuffer(GL_PIXEL_PACK_BUFFER, (GLuint)pack);
        for (int i = 0; i < 4; i++) r_glPixelStorei(packing[i], packed[i]);
        slot[taken].fence = w_FenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
        slot[taken].frame = frame;
        at = (at + 1) % SLOTS;
        waiting++;
    }
    r_glBindFramebuffer(GL_READ_FRAMEBUFFER, (GLuint)read);
    r_glBindFramebuffer(GL_DRAW_FRAMEBUFFER, (GLuint)draw);
    if (scissor) r_glEnable(GL_SCISSOR_TEST);
    if (srgb) r_glEnable(GL_FRAMEBUFFER_SRGB);
}

static void look_at_game(int width, int height)
{
    if (!setup()) return;
    collect();
    if (setting[SET_CHECK] < 2 || width <= 0 || height <= 0) return;
    if (waiting == SLOTS) { missed++; return; }
    taken = at;
    look(width, height, 0);
}

void watch_game(int width, int height)
{
    taken = -1;
    if (!setting[SET_CHECK]) return;
    double from = seconds();
    look_at_game(width, height);
    spentNow = seconds() - from;
}

void watch_final(int width, int height)
{
    if (!setting[SET_CHECK] || taken < 0) return;
    double from = seconds();
    look(width, height, 1);
    spentNow += seconds() - from;
}

// ---- What the mod leaves behind

enum { TARGETS = 4, VALUES = 24 + TARGETS * 8 };
static GLint before[VALUES];
static int compared;

static void read_state(GLint *out)
{
    static const GLenum one[] = {GL_CURRENT_PROGRAM, GL_VERTEX_ARRAY_BINDING, GL_DRAW_FRAMEBUFFER_BINDING, GL_READ_FRAMEBUFFER_BINDING,
                                 GL_ACTIVE_TEXTURE, GL_TEXTURE_BINDING_2D, GL_SAMPLER_BINDING, GL_ARRAY_BUFFER_BINDING, GL_UNIFORM_BUFFER_BINDING,
                                 GL_PIXEL_PACK_BUFFER_BINDING, GL_PIXEL_UNPACK_BUFFER_BINDING, GL_DEPTH_FUNC};
    static const GLenum on[] = {GL_DEPTH_TEST, GL_SCISSOR_TEST, GL_CULL_FACE, GL_STENCIL_TEST, GL_FRAMEBUFFER_SRGB, GL_RASTERIZER_DISCARD};
    static const GLenum each[] = {GL_BLEND_SRC_RGB, GL_BLEND_DST_RGB, GL_BLEND_SRC_ALPHA, GL_BLEND_DST_ALPHA, GL_BLEND_EQUATION_RGB,
                                  GL_BLEND_EQUATION_ALPHA};
    int n = 0;
    for (int i = 0; i < 12; i++) r_glGetIntegerv(one[i], &out[n++]);
    for (int i = 0; i < 6; i++) out[n++] = r_glIsEnabled(on[i]);
    r_glGetIntegerv(GL_VIEWPORT, out + n);
    n += 4;
    out[n++] = 0;
    out[n++] = 0;
    for (int t = 0; t < TARGETS; t++) {
        for (int i = 0; i < 6; i++) w_GetIndexed(each[i], (GLuint)t, &out[n++]);
        GLint mask[4] = {0};
        w_GetIndexed(GL_COLOR_WRITEMASK, (GLuint)t, mask);
        out[n++] = mask[0] | mask[1] << 1 | mask[2] << 2 | mask[3] << 3;
        out[n++] = w_IsEnabledi(GL_BLEND, (GLuint)t);
    }
}

void watch_state_before(void)
{
    compared = setting[SET_CHECK] && state > 0 && (frame < 100 || frame % 600 == 0);
    if (compared) read_state(before);
}

void watch_state_after(void)
{
    static int told;
    GLint after[VALUES];
    if (!compared) return;
    read_state(after);
    for (int i = 0; i < VALUES && told < 40; i++)
        if (after[i] != before[i]) {
            told++;
            log_line(PROBLEM "check: the mod left OpenGL value %d changed, %d instead of %d", i, after[i], before[i]);
        }
}

void watch_asked(int attribute, int value) // of SDL_GLAttr: 13 multisample buffers, 14 samples
{
    if (attribute == 13 || attribute == 14) asked[attribute - 13] = value;
}

static int has(const char *wanted)
{
    GLint count = 0;
    r_glGetIntegerv(GL_NUM_EXTENSIONS, &count);
    for (int i = 0; i < count; i++) {
        const char *name = (const char *)w_GetStringi(GL_EXTENSIONS, (GLuint)i);
        if (name && !strcmp(name, wanted)) return 1;
    }
    return 0;
}

// How the game's block textures are read. Told at first and whenever it changes.
void watch_texture(int unit)
{
    static char known[256];
    static int told, anisotropic = -1; // not on every Mac
    if (!setting[SET_CHECK] || state <= 0 || told > 40) return;
    if (anisotropic < 0) anisotropic = has("GL_EXT_texture_filter_anisotropic") || has("GL_ARB_texture_filter_anisotropic");
    GLint active, sampler = 0, value[5] = {0}, targets = 0;
    GLfloat bias = 0, most = 0, lod[2] = {0};
    static const GLenum names[] = {GL_TEXTURE_MIN_FILTER, GL_TEXTURE_MAG_FILTER, GL_TEXTURE_WRAP_S, GL_TEXTURE_BASE_LEVEL, GL_TEXTURE_MAX_LEVEL};
    static const GLenum span[] = {GL_TEXTURE_MIN_LOD, GL_TEXTURE_MAX_LOD};
    r_glGetIntegerv(GL_ACTIVE_TEXTURE, &active);
    r_glActiveTexture((GLenum)(GL_TEXTURE0 + unit));
    r_glGetIntegerv(GL_SAMPLER_BINDING, &sampler); // not by its number, which OpenGL 4.1 does not know
    for (int i = 0; i < 5; i++) w_GetTexParameteriv(GL_TEXTURE_2D_ARRAY, names[i], &value[i]);
    w_GetTexParameterfv(GL_TEXTURE_2D_ARRAY, GL_TEXTURE_LOD_BIAS, &bias);
    if (anisotropic) w_GetTexParameterfv(GL_TEXTURE_2D_ARRAY, 0x84FE, &most); // GL_TEXTURE_MAX_ANISOTROPY
    for (int i = 0; i < 2; i++) w_GetTexParameterfv(GL_TEXTURE_2D_ARRAY, span[i], &lod[i]);
    r_glActiveTexture((GLenum)active);
    if (sampler) {
        for (int i = 0; i < 3; i++) w_GetSamplerParameteriv((GLuint)sampler, names[i], &value[i]);
        w_GetSamplerParameterfv((GLuint)sampler, GL_TEXTURE_LOD_BIAS, &bias);
        if (anisotropic) w_GetSamplerParameterfv((GLuint)sampler, 0x84FE, &most);
        for (int i = 0; i < 2; i++) w_GetSamplerParameterfv((GLuint)sampler, span[i], &lod[i]);
    }
    r_glGetIntegerv(GL_SAMPLES, &targets);
    char text[256];
    snprintf(text, sizeof text, "block textures: filters %x and %x, wrap %x, levels %d to %d, detail %.0f to %.0f, bias %.2f, anisotropy %.0f, "
             "%s; terrain drawn with %d samples", (unsigned)value[0], (unsigned)value[1], (unsigned)value[2], value[3], value[4],
             (double)lod[0], (double)lod[1], (double)bias, (double)most, sampler ? "a sampler" : "no sampler", targets);
    if (!strcmp(text, known)) return;
    strcpy(known, text);
    told++;
    note(text, frame);
}

// ---- The window and the swap

static void look_at_window(void *window)
{
    typedef struct { uint32_t display, format; int w, h; float density, rate; } Mode;
    static uint64_t (*flags)(void *);
    static uint32_t (*display)(void *), (*properties)(void *);
    static const Mode *(*mode)(uint32_t), *(*exclusive)(void *);
    static bool (*property)(uint32_t, const char *, bool), (*interval)(int *);
    static int ready;
    static char known[512];
    if (!ready) {
        ready = 1;
        flags = (uint64_t (*)(void *))sdl_function("SDL_GetWindowFlags");
        display = (uint32_t (*)(void *))sdl_function("SDL_GetDisplayForWindow");
        properties = (uint32_t (*)(void *))sdl_function("SDL_GetWindowProperties");
        mode = (const Mode *(*)(uint32_t))sdl_function("SDL_GetCurrentDisplayMode");
        exclusive = (const Mode *(*)(void *))sdl_function("SDL_GetWindowFullscreenMode");
        property = (bool (*)(uint32_t, const char *, bool))sdl_function("SDL_GetBooleanProperty");
        interval = (bool (*)(int *))sdl_function("SDL_GL_GetSwapInterval");
    }
    uint32_t screen = display ? display(window) : 0;
    const Mode *now = mode && screen ? mode(screen) : NULL;
    int waits = -9;
    if (interval) interval(&waits);
    unsigned long long bits = flags ? (unsigned long long)flags(window) : 0;
    char text[512];
    int n = snprintf(text, sizeof text, "screen %u, %dx%d at %.1f Hz; window flags %llx, %s; swap interval %d; HDR %s", (unsigned)screen,
                     now ? now->w : 0, now ? now->h : 0, now ? (double)now->rate : 0, bits,
                     !(bits & 1) ? "in a window" : exclusive && exclusive(window) ? "full screen, exclusive" : "full screen, borderless", waits,
                     property && properties ? (property(properties(window), "SDL.window.HDR_enabled", false) ? "on" : "off") : "unknown");
#ifdef _WIN32
    // Programs that draw into the pictures of others.
    static const struct { const char *file, *name; } guest[] = {
        {"nvspcap64.dll", "NVIDIA overlay"}, {"RTSSHooks64.dll", "RivaTuner"}, {"GameOverlayRenderer64.dll", "Steam"},
        {"DiscordHook64.dll", "Discord"}, {"graphics-hook64.dll", "OBS"}, {"medal-hook64.dll", "Medal"}, {"EOSOVH-Win64-Shipping.dll", "Epic"},
        {"ow-graphics-hook64.dll", "Overwolf"}, {"ReShade64.dll", "ReShade"}, {"nvcamera64.dll", "NVIDIA filters"}};
    int screens = GetSystemMetrics(SM_CMONITORS);
    n += snprintf(text + n, sizeof text - (size_t)n, "; %d screens; overlays:", screens);
    for (unsigned i = 0; i < sizeof guest / sizeof *guest; i++)
        if (GetModuleHandleA(guest[i].file)) n += snprintf(text + n, sizeof text - (size_t)n, " %s,", guest[i].name);
#endif
    (void)n;
    if (strcmp(text, known)) log_line("check: %s", text);
    strcpy(known, text);
}

static void look_for_error(void)
{
    unsigned error = state > 0 ? w_GetError() : 0;
    char text[64];
    if (!error) return;
    snprintf(text, sizeof text, "OpenGL error %x, of the game or of the mod", error);
    wrong(text);
}

void watch_swapped(void *window, int ok, double began, double handed, double done, int scene, int terrain, int menu)
{
    static double last;
    static float usual = 16;
    if (!setting[SET_CHECK]) return;
    Fact *f = &fact[frame % KEPT];
    *f = (Fact){.frame = frame, .scene = scene, .terrain = terrain, .menu = menu, .ok = ok, .apart = last ? (done - last) * 1000 : 0,
                .own = (handed - began) * 1000, .swap = (done - handed) * 1000};
    last = done;
    if (f->apart > 50 && f->apart > usual * 3) {
        slow++;
        note("a long frame", frame);
    }
    usual += ((float)fmin(f->apart, 100) - usual) * 0.05f;
    if (!ok) {
        failed++;
        const char *(*why)(void) = (const char *(*)(void))sdl_function("SDL_GetError");
        char text[300];
        snprintf(text, sizeof text, "the swap failed: %.200s", why ? why() : "?");
        wrong(text);
    }
    double from = seconds();
    if (setting[SET_CHECK] > 1) look_for_error();
    spentNow += seconds() - from;
    spent += spentNow;
    spentMost = fmax(spentMost, spentNow);
    ownAll += f->own;
    swapAll += f->swap;
    swaps++;
    if (frame % 240 == 1) look_at_window(window);
}

void watch_report(void)
{
    if (!setting[SET_CHECK]) return;
    look_for_error(); // it stays until somebody asks
    GLint card[3] = {0}; // free now, times something had to leave the card, how much in all
    static int nvidia = -1;
    if (nvidia < 0) {
        const char *vendor = (const char *)r_glGetString(GL_VENDOR);
        nvidia = vendor && strstr(vendor, "NVIDIA");
    }
    if (nvidia) for (GLenum i = 0; i < 3; i++) r_glGetIntegerv(0x9049 + i, &card[i]); // GL_NVX_gpu_memory_info
    if (state > 0) w_GetError();
    log_line("check: %d pictures looked at, %d not; turned black %d times, black in part %d; %d long frames, %d swaps not done; "
             "terrain %.0f ms in all; graphics memory free %d MB, moved out %d times, %d MB",
             looked, missed, black, flashes, slow, failed, hz_spent() * 1000, card[0] >> 10, card[1], card[2] >> 10);
    if (swaps)
        log_line("check: for each frame the checks took %.2f ms, %.2f at most; the mod at the swap %.2f ms with them, the swap %.2f ms",
                 spent * 1000 / swaps, spentMost * 1000, ownAll / swaps, swapAll / swaps);
    spent = spentMost = ownAll = swapAll = 0;
    swaps = 0;
    looked = missed = black = flashes = slow = failed = 0;
}
