// See lights.h.
#include <math.h>
#include <string.h>
#include "core/clock.h"
#include "core/files.h"
#include "core/settings.h"
#include "gl/gl41.h"
#include "hook/frame.h"
#include "hook/lamps.h"
#include "hook/lights.h"

// Its own functions, so that the mod works where one of them is missing.
#define LIGHTS_USED(X)                                                                                              \
    X(GetTexLevelParameteriv, PFNGLGETTEXLEVELPARAMETERIVPROC) X(GetBufferParameteriv, PFNGLGETBUFFERPARAMETERIVPROC) \
    X(CopyBufferSubData, PFNGLCOPYBUFFERSUBDATAPROC) X(FenceSync, PFNGLFENCESYNCPROC)                               \
    X(ClientWaitSync, PFNGLCLIENTWAITSYNCPROC) X(DeleteSync, PFNGLDELETESYNCPROC) X(GenBuffers, PFNGLGENBUFFERSPROC)
#define DEFINE(name, type) static type l_##name;
LIGHTS_USED(DEFINE)
#undef DEFINE

enum { ROOM = 1 << 18, EVERY = 30, MOST = 256 }; // bytes of the list that are read; frames between two; lights
typedef struct {
    float at[3], reach, color[3], unused; // as in the game's shaders, seen from the camera
} Light;

static int state; // 0 not tried, 1 works, -1 not
static int parts; // whether a texture may show a part of a buffer, from OpenGL 4.3 on
static GLuint copied;
static GLsync fence;
static int copiedAt, bytes, placed; // frame of the copy, its size, and whether its camera is known
static float inverse[12], eye[3], way[3];

static int setup(void)
{
    if (state) return state > 0;
    state = -1;
#define LOAD(name, type) if (!(l_##name = (type)gl_function("gl" #name))) { log_line("lights of objects: OpenGL has no gl" #name); return 0; }
    LIGHTS_USED(LOAD)
#undef LOAD
    parts = gl_function("glTexBufferRange") && !gl41_needed(gl_function);
    l_GenBuffers(1, &copied);
    GLint bound;
    r_glGetIntegerv(GL_COPY_WRITE_BUFFER_BINDING, &bound);
    r_glBindBuffer(GL_COPY_WRITE_BUFFER, copied);
    r_glBufferData(GL_COPY_WRITE_BUFFER, ROOM, NULL, GL_STREAM_READ);
    r_glBindBuffer(GL_COPY_WRITE_BUFFER, (GLuint)bound);
    state = 1;
    return 1;
}

// The game either lists the lights themselves for each part of the picture, in a texture, or numbers of
// those in a block. Returns the buffer they are in, from `start` on.
static GLuint find_list(const Program *p, GLint *start)
{
    static int told;
    GLint found = 0;
    if (p->lightBlock >= 0) {
        GLint binding = 0;
        r_glGetActiveUniformBlockiv(programs_current_id(), (GLuint)p->lightBlock, GL_UNIFORM_BLOCK_BINDING, &binding);
        r_glGetIntegeri_v(GL_UNIFORM_BUFFER_BINDING, (GLuint)binding, &found);
        r_glGetIntegeri_v(GL_UNIFORM_BUFFER_START, (GLuint)binding, start);
        if (!told++) log_line("lights of objects: in a block, %s", found ? "read" : "which is empty");
        return (GLuint)found;
    }
    GLint active, format = 0;
    r_glGetIntegerv(GL_ACTIVE_TEXTURE, &active);
    r_glActiveTexture((GLenum)(GL_TEXTURE0 + p->lightUnit));
    l_GetTexLevelParameteriv(GL_TEXTURE_BUFFER, 0, GL_TEXTURE_INTERNAL_FORMAT, &format);
    l_GetTexLevelParameteriv(GL_TEXTURE_BUFFER, 0, GL_TEXTURE_BUFFER_DATA_STORE_BINDING, &found);
    if (parts) l_GetTexLevelParameteriv(GL_TEXTURE_BUFFER, 0, GL_TEXTURE_BUFFER_OFFSET, start);
    r_glActiveTexture((GLenum)active);
    if (!told++) log_line("lights of objects: format %x, %s", (unsigned)format, found && format == GL_RGBA32F ? "read" : "left out");
    return format == GL_RGBA32F ? (GLuint)found : 0;
}

