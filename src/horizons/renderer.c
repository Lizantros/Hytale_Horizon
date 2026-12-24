// See renderer.h.
#include <math.h>
#include <string.h>
#include "core/clock.h"
#include "core/log.h"
#include "horizons/compare.h"
#include "horizons/cull.h"
#include "horizons/native.h"
#include "horizons/pool.h"
#include "horizons/reach.h"
#include "horizons/recorder.h"
#include "horizons/renderer.h"
#include "horizons/shade.h"
#include "horizons/timer.h"
#include "horizons/view.h"
#include "horizons/visit.h"

static struct {
    GLuint terrain, cover; // programs
    GLuint nodes, fbo, depth;
    GLuint open; // query: whether the scene leaves any place to distant terrain
    HzLooks looks;
    int failedWidth, failedHeight; // the driver has no picture of this size
    float waterTint[3];
} renderer = {.looks = {.detail = 100}, .waterTint = {0.1f, 0.5f, 0.8f}};

int renderer_setup(void)
{
    renderer.terrain = gpu_program("horizons/voxel.vert", "horizons/voxel.frag");
    renderer.cover = gpu_program("horizons/compare.vert", "horizons/cover.frag");
    if (!renderer.terrain || !renderer.cover)
        return 0;
    gl.CreateBuffers(BUFFERS, hz.buffer);
    const int mask = 2 * MASK * MASK * MASK_HIGH / 8; // of the ground, then of the water
    int sizes[BUFFERS] = {POOL * (int)sizeof(HvSurfel), mask, mask, MAX_DRAWS * 16, MAX_COMMANDS * 20, COMMAND_QUADS * 12};
    static uint16_t corners[COMMAND_QUADS][6]; // two triangles out of the four corners of each surfel
    for (int i = 0; i < COMMAND_QUADS; i++)
        for (int k = 0; k < 6; k++)
            corners[i][k] = (uint16_t)(i * 4 + (k < 3 ? k : k == 3 ? 0 : k - 2));
    int pool = POOL;
    if (hz.plain) {
        GLint most = 0;
        gl.GetIntegerv(GL_MAX_TEXTURE_BUFFER_SIZE, &most);
        if (most < 1 << 20) {
            hz.log(PROBLEM "horizons: this driver reads only %d cells of a buffer", most);
            return 0;
        }
        pool = most < POOL ? most / GRAIN * GRAIN : POOL;
        sizes[SURFELS] = pool * (int)sizeof(HvSurfel);
        hz.log("horizons: room for %d of %d surfels", pool, POOL);
    }
    for (int i = 0; i < BUFFERS; i++) {
        static const uint32_t nothing[2 * MASK * MASK * MASK_HIGH / 32];
        const void *start = i == NONE ? (const void *)nothing : i == CORNERS ? corners : NULL;
        gl.NamedBufferStorage(hz.buffer[i], sizes[i], start, GL_DYNAMIC_STORAGE_BIT);
        GLint allocated = 0;
        gl.GetNamedBufferParameteriv(hz.buffer[i], GL_BUFFER_SIZE, &allocated);
        if (allocated != sizes[i]) {
            hz.log(PROBLEM "horizons: allocation failed");
            return 0;
        }
    }
    pool_setup(pool);
    gl.CreateVertexArrays(1, &hz.vao);
    gl.CreateVertexArrays(1, &renderer.nodes);
    gl.VertexArrayElementBuffer(renderer.nodes, hz.buffer[CORNERS]);
    gl.GenQueries(1, &renderer.open);
    gl.VertexArrayVertexBuffer(renderer.nodes, 0, hz.buffer[NODES], 0, 16);
    gl.EnableVertexArrayAttrib(renderer.nodes, 0);
    gl.VertexArrayAttribIFormat(renderer.nodes, 0, 4, GL_INT, 0);
    gl.VertexArrayAttribBinding(renderer.nodes, 0, 0);
    gl.VertexArrayBindingDivisor(renderer.nodes, 0, 1);
    gl.CreateFramebuffers(1, &renderer.fbo);
    return 1;
}

