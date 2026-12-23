// See compare.h.
#include <stdlib.h>
#include <string.h>
#include "core/clock.h"
#include "core/log.h"
#include "horizons/compare.h"
#include "horizons/renderer.h"
#include "horizons/view.h"

enum { MAP = 2048, MAP_ROWS = 16 }; // cells; rows of cells sent at once
enum { SHOWN, NEXT };

static struct {
    GLuint program, shot, shotFbo; // shot: the game's frame
    int width, height;
    int asked, failed; // asked: frame of the last one
} compare;

// A map of the cache for the compare view: height and color of cells of 4 blocks. Drawing all of
// it takes far longer than a frame, so each frame does a little, and the last whole one is shown.
static struct {
    uint32_t *cells;
    uint8_t *fine; // level each cell comes from
    struct {
        int level, x, y, z;
    } *node;
    int nodes, capacity, at, band, x, z, busy, steps, told;
    GLuint buffer[2];
    int last, done, gone, shownX, shownZ; // frame of the last whole one, how many; of another world; origin
    uint8_t used[MAP / MAP_ROWS], sent[2][MAP / MAP_ROWS]; // bands of rows with something in them: here, in each buffer
    double longest;
} map;

static double map_clock(void) { return seconds() * 1000; }

static void map_begin(void)
{
    if (!map.cells) {
        map.cells = calloc(MAP * MAP, 4);
        map.fine = malloc(MAP * MAP);
        if (!map.cells || !map.fine) {
            free(map.cells);
            free(map.fine);
            map.cells = NULL;
            map.fine = NULL;
            return;
        }
        memset(map.fine, 255, MAP * MAP);
    }
    map.nodes = map.at = map.band = map.steps = 0;
    map.longest = 0;
    map.x = view.x + WINDOW * 16 - MAP * 2; // the camera in the middle
    map.z = view.z + WINDOW * 16 - MAP * 2;
    for (int level = HW_TOP; level >= 2; level--)
        for (HwNode *n = hw_nodes(level); n; n = n->next) {
            // Finer nodes will cover it all.
            int covered = level > 2 && n->childMask;
            for (int i = 0; i < 8; i++)
                covered &= !(n->childMask >> i & 1) || n->child[i];
            if (covered)
                continue;
            if (map.nodes == map.capacity) {
                int capacity = map.capacity ? map.capacity * 2 : 4096;
                void *more = realloc(map.node, (size_t)capacity * sizeof *map.node);
                if (!more)
                    return;
                map.node = more;
                map.capacity = capacity;
            }
            map.node[map.nodes].level = level;
            map.node[map.nodes].x = n->x;
            map.node[map.nodes].y = n->y;
            map.node[map.nodes++].z = n->z;
        }
    map.busy = 1;
}

static void map_node(const HwNode *n)
{
    int level = n->level, size = 1 << (level - 2), at = n->data.count[0] + n->data.count[1] + n->data.count[2];
    for (int i = at; i < n->data.total; i++) {
        const HvSurfel *s = &n->data.surfels[i];
        int kind = hv_kind(s);
        if (kind != HV_YP && kind < HV_LEAF)
            continue;
        int x = (n->x * 32 + hv_x(s)) * size - map.x / 4, z = (n->z * 32 + hv_z(s)) * size - map.z / 4;
        int y = ((n->y * 32 + hv_y(s) + 1) << level) + 1024;
        uint32_t v = (uint32_t)(y < 1 ? 1 : y > 4095 ? 4095 : y) << 16 | (s->color & 255) >> 3 << 10 |
                     (s->color >> 8 & 255) >> 3 << 5 | (s->color >> 16 & 255) >> 3;
        for (int b = z < 0 ? 0 : z; b < z + size && b < MAP; b++) {
            map.used[b / MAP_ROWS] = 1;
            for (int a = x < 0 ? 0 : x; a < x + size && a < MAP; a++) {
                int c = b * MAP + a;
                if (map.fine[c] != level || v >> 16 > map.cells[c] >> 16) {
                    map.cells[c] = v;
                    map.fine[c] = (uint8_t)level;
                }
            }
        }
    }
}

// Works on the map for about that many milliseconds. 1 once every node is in it.
static int map_nodes(double end)
{
    if (map.at < map.nodes && hw_try_lock()) {
        do {
            const HwNode *n = hw_find(map.node[map.at].level, map.node[map.at].x, map.node[map.at].y, map.node[map.at].z);
            if (n)
                map_node(n);
        } while (++map.at < map.nodes && map_clock() < end);
        hw_unlock();
    }
    return map.at == map.nodes;
}

// Empties the bands with something in them.
static void map_clear(int band)
{
    if (map.used[band]) {
        memset(map.cells + band * MAP_ROWS * MAP, 0, MAP_ROWS * MAP * 4);
        memset(map.fine + band * MAP_ROWS * MAP, 255, MAP_ROWS * MAP);
    }
    map.used[band] = 0;
}

static void map_step(int frame)
{
    enum { BANDS = MAP / MAP_ROWS };
    double end = map_clock() + 1.5;
    if (!map.busy) {
        if (frame - map.last >= 30 && hw_try_lock()) {
            map_begin();
            hw_unlock();
        }
        return;
    }
    if (!map_nodes(end))
        return;
    for (; map.band < BANDS && map_clock() < end; map.band++) {
        if (map.used[map.band] || map.sent[1][map.band])
            gl.NamedBufferSubData(map.buffer[NEXT], map.band * MAP_ROWS * MAP * 4, MAP_ROWS * MAP * 4,
                                 map.cells + map.band * MAP_ROWS * MAP);
        map.sent[1][map.band] = map.used[map.band];
        map_clear(map.band);
    }
    if (map.band < BANDS)
        return;
    GLuint shown = map.buffer[NEXT];
    map.buffer[NEXT] = map.buffer[SHOWN];
    map.buffer[SHOWN] = shown;
    uint8_t sent[BANDS];
    memcpy(sent, map.sent[0], sizeof sent);
    memcpy(map.sent[0], map.sent[1], sizeof sent);
    memcpy(map.sent[1], sent, sizeof sent);
    map.shownX = map.x;
    map.shownZ = map.z;
    map.last = frame;
    map.busy = 0;
    map.done++;
}

