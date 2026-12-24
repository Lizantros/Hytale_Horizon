// Distant terrain on the render thread, with OpenGL 4.5 or what gl41.c makes of 4.1: where it starts.
// recorder.c takes meshes from the game, world.c turns them into nodes on a thread of its own, view.c
// chooses among those and renderer.c draws them.
#include <math.h>
#include <string.h>
#include "core/clock.h"
#include "core/log.h"
#include "horizons/cull.h"
#include "horizons/pool.h"
#include "horizons/recorder.h"
#include "horizons/renderer.h"
#include "horizons/timer.h"
#include "horizons/visit.h"

struct HzShared hz;

HzHealth hz_health(void)
{
    static HwSaved before;
    HzHealth now = hz.health;
    if (hz.available == 1)
        pool_health(&now);
    HwSaved saved = hw_saved();
    now.files = saved.files - before.files;
    now.written = (int)((saved.bytes - before.bytes) >> 20);
    now.fileMost = saved.longest;
    static double last;
    double when = seconds();
    now.passed = when - last;
    now.worked = fmax(saved.worked - before.worked, 0); // each world has a worker of its own
    now.meshes = saved.meshes - before.meshes;
    now.alike = saved.alike - before.alike;
    last = when;
    before = saved;
    hz.health = (HzHealth){0};
    return now;
}

float hz_cost(void) { return hz.available == 1 && hz.mode && hz.started ? timer_latest() : -1; }

void hz_setup(HzProc (*get)(const char *), char *(*read)(const char *, size_t *), void (*log)(const char *, ...),
              const char *directory)
{
    if (hz.available)
        return;
    hz.available = -1;
    hz.log = log;
    hz.read = read;
    if (strlen(directory) >= 4096)
        return;
    visit_setup(directory);
    hz.plain = gl41_needed(get);
    if (!gpu_load(hz.plain ? gl41_proc : get)) {
        log(PROBLEM "horizons: GL 4.5 entry points unavailable");
        return;
    }
    if (!gpu_supported(get) || !renderer_setup())
        return;
    cull_setup(get);
    if (!recorder_setup()) {
        log(PROBLEM "horizons: cannot map the transfer buffers");
        return;
    }
    timer_setup();
    hz.available = 1;
    log("horizons: GPU terrain pipeline ready%s", hz.plain ? ", for OpenGL 4.1" : "");
}
