// The folder of the mod beside the game, and the files that come with it.
#pragma once
#include <stddef.h>
#include "core/log.h"

const char *mod_directory(void);                 // Client/.horizon
char *read_file(const char *name, size_t *size); // of .horizon/files; the caller frees it
char *read_interface(const char *name, size_t *size); // of the game, in Client/Data/Game/Interface/Common
char *read_pack(const char *name);               // of .horizon/shaderpack, the player's own; NULL without one
