// Opens the terrain of the world the player is in, and closes it when they leave.
#pragma once

void visit_setup(const char *directory);
void visit_start(void);
void visit_continue(void); // while hz.closing
void visit_recognise(void); // moves to the right folder once the worker knows which one it is
