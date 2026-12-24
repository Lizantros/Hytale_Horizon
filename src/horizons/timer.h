// How long the graphics card takes for the picture of distant terrain. Never waits for the answer.
#pragma once

void timer_setup(void);
void timer_begin(void);
void timer_end(void);
// Two ways of drawing the same, compared in the same place: each picture says which one it takes. Returns `way`.
int timer_way(int way);
void timer_compare(void);                  // starts again
int timer_compared(float took[2], int least); // milliseconds of both, once each has so many pictures; else 0
float timer_latest(void); // milliseconds, evened out over some pictures; negative while it is not known
