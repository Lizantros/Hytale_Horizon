// Which of the transparent meshes of a chunk are to be recorded: water, lava and crystals may each have their own, and
// the game may draw one several times in a picture. They only tell their sizes. No OpenGL here.
#pragma once

enum { LQ_PARTS = 12 }; // of a chunk; further ones are left out

typedef struct {
    int x, y, z, used;   // used: the last picture with any of them, 0 = free
    int frame, taken;    // the picture in which the last of them was recorded; how often as they were
    int blank;           // tries without textures
    float at, less;      // when they were recorded; since when some of them are not drawn, 0 = all are
    int count, before, got;                             // of the lists below
    int now[LQ_PARTS], last[LQ_PARTS], have[LQ_PARTS]; // sizes: in this picture, in the one before, recorded
    int takes, again;                                   // in this picture; again: nothing new, only looked at once more
} Liquids;

enum { LQ_NOTHING, LQ_FIRST, LQ_MORE }; // first: in place of all that was recorded before; more: beside it

// For each mesh of a chunk, in the order they are drawn. `whole`: the chunk was in the picture before this one too;
// `rested`: they may be looked at again though nothing has changed; `now` in seconds.
int lq_mesh(Liquids *l, int frame, int whole, int rested, float now, int size);
// It was recorded.
void lq_took(Liquids *l, int frame, float now, int size);
// All of them are to be recorded anew, from that picture on.
void lq_forget(Liquids *l, int frame);
