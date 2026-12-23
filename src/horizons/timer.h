// How long the graphics card takes for the picture of distant terrain. Never waits for the answer.
#pragma once

void timer_setup(void);
void timer_begin(void);
void timer_end(void);
float timer_latest(void); // milliseconds, evened out over some pictures; negative while it is not known
