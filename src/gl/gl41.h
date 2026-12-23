// OpenGL as distant terrain wants it (4.5) on a driver that stops at 4.1, as Apple's does.
#pragma once
#include <GL/glcorearb.h>

typedef void (*GlProc)(void);
// Asks the current context. 1: the functions of gl41_proc stand in for what the driver lacks.
int gl41_needed(GlProc (*get)(const char *));
GlProc gl41_proc(const char *name); // after gl41_needed; the driver's own where it has it
// Without buffers that stay mapped: brings what the GPU has copied to where glMapNamedBufferRange said.
void gl41_fetch(GLuint buffer, GLsizeiptr size);
// glMultiDrawElementsIndirect with the node of each command in a uniform, and indices of 16 bits.
void gl41_draw(const GLuint (*command)[5], const GLint (*node)[4], int commands);