static int resize(int w, int h)
{
    if (hz.width == w && hz.height == h)
        return 1;
    if (renderer.failedWidth == w && renderer.failedHeight == h)
        return 0;
    hz.width = hz.height = 0;
    gl.DeleteTextures(1, &hz.color);
    gl.DeleteTextures(1, &renderer.depth);
    gl.CreateTextures(GL_TEXTURE_2D, 1, &hz.color);
    gl.CreateTextures(GL_TEXTURE_2D, 1, &renderer.depth);
    gl.TextureStorage2D(hz.color, 1, GL_RGBA32F, w, h);
    gl.TextureStorage2D(renderer.depth, 1, GL_DEPTH_COMPONENT32F, w, h);
    gl.NamedFramebufferTexture(renderer.fbo, GL_COLOR_ATTACHMENT0, hz.color, 0);
    gl.NamedFramebufferTexture(renderer.fbo, GL_DEPTH_ATTACHMENT, renderer.depth, 0);
    GLenum status = gl.CheckNamedFramebufferStatus(renderer.fbo, GL_DRAW_FRAMEBUFFER);
    if (status != GL_FRAMEBUFFER_COMPLETE) {
        hz.log(PROBLEM "horizons: no picture of %dx%d (%x), distant terrain is not drawn", w, h, status);
        renderer.failedWidth = w;
        renderer.failedHeight = h;
        return 0;
    }
    renderer.failedWidth = renderer.failedHeight = 0;
    hz.width = w;
    hz.height = h;
    return 1;
}

// The commands from `first` on.
static void draw_nodes(const float *scene, int depthUnit, int first, int count)
{
    gl.BindBufferBase(GL_SHADER_STORAGE_BUFFER, 1, hz.buffer[SURFELS]);
    gl.BindBufferBase(GL_SHADER_STORAGE_BUFFER, 2, hz.buffer[depthUnit < 0 ? NONE : NATIVE]);
    gl.UseProgram(renderer.terrain);
    gl.UniformMatrix4fv(0, 1, GL_FALSE, scene + 64);
    gl.Uniform3f(4, scene[132] - (float)view.x, scene[133], scene[134] - (float)view.z);
    gl.Uniform2i(5, view.x / 32, view.z / 32);
    gl.Uniform1fv(8, HZ_SECTORS, native_edge());
    gl.Uniform1f(6, FADE);
    gl.Uniform3f(7, renderer.waterTint[0], renderer.waterTint[1], renderer.waterTint[2]);
    gl.BindVertexArray(renderer.nodes);
    if (hz.plain) {
        gl41_draw(view.command + first, view.node, count);
        return;
    }
    gl.BindBuffer(GL_DRAW_INDIRECT_BUFFER, hz.buffer[COMMANDS]);
    gl.MultiDrawElementsIndirect(GL_TRIANGLES, GL_UNSIGNED_SHORT, (const void *)(first * sizeof *view.command), count, 0);
}

