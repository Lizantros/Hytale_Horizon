#pragma once
#include "port.h"
struct dirent { char d_name[1024]; };
typedef struct PortDir DIR;
DIR *port_opendir(const char *path);
struct dirent *port_readdir(DIR *dir);
int port_closedir(DIR *dir);
#define opendir port_opendir
#define readdir port_readdir
#define closedir port_closedir
