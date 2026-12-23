#pragma once
#include "../port.h"
struct port_stat { long long st_size; };
#define stat port_stat
int port_stat(const char *path, struct port_stat *info);
