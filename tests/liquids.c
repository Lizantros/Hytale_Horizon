// Which transparent meshes are recorded, for a lake that the game draws twice in every picture.
#include <assert.h>
#include <stdio.h>
#include "../src/horizons/liquids.h"

enum { CHUNKS = 200, ROOM = 30 };
static Liquids lake[CHUNKS];
static int frame = 1;
static float now;

// One picture: each of `passes` draws all chunks that `cut` does not leave out. Returns how many were recorded.
static int picture(int passes, int cut, int size, int rested)
{
    int taken = 0;
    frame++, now += 0.01f;
    for (int pass = 0; pass < passes; pass++)
        for (int i = 0; i < CHUNKS; i++) {
            if (pass && i < cut)
                continue;
            Liquids *l = &lake[i];
            int what = lq_mesh(l, frame, l->used >= frame - 1, rested, now, size + i);
            assert(what != LQ_FIRST || !l->got);
            if (what == LQ_NOTHING || taken == ROOM)
                continue;
            lq_took(l, frame, now, size + i);
            taken++;
        }
    return taken;
}

static int pictures(int count, int passes, int cut, int size)
{
    int taken = 0;
    for (int i = 0; i < count; i++)
        taken += picture(passes, cut, size, 0);
    return taken;
}

int main(void)
{
    // More than fits in one picture: still each of them once, and then nothing.
    assert(pictures(20, 2, 0, 600) == 2 * CHUNKS);
    assert(pictures(300, 2, 0, 600) == 0);
    // Some of the second draws come and go at the edge of the view.
    int flicker = 0;
    for (int i = 0; i < 300; i++)
        flicker += picture(2, i & 1 ? 50 : 0, 600, 0);
    assert(!flicker);
    // Gone for good: once more, then nothing.
    assert(pictures(300, 2, 50, 600) == 50);
    // Water that was changed is taken anew, and all of it.
    assert(pictures(100, 1, 0, 1000) == CHUNKS);
    for (int i = 0; i < CHUNKS; i++)
        assert(lake[i].got == 1 && lake[i].taken == 0);
    // Looked at again after a while.
    assert(picture(1, 0, 1000, 1) == ROOM && lake[0].taken == 1);
    pictures(20, 1, 0, 1000);
    // Its textures were missing.
    lq_forget(&lake[3], frame + 10);
    assert(pictures(9, 1, 0, 1000) == 0 && pictures(5, 1, 0, 1000) == 1);
    puts("PASS: liquids");
    return 0;
}
