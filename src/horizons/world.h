// Horizons: the terrain known in one world slot, as a tree of nodes six levels deep. A worker
// thread turns captured meshes into nodes, builds the coarser ones and keeps them on disk.
#pragma once
#include "horizons/ahead.h"
#include "horizons/horizons.h"
#include "horizons/voxels.h"

enum { HW_LEVELS = 6, HW_TOP = HW_LEVELS - 1, HW_CANDIDATES = 8 }; // the coarsest node covers 1,024 blocks

// Where the leaves of a chunk come from: the game, or crowns.c, until the game shows its own.
// HW_AHEAD: made ahead, see ahead.h, and not drawn by the game yet.
// HW_MENDED: some of its ground is guessed, see gaps.h.
enum { HW_OWN = 1, HW_GROWN = 2, HW_MENDED = 4, HW_AHEAD = 8 };

typedef struct HwNode {
    int level, x, y, z; // position in nodes of this level
    HvNode data;
    uint32_t columns[HV_SIDE]; // rows of z: where something has been seen from above
    uint8_t childMask;         // children with surfels, whether they are in memory or not; HW_* of a chunk
    uint8_t queued;            // worker: waits to be rebuilt; for a chunk: for its wood to be looked at
    uint8_t bare;              // worker: a chunk that waits for leaves
    uint64_t mesh[HV_MESHES];  // worker: what its surfels are from, see sum_of; 0 when that is not known
    struct HwNode *parent, *child[8];
    struct HwNode *hashNext, *next, *previous; // the list of its level
    // Render thread, under the lock.
    int gpuAt, gpuSize; // surfels in the pool; size 0 when not there
    int gpuCount[HV_KINDS], gpuStale, gpuUsed;
    uint8_t gpuLow[3], gpuHigh[3]; // the voxels with something in them, along each axis
    float finer; // how much of its children is drawn instead of it, from 0 to 1
    unsigned chosen; // the choice of nodes that `finer` is of
} HwNode;

typedef struct {
    int x, y, z, kind; // chunk, HV_MESH_*
    HvMesh mesh;       // must stay valid until *pending drops
    int *pending;      // decremented when done
    int last;          // no further try: take it even where textures are missing
    int part;          // not 0: more of the same kind for this chunk, on top of what the last job brought
    int gone;          // the chunk has no mesh of this kind any more
} HwJob;

typedef struct {
    int at, size;
} HwRange;

// `candidates` are folders of worlds this may be one of; hw_match tells which, or -1.
void hw_start(const char *directory, int fresh, char (*candidate)[4200], int candidates, void (*log)(const char *, ...));
int hw_match(void);
int hw_refused(HwJob *out); // a mesh whose textures were missing, to be sent again later; or 0
const char *hw_path(void);
void hw_stop(int discard); // saves everything, or deletes the folder
// The same without waiting: call it until it returns 1. No meshes may be handed over meanwhile.
int hw_close(int discard);
void hw_focus(float x, float z, int nativeRadius, int farRadius, int base);
int hw_submit(const HwJob *job); // 0: the worker holds the nodes, try again later
typedef struct {
    int files;
    long long bytes; // both since the start
    double longest;  // seconds for one file, since the last call
    double worked;   // seconds of the processor for the worker, since it began
    int meshes, alike; // that came to it, and how many of them were as before
} HwSaved;
HwSaved hw_saved(void);
// Land made ahead of the player, see ahead.h: from this folder, so many chunks around them. 0 or no folder: none.
void hw_ahead(const char *folder, int radius);
AheadState hw_ahead_state(void);
void hw_atlas(HvAtlas atlas); // takes the texels
enum { HW_LAMPS = 64 };
void hw_lamps(const HzLamp *lamps, int count); // all there are, see hz_lamps; may be told again and again
int hw_busy(void);
int hw_flush(double seconds); // waits for the queue; for tests

// Between the two, nodes do not change.
int hw_try_lock(void);
void hw_lock(void);
void hw_unlock(void);
HwNode *hw_nodes(int level);
enum { HW_BUCKETS = 1 << 14 };
HwNode *hw_bucket(int i); // every node is in one of them, linked by hashNext
HwNode *hw_find(int level, int x, int y, int z);
int hw_released(HwRange *out, int capacity); // pool ranges of nodes that are gone
