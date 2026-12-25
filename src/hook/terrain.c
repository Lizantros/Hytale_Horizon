// See terrain.h.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "core/clock.h"
#include "core/files.h"
#include "core/settings.h"
#include "hook/camera.h"
#include "hook/frame.h"
#include "hook/generator.h"
#include "hook/lights.h"
#include "hook/settings_page.h"
#include "hook/shaders.h"
#include "hook/terrain.h"
#include "hook/watch.h"
#include "horizons/horizons.h"
#include "horizons/voxels.h"
#include "menu/menu.h"

enum { NATIVE_RADIUS = 384 }; // of the game's terrain, where its fog does not tell

static unsigned horizonImage;
static int hidden; // distant terrain, for a look at the game alone
static int detail = 100; // see terrain_detail
static int litFrame, followed, nearRadius, diving, dropped;
static char worldName[160];

// Which world this is, before anything of the frame is recorded or drawn.
static void follow_world(void)
{
    if (followed == frame) return;
    followed = frame;
    hidden = menu_hides(); // for the whole frame
    static int ready;
    if (!ready && setting[SET_TERRAIN]) { // without it nothing is taken from the graphics card
        char directory[4200];
        snprintf(directory, sizeof directory, "%s/files", mod_directory());
        hz_setup(gl_function, read_file, log_line, directory);
        ready = 1;
    }
    const HpPlace *place = hp_poll();
    if (strcmp(worldName, place->ready ? place->name : "")) snprintf(worldName, sizeof worldName, "%s", place->ready ? place->name : "");
    hz_select(setting[SET_TERRAIN]);
    hz_looks(&(HzLooks){.detail = detail, .smooth = setting[SET_SMOOTH], .shadows = setting[SET_SHADOWS]});
    hz_place(place);
    hz_ahead(setting[SET_AHEAD]);
}

static void lighting(Program *p)
{
    if (litFrame == frame || !camera_read(p, 1)) return;
    const float *scene = camera_scene();
    GLint viewport[4];
    r_glGetIntegerv(GL_VIEWPORT, viewport);
    if (viewport[2] < 320 || viewport[3] < 200) return; // a picture in the interface
    litFrame = frame;
    lights_scene(scene);
    // The fog ends where the game's own terrain does. Not under water, which has a fog of its own: the terrain ends
    // where it did before, and all of the fog stays, as it also hides what is not there.
    diving = scene[135] == 1;
    float end = scene[205];
    if (!diving || !nearRadius) nearRadius = !diving && end >= 32 && end <= 2048 ? (int)end : NATIVE_RADIUS;
    static char fogWorld[sizeof worldName];
    if (frame % 512 == 0 && strcmp(fogWorld, worldName)) {
        strcpy(fogWorld, worldName);
        log_line("fog of the game: from %.0f to %.0f, depth %.0f ^ %.1f, eye at %.0f", scene[204], scene[205], scene[206], scene[207],
                 scene[133]);
    }
    static int toldRadius;
    if (frame % 512 == 0 && abs(nearRadius - toldRadius) >= 24) { // the setting of the game, which costs it the most
        if (toldRadius) log_line("the game now draws its terrain up to %d blocks away, before that %d", nearRadius, toldRadius);
        toldRadius = nearRadius;
    }
    horizonImage = setting[SET_TERRAIN] ? hz_render(frame, scene, p->depthUnit, nearRadius, setting[SET_DISTANCE]) : 0;
    static int had;
    dropped += had && !horizonImage && setting[SET_TERRAIN];
    had = horizonImage != 0;
    if (hidden) horizonImage = 0; // drawn all the same, so that it is back at once
    if (!menu_compares()) generator_scene(viewport[2], viewport[3], p->depthUnit, horizonImage);
}

