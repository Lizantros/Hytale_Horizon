// NVIDIA DLSS Frame Generation and Reflex, an optional part of the mod: a library of its own in
// .horizon/framegen, which the mod loads when it is there. This header is all that both sides share.
// The finished picture is handed to Vulkan, which shows it on a surface above the game's window.
#pragma once

typedef void (*HfLog)(const char *, ...);
typedef void (*(*HfGetProc)(const char *))(void);
enum { HF_REFLEX_OFF, HF_REFLEX_ON, HF_REFLEX_BOOST };

enum { HF_VERSION = 1 }; // changes with this struct
typedef struct {
    int version;
    int (*init)(HfLog log, HfGetProc get, const char *runtimeDirectory, void *window);
    // `generated` pictures between two of the game (0: Reflex alone), `intervalUs` the shortest time
    // between two frames of the game. Cheap when nothing changed.
    int (*configure)(int width, int height, int outputWidth, int outputHeight, int generated, int reflex, unsigned intervalUs);
    // Depth and motion of the frame, from the game's linear depth and the distance of the Horizons
    // terrain in the alpha of `horizon` (0 for none). Scenes are uboSceneDataBlock.
    int (*inputs)(unsigned depth, unsigned horizon, const float *scene, const float *previous);
    int (*hudless)(void);          // the picture before the interface is drawn over it
    void (*render_begins)(void);   // first draw of a frame, for Reflex
    int (*present)(int reset);     // 1: shown, the game must not swap its window
    void (*stop)(void);            // back to the game's own window
    void (*shutdown)(void);
    int (*max_generated)(void);    // 0 when this machine cannot generate
    unsigned (*shown)(void);       // pictures shown for the last frame of the game
    const char *(*status)(void);
} FrameGenerator;

typedef const FrameGenerator *(*HfPart)(void); // the one function of the library, "horizon_framegen"
