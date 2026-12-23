// The folder of the mod beside the game, the files that come with it, and its log.
#pragma once
#include <stddef.h>

const char *mod_directory(void);                 // Client/.horizon
char *read_file(const char *name, size_t *size); // of .horizon/files; the caller frees it
void log_line(const char *format, ...) __attribute__((format(printf, 1, 2)));