static void before_draw(GLsizei count, GLenum type, const void *indices, int elements)
{
    Program *p = programs_current();
    if (!p) return;
    if (p->kind == SHADER_INTERFACE) {
        settings_page_draw(count, type, indices);
        if (litFrame == frame) generator_before_interface();
        return;
    }
    if (p->kind == SHADER_LIGHTS) {
        lights_drawn(p);
        return;
    }
    if (p->mesh >= 0 || p->kind == SHADER_LIGHTING) {
        follow_world();
        generator_render_begins();
    }
    if (p->mesh >= 0 && elements && type == GL_UNSIGNED_INT && p->moved && setting[SET_TERRAIN] && camera_read(p, 0)) {
        GLint atlas = 0;
        static int atlasFrame;
        if (atlasFrame != frame && p->textureUnit >= 0) {
            r_glGetIntegeri_v(GL_TEXTURE_BINDING_2D_ARRAY, (GLuint)p->textureUnit, &atlas);
            if (atlas) {
                atlasFrame = frame;
                if (frame == 30 || frame % 600 == 0) watch_texture(p->textureUnit);
            }
        }
        if (atlas || atlasFrame == frame)
            hz_mesh(frame, p->mesh, camera_scene(), p->matrix, (GLuint)atlas, count, (size_t)indices);
    }
    static int tintFrame;
    if (p->tint >= 0 && tintFrame != frame) {
        float tint[3] = {0};
        tintFrame = frame;
        r_glGetUniformfv(programs_current_id(), p->tint, tint);
        if (tint[0] + tint[1] + tint[2] > 0) hz_water(tint);
    }
    if (p->kind == SHADER_LIGHTING) lighting(p);
    if (p->fogAt >= 0 && p->fogFrame != frame) {
        HzFog fog = hz_fog();
        p->fogFrame = frame;
        r_glProgramUniform2f(programs_current_id(), p->fogAt, setting[SET_TERRAIN] && !hidden && !diving ? fog.end : 0, (float)fog.side);
        static int bound; // nothing else uses this unit
        if (fog.texture && bound != frame) {
            GLint unit;
            r_glGetIntegerv(GL_ACTIVE_TEXTURE, &unit);
            r_glActiveTexture(GL_TEXTURE0 + FOG_UNIT);
            r_glBindTexture(GL_TEXTURE_BUFFER, fog.texture);
            r_glActiveTexture((GLenum)unit);
            bound = frame;
        }
    }
    if (p->diving >= 0) r_glProgramUniform1i(programs_current_id(), p->diving, diving && litFrame == frame);
    if (p->valid >= 0) {
        int valid = litFrame == frame && horizonImage;
        r_glProgramUniform1i(programs_current_id(), p->valid, valid);
        if (!valid) return;
        // Starts again each hour, or the numbers get too large for smooth waves.
        if (p->looks >= 0)
            r_glProgramUniform2f(programs_current_id(), p->looks, setting[SET_WATER] ? (float)fmod(seconds(), 3600) : -1,
                                 (float)setting[SET_LIGHTS]);
        // The game uses fewer than 32 units: nothing to put back but the active one.
        GLint unit;
        r_glGetIntegerv(GL_ACTIVE_TEXTURE, &unit);
        r_glActiveTexture(GL_TEXTURE0 + HORIZON_UNIT);
        r_glBindTexture(GL_TEXTURE_2D, horizonImage);
        r_glBindSampler(HORIZON_UNIT, 0);
        if (p->shadeAt >= 0) {
            HzShade shade = hz_shade();
            if (p->cascades >= 0) r_glProgramUniform1i(programs_current_id(), p->cascades, setting[SET_SHADOWS] ? programs_cascades() : 0);
            for (int i = 0; i < HZ_MAPS; i++)
                r_glProgramUniform4f(programs_current_id(), p->shadeAt + i, shade.map[i].x, shade.map[i].z,
                                     (float)(shade.map[i].place * 2 + shade.map[i].turned), shade.map[i].place < 0 ? 0 : shade.strength);
            r_glActiveTexture(GL_TEXTURE0 + SHADE_UNIT);
            if (shade.strength > 0) r_glBindTexture(GL_TEXTURE_BUFFER, shade.texture);
        }
        r_glActiveTexture((GLenum)unit);
    }
}

static void APIENTRY my_glDrawElements(GLenum mode, GLsizei count, GLenum type, const void *indices)
{
    before_draw(count, type, indices, 1);
    r_glDrawElements(mode, count, type, indices);
}
static void APIENTRY my_glDrawElementsInstanced(GLenum mode, GLsizei count, GLenum type, const void *indices, GLsizei instances)
{
    before_draw(count, type, indices, 0);
    r_glDrawElementsInstanced(mode, count, type, indices, instances);
}
static void APIENTRY my_glDrawArrays(GLenum mode, GLint first, GLsizei count)
{
    before_draw(count, 0, (const void *)(size_t)first, 0);
    r_glDrawArrays(mode, first, count);
}
static void APIENTRY my_glDrawArraysInstanced(GLenum mode, GLint first, GLsizei count, GLsizei instances)
{
    before_draw(count, 0, NULL, 0);
    r_glDrawArraysInstanced(mode, first, count, instances);
}

int terrain_dropped(void)
{
    int count = dropped;
    dropped = 0;
    return count;
}
void terrain_detail(int percent) { detail = percent; }
int terrain_drawn(void) { return litFrame == frame && horizonImage; }
int terrain_lit(void) { return litFrame == frame; }
const char *terrain_world(void) { return worldName; }

int terrain_compare(int width, int height)
{
    if (!menu_compares() || !setting[SET_TERRAIN] || litFrame != frame) return 0;
    return hz_compare(0, frame, camera_scene(), width, height, nearRadius, setting[SET_DISTANCE]);
}

Proc terrain_hook(const char *name, Proc found)
{
    GL_HOOK(DrawElements) GL_HOOK(DrawElementsInstanced) GL_HOOK(DrawArrays) GL_HOOK(DrawArraysInstanced)
    return NULL;
}
