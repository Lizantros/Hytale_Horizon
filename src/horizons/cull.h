// Leaves out the nodes that lie behind others, such as valleys behind a hill. The near ones are drawn first.
// Then a box around each of the others is tested against their depth on the graphics card, which switches on
// the commands of those that show. All in the same picture, so that nothing appears late.
#pragma once
#include "horizons/terrain.h"

void cull_setup(HzProc (*get)(const char *)); // does without where the driver cannot do it
void cull_choose(void);                       // the view was chosen anew
int cull_begins(void); // whether to do it in this picture: it is tried now and then whether that is faster
// Between the near nodes and the others, with the depth of the near ones: tests the others.
void cull_test(const float *scene);
void cull_restore(void); // all commands switched on again, for a picture without that
