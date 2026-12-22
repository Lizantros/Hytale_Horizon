#pragma once
#include "../port.h"
struct port_stat { int unused; };
#define stat port_stat
static inline int port_stat(const char *path, struct port_stat *info) { (void)info; return port_exists(path) ? 0 : -1; }
