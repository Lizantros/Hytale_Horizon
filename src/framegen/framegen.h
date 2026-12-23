// NVIDIA DLSS Frame Generation and Reflex for an OpenGL game on Linux. The finished picture is
// handed to Vulkan, which shows it on a surface of its own above the game's window.
#pragma once

#ifdef __linux__
enum { HAS_VULKAN = 1 }; // framegen.c works here
#else
enum { HAS_VULKAN = 0 };
#endif

typedef void (*HfLog)(const char *, ...);
typedef void (*(*HfGetProc)(const char *))(void);
enum { HF_REFLEX_OFF, HF_REFLEX_ON, HF_REFLEX_BOOST };

int hf_init(HfLog log, HfGetProc get, const char *runtimeDirectory, void *window);
// `generated` pictures between two of the game (0: Reflex alone), `intervalUs` the shortest time
// between two frames of the game. Cheap when nothing changed.
int hf_configure(int width, int height, int outputWidth, int outputHeight, int generated, int reflex, unsigned intervalUs);
// Depth and motion of the frame, from the game's linear depth and the distance of the Horizons
// terrain in the alpha of `horizon` (0 for none). Scenes are uboSceneDataBlock.
int hf_inputs(unsigned depth, unsigned horizon, const float *scene, const float *previous);
int hf_hudless(void);                 // the picture before the interface is drawn over it
void hf_render_begins(void);          // first draw of a frame, for Reflex
int hf_present(int reset);             // 1: shown, the game must not swap its window
void hf_stop(void);                   // back to the game's own window
void hf_shutdown(void);
int hf_max_generated(void);           // 0 when this machine cannot generate
int hf_reflex_ready(void);
unsigned hf_shown(void);              // pictures shown for the last frame of the game
const char *hf_status(void);
