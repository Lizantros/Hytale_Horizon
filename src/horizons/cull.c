// See cull.h.
#include <string.h>
#include "core/clock.h"
#include "horizons/cull.h"
#include "horizons/timer.h"
#include "horizons/view.h"

// Whether it is worth it depends on the place: on a mountain everything shows. So both ways are measured.
enum { WITHOUT, WITH, WAYS, EACH = 24 }; // pictures of each way for one trial
static const double AGAIN = 5;           // seconds between two trials
static const float GAIN = 0.97f;         // of the time without, below which it is worth it

static struct {
    GLuint program, box, fresh; // fresh: the commands of the others, all switched off
    int works, changed; // changed: the commands are those that showed in an earlier picture
    int way, tried;             // the way that is used, and pictures of the trial so far
    double trial;               // when the last one ended
    PFNGLMEMORYBARRIERPROC barrier;
    PFNGLDRAWARRAYSINSTANCEDPROC drawInstanced;
} cull;

void cull_setup(HzProc (*get)(const char *))
{
    GLint blocks = 0;
    if (hz.plain)
        return;
    cull.barrier = (PFNGLMEMORYBARRIERPROC)get("glMemoryBarrier");
    cull.drawInstanced = (PFNGLDRAWARRAYSINSTANCEDPROC)get("glDrawArraysInstanced");
    gl.GetIntegerv(GL_MAX_FRAGMENT_SHADER_STORAGE_BLOCKS, &blocks);
    if (!cull.barrier || !cull.drawInstanced || blocks < 1 || !(cull.program = gpu_program("horizons/box.vert", "horizons/box.frag"))) {
        hz.log("horizons: this driver has no way to leave out hidden parts, they are drawn as well");
        return;
    }
    gl.CreateBuffers(1, &cull.box);
    gl.CreateBuffers(1, &cull.fresh);
    gl.NamedBufferStorage(cull.box, MAX_DRAWS * (GLsizeiptr)sizeof *view.box, NULL, GL_DYNAMIC_STORAGE_BIT);
    gl.NamedBufferStorage(cull.fresh, MAX_COMMANDS * (GLsizeiptr)sizeof *view.command, NULL, GL_DYNAMIC_STORAGE_BIT);
    cull.works = 1;
}

void cull_choose(void)
{
    if (!cull.works)
        return;
    static GLuint off[MAX_COMMANDS][5];
    const int others = view.commands - view.near;
    memcpy(off, view.command[view.near], (size_t)others * sizeof *off);
    for (int i = 0; i < others; i++)
        off[i][1] = 0;
    gl.NamedBufferSubData(cull.fresh, 0, others * (GLsizeiptr)sizeof *off, off);
    cull.changed = 0;
    gl.NamedBufferSubData(cull.box, 0, view.boxes * (GLsizeiptr)sizeof *view.box, view.box);
}

int cull_begins(void)
{
    if (!cull.works || !view.boxes || hz.hidden)
        return timer_way(cull.works && view.boxes && hz.hidden > 0 ? WITH : WITHOUT);
    if (cull.tried < WAYS * EACH && (cull.tried || seconds() - cull.trial > AGAIN)) {
        if (!cull.tried)
            timer_compare();
        return timer_way(cull.tried++ % WAYS); // in turn: the camera moves meanwhile
    }
    float took[WAYS];
    if (cull.tried && timer_compared(took, EACH / 2)) {
        cull.way = took[WITH] < took[WITHOUT] * GAIN ? WITH : WITHOUT;
        cull.tried = 0;
        cull.trial = seconds();
    }
    return timer_way(cull.way);
}

void cull_test(const float *scene)
{
    const GLintptr first = view.near * (GLintptr)sizeof *view.command;
    gl.CopyNamedBufferSubData(cull.fresh, hz.buffer[COMMANDS], 0, first, (view.commands - view.near) * (GLsizeiptr)sizeof *view.command);
    cull.changed = 1;
    gl.UseProgram(cull.program);
    gl.UniformMatrix4fv(0, 1, GL_FALSE, scene + 64);
    gl.Uniform3f(4, scene[132] - (float)view.x, scene[133], scene[134] - (float)view.z);
    gl.BindBufferBase(GL_SHADER_STORAGE_BUFFER, 1, cull.box);
    gl.BindBufferBase(GL_SHADER_STORAGE_BUFFER, 2, hz.buffer[COMMANDS]);
    gl.BindVertexArray(hz.vao);
    gl.ColorMaski(0, 0, 0, 0, 0);
    gl.DepthMask(GL_FALSE);
    cull.drawInstanced(GL_TRIANGLE_STRIP, 0, 14, view.boxes);
    gl.DepthMask(GL_TRUE);
    gl.ColorMaski(0, 1, 1, 1, 1);
    cull.barrier(GL_COMMAND_BARRIER_BIT);
}

void cull_restore(void)
{
    if (!cull.changed)
        return;
    cull.changed = 0;
    gl.NamedBufferSubData(hz.buffer[COMMANDS], view.near * (GLintptr)sizeof *view.command,
                          (view.commands - view.near) * (GLsizeiptr)sizeof *view.command, view.command[view.near]);
}
