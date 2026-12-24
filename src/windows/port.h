// What the rest of the source takes from POSIX, for Windows. Every file is compiled with this
// included first, and finds the small headers beside it in place of those of a Unix system.
// Paths are UTF-8 everywhere in the mod, whatever the language of Windows is.
#pragma once
#ifndef _USE_MATH_DEFINES
#define _USE_MATH_DEFINES
#endif
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <io.h>
#include <direct.h>
#undef near
#undef far
#undef DELETE
#undef CreateWindow
#undef open
#undef read
#undef close
#undef unlink
#undef strdup
#undef fdopen
#ifndef __MINGW32_MAJOR_VERSION // MinGW has it
typedef intptr_t ssize_t;
#endif
#ifndef PATH_MAX
#define PATH_MAX 4096
#endif
#ifndef O_CLOEXEC
#define O_CLOEXEC 0
#endif

FILE *port_fopen(const char *path, const char *mode);
int port_open(const char *path, int flags, ...); // new files are for the player alone
int port_mkdir(const char *path, int mode);
int port_rmdir(const char *path);
int port_unlink(const char *path);
int port_rename(const char *from, const char *to); // replaces `to`, as POSIX does
int port_exists(const char *path);
int port_mkstemp(char *path);
int port_clock(int which, struct timespec *now);
char *port_stpcpy(char *to, const char *from);
#define fopen port_fopen
#define open port_open
#define mkdir port_mkdir
#define rmdir port_rmdir
#define unlink port_unlink
#define rename port_rename
#define mkstemp port_mkstemp
#define stpcpy port_stpcpy
#define fdopen _fdopen
#define read _read
#define close _close
#define strdup _strdup
#undef CLOCK_REALTIME
#undef CLOCK_MONOTONIC
#undef CLOCK_THREAD_CPUTIME_ID
#define CLOCK_REALTIME 0
#define CLOCK_MONOTONIC 1
#define CLOCK_THREAD_CPUTIME_ID 2
#define clock_gettime port_clock
#undef localtime_r
#define localtime_r(from, to) (localtime_s(to, from) ? NULL : (to))
#define usleep(us) Sleep((DWORD)(((us) + 999) / 1000))
