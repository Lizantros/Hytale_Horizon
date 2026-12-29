// Which lights of the game stand still: a statue does; creatures, torches in hands and leftovers do not.
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "../src/hook/lamps.h"

static double now = 100;
enum { STATUE = 1, WALKER = 2, HAND = 4, LEFTOVER = 8 };

// Plays for some seconds. The player walks and turns, unless `still`.
static int play(double length, int shown, int still, float ahead)
{
    HzLamp out[LAMPS];
    for (double end = now + length; now < end; now += 0.5) {
        float turn = still ? 0 : (float)sin(now) * 0.4f, eye[3] = {still ? 0 : (float)sin(now * 0.2) * 9, 70, 0};
        float way[3] = {sinf(turn), 0, ahead * cosf(turn)};
        HzLamp seen[4];
        int count = 0;
        if (shown & STATUE) seen[count++] = (HzLamp){{2, 71, 20}, {0.3f + 0.04f * (float)sin(now * 9), 0.4f, 0.27f}};
        if (shown & WALKER) seen[count++] = (HzLamp){{(float)(now * 1.5), 70, 30}, {1, 0.5f, 0}};
        if (shown & HAND) seen[count++] = (HzLamp){{eye[0] + 1, 69.5f, 1}, {1, 1, 1}};
        if (shown & LEFTOVER) seen[count++] = (HzLamp){{eye[0] + 20 * way[0], 70, 20 * way[2]}, {1, 1, 1}};
        lamps_see(seen, count, eye, way, now);
    }
    return lamps_steady(out);
}

// How many of the lights around `x` are kept after a minute among them.
static int village(float x, int lights)
{
    HzLamp seen[2 * LAMPS], out[LAMPS];
    for (double end = now + 60; now < end; now += 0.5) {
        float turn = (float)now, eye[3] = {x + (float)sin(now * 0.2) * 9, 70, 0}, way[3] = {sinf(turn), 0, cosf(turn)};
        for (int i = 0; i < lights; i++) seen[i] = (HzLamp){{x + (float)(i % 10) * 6, 71, 20 + (float)(i / 10) * 6}, {1, 0.5f, 0}};
        lamps_see(seen, lights, eye, way, now);
    }
    int kept = 0;
    for (int i = lamps_steady(out); i--;) kept += fabsf(out[i].at[0] - x) < 100;
    return kept;
}

// Those of places left far behind make room, those nearby do not push each other out.
static void travels(void)
{
    lamps_forget();
    for (int i = 0; i < 3; i++) assert(village(3000.0f * (float)i, 40) == 40);
    lamps_forget();
    assert(village(0, 40) == 40 && village(300, 40) == LAMPS - 40 && village(0, 40) == 40);
    lamps_forget();
    assert(village(0, 2 * LAMPS) == LAMPS);
    HzLamp before[LAMPS], after[LAMPS];
    lamps_steady(before);
    assert(village(0, 2 * LAMPS) == LAMPS && lamps_steady(after) == LAMPS && !memcmp(before, after, sizeof after));
}

int main(void)
{
    assert(play(15, STATUE, 0, 1) == 0 && play(10, STATUE, 0, 1) == 1);
    HzLamp out[LAMPS];
    lamps_steady(out);
    assert(out[0].at[2] == 20 && out[0].light[1] == 0.4f);
    assert(play(60, 0, 0, -1) == 1); // behind the player's back it is still there
    assert(play(5, 0, 0, 1) == 1 && play(20, 0, 0, 1) == 0); // someone took it away
    assert(play(300, WALKER | HAND, 0, 1) == 0);
    lamps_forget();
    assert(play(60, LEFTOVER, 1, 1) == 0 && play(60, LEFTOVER, 0, 1) == 0);
    assert(play(30, STATUE | WALKER | HAND | LEFTOVER, 0, 1) == 1);
    lamps_forget();
    assert(play(1, 0, 0, 1) == 0);
    travels();
    puts("PASS: lamps");
}
