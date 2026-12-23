// See camera.h.
#include <math.h>
#include <stddef.h>
#include <string.h>
#include "hook/camera.h"
#include "hook/frame.h"

typedef struct {
    GLuint buffer;
    int frame; // of the last write seen
    char *mapped;
    ptrdiff_t offset, size;
    float scene[SCENE];
} SceneCopy;
static SceneCopy copies[8];
static int copiesUsed;
static GLuint uniformBuffer; // bound to GL_UNIFORM_BUFFER
static float scene[SCENE], previousScene[SCENE];
static int sceneFrame, previousFrame, sceneCut;

static SceneCopy *copy_of(GLuint buffer)
{
    for (int i = 0; buffer && i < copiesUsed; i++)
        if (copies[i].buffer == buffer) return &copies[i];
    return NULL;
}

static void copy_write(SceneCopy *copy, ptrdiff_t offset, ptrdiff_t size, const void *data)
{
    ptrdiff_t whole = sizeof copy->scene;
    if (!copy || !data || offset < 0 || offset >= whole || size <= 0) return;
    memcpy((char *)copy->scene + offset, data, (size_t)(size < whole - offset ? size : whole - offset));
    copy->frame = frame;
}

static void APIENTRY my_glBindBuffer(GLenum target, GLuint buffer)
{
    if (target == GL_UNIFORM_BUFFER) uniformBuffer = buffer;
    r_glBindBuffer(target, buffer);
}
static void APIENTRY my_glBindBufferBase(GLenum target, GLuint index, GLuint buffer)
{
    if (target == GL_UNIFORM_BUFFER) uniformBuffer = buffer;
    r_glBindBufferBase(target, index, buffer);
}
static void APIENTRY my_glBindBufferRange(GLenum target, GLuint index, GLuint buffer, GLintptr offset, GLsizeiptr size)
{
    if (target == GL_UNIFORM_BUFFER) uniformBuffer = buffer;
    r_glBindBufferRange(target, index, buffer, offset, size);
}
static void APIENTRY my_glBufferData(GLenum target, GLsizeiptr size, const void *data, GLenum usage)
{
    if (target == GL_UNIFORM_BUFFER) copy_write(copy_of(uniformBuffer), 0, size, data);
    r_glBufferData(target, size, data, usage);
}
static void APIENTRY my_glBufferSubData(GLenum target, GLintptr offset, GLsizeiptr size, const void *data)
{
    if (target == GL_UNIFORM_BUFFER) copy_write(copy_of(uniformBuffer), offset, size, data);
    r_glBufferSubData(target, offset, size, data);
}
static void *APIENTRY my_glMapBufferRange(GLenum target, GLintptr offset, GLsizeiptr size, GLbitfield access)
{
    char *mapped = r_glMapBufferRange(target, offset, size, access);
    SceneCopy *copy = target == GL_UNIFORM_BUFFER && access & GL_MAP_WRITE_BIT ? copy_of(uniformBuffer) : NULL;
    if (copy) copy->mapped = mapped, copy->offset = offset, copy->size = size;
    return mapped;
}
static GLboolean APIENTRY my_glUnmapBuffer(GLenum target)
{
    SceneCopy *copy = target == GL_UNIFORM_BUFFER ? copy_of(uniformBuffer) : NULL;
    if (copy && copy->mapped) {
        copy_write(copy, copy->offset, copy->size, copy->mapped);
        copy->mapped = NULL;
    }
    return r_glUnmapBuffer(target);
}

int camera_read(const Program *p, int again)
{
    if (sceneFrame == frame && !again) return 1;
    if (p->block < 0) return sceneFrame == frame;
    GLint binding = 0, buffer = 0;
    r_glGetActiveUniformBlockiv(programs_current_id(), (GLuint)p->block, GL_UNIFORM_BLOCK_BINDING, &binding);
    r_glGetIntegeri_v(GL_UNIFORM_BUFFER_BINDING, (GLuint)binding, &buffer);
    if (buffer <= 0) return sceneFrame == frame;
    SceneCopy *copy = copy_of((GLuint)buffer);
    if (!copy || frame - copy->frame > 1) {
        if (sceneFrame == frame) return 1;
        if (!copy) {
            static int next;
            copy = &copies[next++ % 8];
            if (copiesUsed < 8) copiesUsed++;
            *copy = (SceneCopy){.buffer = (GLuint)buffer};
        }
        r_glBindBuffer(GL_UNIFORM_BUFFER, (GLuint)buffer);
        r_glGetBufferSubData(GL_UNIFORM_BUFFER, 0, sizeof copy->scene, copy->scene);
        r_glBindBuffer(GL_UNIFORM_BUFFER, uniformBuffer);
        copy->frame = frame - 2; // until a write is seen
    }
    float fresh[SCENE];
    memcpy(fresh, copy->scene, sizeof fresh);
    if (!isfinite(fresh[48]) || fabsf(fresh[48]) < 0.001f || !(fresh[144] > 0)) return sceneFrame == frame;
    // The projection that the terrain really has: view-projection times inverse view.
    for (int column = 0; column < 4; column++)
        for (int row = 0; row < 4; row++) {
            float sum = 0;
            for (int i = 0; i < 4; i++) sum += fresh[64 + i * 4 + row] * fresh[80 + column * 4 + i];
            fresh[48 + column * 4 + row] = sum;
        }
    if (sceneFrame != frame) {
        memcpy(previousScene, scene, sizeof scene);
        previousFrame = sceneFrame;
    }
    memcpy(scene, fresh, sizeof scene);
    sceneFrame = frame;
    float moved = 0, facing = 0;
    for (int i = 0; i < 3; i++) {
        moved += (scene[132 + i] - previousScene[132 + i]) * (scene[132 + i] - previousScene[132 + i]);
        facing += scene[136 + i] * previousScene[136 + i];
    }
    sceneCut = previousFrame != frame - 1 || moved > 256 || facing < 0.5f || fabsf(scene[48] - previousScene[48]) > 0.05f ||
               scene[140] != previousScene[140] || scene[141] != previousScene[141];
    return 1;
}

const float *camera_scene(void) { return scene; }
const float *camera_previous(void) { return previousScene; }
int camera_cut(void) { return sceneCut; }

Proc camera_hook(const char *name, Proc found)
{
    GL_HOOK(BindBuffer) GL_HOOK(BindBufferBase) GL_HOOK(BindBufferRange) GL_HOOK(BufferData) GL_HOOK(BufferSubData)
    GL_HOOK(MapBufferRange) GL_HOOK(UnmapBuffer)
    return NULL;
}