void lights_drawn(const Program *p)
{
    if (!setting[SET_LIGHTS] || !setting[SET_TERRAIN] || fence || frame - copiedAt < EVERY || !setup()) return;
    copiedAt = frame;
    GLint from, to, size = 0, start = 0;
    GLuint list = find_list(p, &start);
    if (!list) return;
    r_glGetIntegerv(GL_COPY_READ_BUFFER_BINDING, &from);
    r_glGetIntegerv(GL_COPY_WRITE_BUFFER_BINDING, &to);
    r_glBindBuffer(GL_COPY_READ_BUFFER, list);
    r_glBindBuffer(GL_COPY_WRITE_BUFFER, copied);
    l_GetBufferParameteriv(GL_COPY_READ_BUFFER, GL_BUFFER_SIZE, &size);
    size -= start;
    bytes = size < ROOM ? size - size % (int)sizeof(Light) : ROOM;
    if (bytes > 0) {
        l_CopyBufferSubData(GL_COPY_READ_BUFFER, GL_COPY_WRITE_BUFFER, start, 0, bytes);
        fence = l_FenceSync(GL_SYNC_GPU_COMMANDS_COMPLETE, 0);
        placed = 0;
    }
    r_glBindBuffer(GL_COPY_READ_BUFFER, (GLuint)from);
    r_glBindBuffer(GL_COPY_WRITE_BUFFER, (GLuint)to);
}

static int is_light(const Light *l)
{
    float most = fmaxf(l->color[0], fmaxf(l->color[1], l->color[2]));
    return l->reach > 0 && l->reach < 512 && most > 0.05f && most < 32 && fminf(l->color[0], fminf(l->color[1], l->color[2])) >= 0 &&
           fabsf(l->at[0]) + fabsf(l->at[1]) + fabsf(l->at[2]) < 2048; // false for what is no number, too
}

// The same light is listed for each part of the picture it reaches. Returns how many there are.
static int each_once(const Light *list, int count, HzLamp *out)
{
    static uint16_t place[1024]; // by a hash of the position: 1 more than its number in `once`
    static Light once[MOST];
    int found = 0;
    memset(place, 0, sizeof place);
    for (int i = 0; i < count && found < MOST; i++) {
        uint32_t bits[3];
        if (!is_light(&list[i])) continue;
        memcpy(bits, list[i].at, sizeof bits);
        unsigned h = (bits[0] * 73856093u ^ bits[1] * 19349663u ^ bits[2] * 83492791u) >> 22;
        while (place[h] && memcmp(once[place[h] - 1].at, bits, sizeof bits)) h = (h + 1) & 1023;
        if (place[h]) continue;
        once[found] = list[i];
        place[h] = (uint16_t)++found;
    }
    for (int i = 0; i < found; i++)
        for (int c = 0; c < 3; c++) {
            const float *at = once[i].at;
            out[i].at[c] = eye[c] + inverse[c] * at[0] + inverse[4 + c] * at[1] + inverse[8 + c] * at[2];
            out[i].light[c] = once[i].color[c];
        }
    return found;
}

static void read_list(void)
{
    GLint bound;
    static Light list[ROOM / sizeof(Light)];
    r_glGetIntegerv(GL_COPY_READ_BUFFER_BINDING, &bound);
    r_glBindBuffer(GL_COPY_READ_BUFFER, copied);
    const void *mapped = r_glMapBufferRange(GL_COPY_READ_BUFFER, 0, bytes, GL_MAP_READ_BIT);
    if (mapped) memcpy(list, mapped, (size_t)bytes);
    if (mapped) r_glUnmapBuffer(GL_COPY_READ_BUFFER);
    r_glBindBuffer(GL_COPY_READ_BUFFER, (GLuint)bound);
    if (!mapped) return;
    static HzLamp seen[MOST], steady[LAMPS];
    static int most, kept, told;
    int count = each_once(list, bytes / (int)sizeof(Light), seen);
    if (!count && !told++)
        log_line("lights of objects: none in %d bytes, which begin with %g %g %g %g, %g %g %g %g", bytes, (double)list->at[0], (double)list->at[1],
                 (double)list->at[2], (double)list->reach, (double)list->color[0], (double)list->color[1], (double)list->color[2], (double)list->unused);
    lamps_see(seen, count, eye, way, seconds());
    int still = lamps_steady(steady);
    if (count > most || still > kept) log_line("lights of objects: %d in the picture, %d stand still", count, still);
    most = count > most ? count : most;
    kept = still > kept ? still : kept;
    hz_lamps(steady, still);
}

void lights_scene(const float *scene)
{
    static unsigned visit;
    if (visit != hz_visit()) {
        visit = hz_visit();
        lamps_forget();
        placed = 0;
    }
    if (!fence) return;
    if (copiedAt == frame) {
        memcpy(inverse, scene + 80, sizeof inverse);
        memcpy(eye, scene + 132, sizeof eye);
        memcpy(way, scene + 136, sizeof way);
        placed = 1;
        return;
    }
    GLenum done = l_ClientWaitSync(fence, 0, 0);
    if (done == GL_TIMEOUT_EXPIRED) return;
    l_DeleteSync(fence);
    fence = NULL;
    if (placed && done != GL_WAIT_FAILED) read_list();
}