void renderer_draw(const float *scene, int depthUnit)
{
    gl.BindFramebuffer(GL_DRAW_FRAMEBUFFER, renderer.fbo);
    gl.Disablei(GL_SCISSOR_TEST, 0);
    gl.Disablei(GL_BLEND, 0);
    gl.Disable(GL_CULL_FACE);
    gl.Enable(GL_DEPTH_TEST);
    gl.DepthMask(GL_TRUE);
    gl.ColorMaski(0, 1, 1, 1, 1);
    const float zero[4] = {0}, one = 1, none = 0;
    gl.ClearBufferfv(GL_COLOR, 0, zero);
    gl.ClearBufferfv(GL_DEPTH, 0, depthUnit < 0 ? &one : &none);
    if (!view.commands)
        return;
    GLint counting = 1;
    if (depthUnit >= 0) {
        // Nothing is drawn where the scene covers the sky. In a cave or a house that is everywhere, and
        // the graphics card leaves out all of it.
        gl.GetQueryiv(GL_ANY_SAMPLES_PASSED, GL_CURRENT_QUERY, &counting); // by the game
        if (!counting)
            gl.BeginQuery(GL_ANY_SAMPLES_PASSED, renderer.open);
        gl.DepthFunc(GL_ALWAYS);
        gl.ColorMaski(0, 0, 0, 0, 0);
        gl.UseProgram(renderer.cover);
        gl.Uniform1i(0, depthUnit);
        gl.UniformMatrix4fv(1, 1, GL_FALSE, scene + 96);
        gl.Uniform3f(5, scene[136], scene[137], scene[138]);
        gl.Uniform2f(6, scene[145], FADE);
        gl.Uniform1fv(8, HZ_SECTORS, native_edge());
        gl.BindVertexArray(hz.vao);
        gl.DrawArrays(GL_TRIANGLES, 0, 3);
        if (!counting)
            gl.EndQuery(GL_ANY_SAMPLES_PASSED);
        gl.ColorMaski(0, 1, 1, 1, 1);
    }
    gl.DepthFunc(GL_LESS);
    if (!counting)
        gl.BeginConditionalRender(renderer.open, GL_QUERY_WAIT);
    if (depthUnit >= 0 && cull_begins()) {
        if (view.near)
            draw_nodes(scene, depthUnit, 0, view.near);
        cull_test(scene);
        draw_nodes(scene, depthUnit, view.near, view.commands - view.near);
        hz.health.culled++;
    } else {
        cull_restore();
        draw_nodes(scene, depthUnit, 0, view.commands);
    }
    if (!counting)
        gl.EndConditionalRender();
}

void hz_looks(const HzLooks *looks) { renderer.looks = *looks; }
void hz_water(const float tint[3]) { memcpy(renderer.waterTint, tint, sizeof renderer.waterTint); }

static double spentInAll;
double hz_spent(void) { return spentInAll; }

static void note_health(double spent)
{
    spentInAll += spent;
    HzHealth *h = &hz.health;
    h->pictures++;
    h->spent += spent;
    h->spentMost = fmax(h->spentMost, spent);
    h->kept += view.kept > 0;
    h->keptMost = view.kept > h->keptMost ? view.kept : h->keptMost;
    h->known = reach_known();
}

unsigned hz_render(int frame, const float *scene, int depthUnit, int nearRadius, int farRadius)
{
    if (!hz.mode || hz.away || hz.available != 1 || !scene || depthUnit < 0 || depthUnit >= 32)
        return 0;
    if (hz.closing)
        visit_continue();
    if (!hz.closing && !hz.started)
        visit_start();
    if (hz.closing)
        return 0;
    visit_recognise();
    GLint vp[4], texture = 0, tw = 0, th = 0;
    gl.GetIntegerv(GL_VIEWPORT, vp);
    int w = vp[2], h = vp[3];
    if (vp[0] || vp[1] || w <= 0 || h <= 0 || w > 8192 || h > 8192)
        return 0;
    gl.GetIntegeri_v(GL_TEXTURE_BINDING_2D, depthUnit, &texture);
    if (!texture)
        return 0;
    gl.GetTextureLevelParameteriv(texture, 0, GL_TEXTURE_WIDTH, &tw);
    gl.GetTextureLevelParameteriv(texture, 0, GL_TEXTURE_HEIGHT, &th);
    if (tw != w || th != h) {
        hz.log(PROBLEM "horizons: the depth of the game is %dx%d for a picture of %dx%d, distant terrain is not drawn", tw, th, w, h);
        return 0;
    }
    if (!resize(w, h))
        return 0;
    if (hz.rendered == frame)
        return hz.color;
    hz.rendered = frame;
    if (hz.frame != frame) { // the game has drawn no terrain at all
        recorder_idle(frame);
    }
    double from = seconds();
    State state;
    gpu_save(&state);
    native_update_edge((float)nearRadius);
    view_choose(scene, h, nearRadius, farRadius, &renderer.looks, compare_active(frame));
    hw_focus(scene[132], scene[134], nearRadius, farRadius, view.base);
    shade_update(scene, renderer.looks.shadows);
    timer_begin();
    renderer_draw(scene, depthUnit);
    timer_end();
    gpu_restore(&state);
    note_health(hz.spent + seconds() - from);
    hz.spent = 0;
    return hz.color;
}
