// Horizons: turns the terrain meshes Hytale draws into small colored surfaces ("surfels"), and
// groups them for greater distances. Plain C without OpenGL, meant for a worker thread.
#pragma once
#include <stdint.h>

enum { HV_SIDE = 32 }; // voxels along a node, at every level

// What a surfel is. The first six are cube faces, in this order.
enum { HV_XN, HV_XP, HV_YN, HV_YP, HV_ZN, HV_ZP, HV_LEAF, HV_WATER, HV_KINDS };

// Leaves with this in place of a normal are a post: trunks, branches and beams too thin for a
// voxel. Their coverage is the width.
enum { HV_POST = 1023 };
// The same for bushes on the ground: lit like it, and no larger than their coverage says. So are grass
// and flowers, which are the leaves of the finest level that cover at most HV_PLANT.
enum { HV_LOW = 1022, HV_PLANT = 77 };

// Effects of water in the game's vertices. Other transparent blocks, such as crystals, come as
// surfels of water too, with effects above.
enum { HV_WATER_FIRST = 18, HV_WATER_LAST = 21, HV_LAVA = 21 };
#define HV_LIT 0x10000u
// The depth of water is kept in steps that grow with it, up to 91 blocks: 0 where the bottom is not known.
enum { HV_DEPTHS = 32 };
static inline float hv_blocks(int depth) { return (float)depth + (float)(depth * depth) / 16; }
int hv_depth_of(float blocks);

typedef struct {
    uint32_t place; // x 5, y 5, z 5, kind 3, sky light 4, then 10 bits: the octahedral normal of
                    // leaves, or for faces 1 when they come from a model rather than a block (see HV_FALL) and
                    // 8 bits: how far the ground lies below the top of its voxel, in 1/255 of it; or for water its effect 5
                    // and its depth 5, see hv_depth
    uint32_t color; // r 8, g 8, b 8, detail 8 (faces: 4 x 2 bits of brightness; leaves: coverage;
                    // water: how high in its voxel the surface is). With HV_LIT, lamps shine on it:
                    // the lowest bits of r (3), g (3) and b (2, above HV_LIT) are about the square root of
                    // their light, and all of them set mean that it shines itself, like lava.
} HvSurfel;

typedef struct {
    HvSurfel *surfels; // sorted by kind
    int count[HV_KINDS], total;
} HvNode;

// The block textures at a quarter of their size: mean color of the visible texels, share of them.
typedef struct {
    uint8_t *texels;
    int width, height, pages;
} HvAtlas;

typedef struct {
    int16_t position[3], block;
    uint16_t uv[4];
    uint32_t normal, tint, light, flags;
} HvVertex; // Hytale's terrain vertex

enum { HV_MESH_BLOCKS, HV_MESH_MODELS, HV_MESH_FLUIDS, HV_MESHES };

int hv_atlas(HvAtlas *atlas, const uint8_t *rgba, int width, int height, int pages);
// One 32 block chunk out of its meshes; absent ones are NULL.
typedef struct {
    const HvVertex *vertices;
    const uint32_t *indices;
    int vertexCount, indexCount;
} HvMesh;
// Returns 0 while the textures of many of its blocks are missing. With `whole` 0 it takes what there is.
int hv_chunk(HvNode *out, const HvMesh mesh[HV_MESHES], const HvAtlas *atlas, int whole);
// The node with the part that comes from one kind of mesh replaced.
int hv_merge(HvNode *out, const HvNode *old, const HvNode *fresh, int mesh);
// The node with what another mesh of the same kind adds to it.
int hv_add(HvNode *out, const HvNode *old, const HvNode *more);
// The node with `count` guessed faces instead of those it has.
int hv_guess(HvNode *out, const HvNode *node, const HvSurfel *guess, int count);
// Finds the bushes among the leaves of a node of the finest level, and the objects that lie in water.
void hv_bushes(HvNode *node);
// A chunk with leaves in the cells (x + 32y + 1024z) that have a color with 1 above it, instead of its own.
int hv_crown(HvNode *out, const HvNode *node, const uint32_t leaves[HV_SIDE * HV_SIDE * HV_SIDE]);
// The node twice as coarse, out of its eight parts (x + 2y + 4z), some of them NULL. `finest`: they are chunks.
int hv_parent(HvNode *out, const HvNode *const part[8], int finest);
// Height of water in a voxel, in 1/255, from that of the voxel of the finer level at y.
int hv_water_top(int y, int top);
// Changes a node out of a file of an earlier version to what is described above.
void hv_modernize(HvNode *node, int version, int finest);
// Lets one more lamp shine on it: red, green and blue from 0 to 1. Of each color the brightest counts, as in the game.
void hv_light(HvSurfel *s, const float light[3]);
// Water that was drawn again has no depth yet: it takes what was known there. Returns whether some of it has none.
int hv_keep_depth(HvNode *node, const HvNode *before);
void hv_free(HvNode *node);

static inline int hv_lit(const HvSurfel *s) { return (s->color & HV_LIT) != 0; }
static inline int hv_shines(const HvSurfel *s) { return (s->color & 0x070707) == 0x070707; }
// Blue has half the steps of the others: where it has the one that belongs to theirs, the light is white.
static inline int hv_white(const HvSurfel *s) { return (s->color & 7) == (s->color >> 8 & 7) && (s->color >> 17 & 3) == (s->color & 7) >> 1; }
static inline uint32_t hv_rgb(const HvSurfel *s) { return hv_lit(s) ? (s->color & 0xf8f8f8) | 0x040404 : s->color & 0xffffff; } // without the light
// Ground that is only a guess, see gaps.h: at the finest level, where nothing else is a little lower.
#define HV_GUESS (1u << 23)
static inline int hv_guessed(const HvSurfel *s) { return (s->place >> 15 & 7) < HV_LEAF && s->place >> 22 == HV_GUESS >> 22; }
// The side of falling water or lava: a face as of an object, 2 lower at the finest level. Coarser ones only
// have the first bit, which nothing else has there.
#define HV_FALL (5u << 22)
static inline int hv_falls(const HvSurfel *s, int finest) { return (s->place >> 15 & 7) < HV_LEAF && (finest ? s->place >> 22 == HV_FALL >> 22 : s->place >> 22 & 1); }
static inline int hv_lowered(const HvSurfel *s) { return s->place >> 23 & 255; } // faces
// At the finest level, a face from a model is one flat piece, with the shape of what is there. In place of how
// far it is lowered stands HV_PATCH and more: which quarters it covers along x (z for the sides along x), 10 times
// which along y (z for those that look up or down), of the ten ways to do so (see `span` in voxels.c and voxel.vert).
// In place of its detail stands how deep it lies below that face of the block, in quarters, at three of its corners:
// the first, 5 times the one along x, and 25 times the one along y.
enum { HV_PATCH = 3 };
// How far the surface of any face lies below the top of its voxel, in 1/255.
int hv_sunk(const HvSurfel *s, int finest);
static inline int hv_x(const HvSurfel *s) { return s->place & 31; }
static inline int hv_y(const HvSurfel *s) { return s->place >> 5 & 31; }
static inline int hv_z(const HvSurfel *s) { return s->place >> 10 & 31; }
static inline int hv_kind(const HvSurfel *s) { return s->place >> 15 & 7; }
static inline int hv_effect(const HvSurfel *s) { return s->place >> 22 & 31; } // water
static inline int hv_depth(const HvSurfel *s) { return (int)(s->place >> 27); } // water
