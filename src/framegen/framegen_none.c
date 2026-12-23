// Where framegen.c does not work yet: the game shows its own pictures.
#ifndef __linux__
#include <stddef.h>
#include "framegen/framegen.h"

int hf_init(HfLog log, HfGetProc get, const char *runtimeDirectory, void *window) { (void)log; (void)get; (void)runtimeDirectory; (void)window; return 0; }
int hf_configure(int width, int height, int outputWidth, int outputHeight, int generated, int reflex, unsigned intervalUs)
{
    (void)width; (void)height; (void)outputWidth; (void)outputHeight; (void)generated; (void)reflex; (void)intervalUs;
    return 0;
}
int hf_inputs(unsigned depth, unsigned horizon, const float *scene, const float *previous) { (void)depth; (void)horizon; (void)scene; (void)previous; return 0; }
int hf_hudless(void) { return 0; }
void hf_render_begins(void) {}
int hf_present(int reset) { (void)reset; return 0; }
void hf_stop(void) {}
void hf_shutdown(void) {}
int hf_max_generated(void) { return 0; }
int hf_reflex_ready(void) { return 0; }
unsigned hf_shown(void) { return 1; }
const char *hf_status(void) { return "Off"; }
#endif