static void draw_map(int frame)
{
    const uint32_t none = 0;
    if (!map.buffer[SHOWN])
        for (int i = 0; i < 2; i++) {
            gl.CreateBuffers(1, &map.buffer[i]);
            gl.NamedBufferStorage(map.buffer[i], MAP * MAP * 4, NULL, GL_DYNAMIC_STORAGE_BIT);
            map.gone = 1;
        }
    if (map.gone) { // of another world
        for (int i = 0; i < 2; i++)
            gl.ClearNamedBufferData(map.buffer[i], GL_R32UI, GL_RED_INTEGER, GL_UNSIGNED_INT, &none);
        memset(map.sent, 0, sizeof map.sent);
        for (int i = 0; map.cells && i < MAP / MAP_ROWS; i++)
            map_clear(i);
        map.busy = map.told = map.gone = 0;
        map.last = frame - 30;
    }
    int maps = map.done;
    double from = map_clock();
    map_step(frame);
    double took = map_clock() - from;
    map.steps++;
    map.longest = took > map.longest ? took : map.longest;
    if (map.done != maps && !map.told++)
        hz.log("horizons: map of %d nodes drawn in %d frames, %.1f ms at most in one", map.nodes, map.steps, map.longest);
}

int compare_active(int frame) { return compare.asked && frame - compare.asked <= 2; }
void compare_forget(void) { map.gone = 1; }

// Covers the target, normally the window, with the game's picture, the same view drawn from the Horizons cache alone
// and a map of the cache. Called after everything else of the frame.
int hz_compare(unsigned target, int frame, const float *scene, int w, int h, int nearRadius, int farRadius)
{
    if (hz.available != 1 || compare.failed || !scene || w <= 0 || h <= 0)
        return 0;
    if (!compare.program) {
        compare.program = gpu_program("horizons/compare.vert", "horizons/compare.frag");
        if (!compare.program) {
            compare.failed = 1; // only this view: the terrain itself does without it
            return 0;
        }
        gl.CreateFramebuffers(1, &compare.shotFbo);
    }
    if (compare.width != w || compare.height != h) {
        gl.DeleteTextures(1, &compare.shot);
        gl.CreateTextures(GL_TEXTURE_2D, 1, &compare.shot);
        gl.TextureStorage2D(compare.shot, 1, GL_RGBA8, w, h);
        gl.NamedFramebufferTexture(compare.shotFbo, GL_COLOR_ATTACHMENT0, compare.shot, 0);
        compare.width = w;
        compare.height = h;
    }
    GLint viewport[4], textures[2], samplers[2];
    State state;
    gpu_save(&state);
    gl.GetIntegerv(GL_VIEWPORT, viewport);
    for (int i = 0; i < 2; i++) {
        gl.GetIntegeri_v(GL_TEXTURE_BINDING_2D, i, &textures[i]);
        gl.GetIntegeri_v(GL_SAMPLER_BINDING, i, &samplers[i]);
    }
    draw_map(frame);
    compare.asked = frame;
    int known = hz.started && hz.width && frame - hz.rendered <= 1;
    gl.Disablei(GL_SCISSOR_TEST, 0);
    gl.BlitNamedFramebuffer(target, compare.shotFbo, 0, 0, w, h, 0, 0, w, h, GL_COLOR_BUFFER_BIT, GL_NEAREST);
    if (known) {
        gl.Viewport(0, 0, hz.width, hz.height);
        renderer_draw(scene, -1);
    }
    gl.BindFramebuffer(GL_DRAW_FRAMEBUFFER, target);
    gl.Viewport(0, 0, w, h);
    gl.Disablei(GL_SCISSOR_TEST, 0);
    gl.Disablei(GL_BLEND, 0);
    gl.Disable(GL_CULL_FACE);
    gl.Disable(GL_DEPTH_TEST);
    gl.ColorMaski(0, 1, 1, 1, 1);
    gl.UseProgram(compare.program);
    gl.Uniform2i(0, w, h);
    gl.Uniform4i(1, known, nearRadius, farRadius, hw_busy());
    gl.Uniform3f(2, scene[132] - (float)map.shownX, scene[133], scene[134] - (float)map.shownZ);
    gl.BindBufferBase(GL_SHADER_STORAGE_BUFFER, 1, map.buffer[SHOWN]);
    gl.Uniform2f(3, scene[136], scene[138]);
    gl.BindTextureUnit(0, compare.shot);
    gl.BindTextureUnit(1, known ? hz.color : compare.shot);
    gl.BindSampler(0, 0);
    gl.BindSampler(1, 0);
    gl.BindVertexArray(hz.vao);
    gl.DrawArrays(GL_TRIANGLES, 0, 3);
    for (int i = 0; i < 2; i++) {
        gl.BindTextureUnit(i, textures[i]);
        gl.BindSampler(i, samplers[i]);
    }
    gl.Viewport(viewport[0], viewport[1], viewport[2], viewport[3]);
    gpu_restore(&state);
    return 1;
}
