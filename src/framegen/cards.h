// Which NVIDIA cards can generate frames, by the name that OpenGL gives.
#pragma once
#include <stdlib.h>
#include <string.h>

static inline int card_generates(const char *name)
{
    const char *model = strstr(name, "RTX ");
    if (!model || strstr(name, "Quadro")) return 0; // Quadro RTX cards are older than their numbers say
    if (!strncmp(model, "RTX PRO", 7)) return 1;
    return atoi(model + 4) >= 4000;
}
