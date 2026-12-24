// The automatic detail against a made-up graphics card.
#include <assert.h>
#include <math.h>
#include <stdio.h>
#include "../src/hook/pace.h"

static double now;
static int changes;

// Plays for some seconds and returns the last detail. A frame takes `game` ms, and `terrain` ms more at a
// detail of 100; the screen shows at most `limit` frames per second.
static int play(double length, int target, int most, double game, double terrain, double limit)
{
    static int before;
    int detail = before ? before : most;
    changes = 0;
    for (double end = now + length; now < end;) {
        double cost = terrain * pow(detail / 100.0, 1.5);
        now += fmax((game + cost) / 1000, 1 / limit);
        detail = pace_detail(target, most, (float)cost, now);
        changes += before && detail != before;
        before = detail;
    }
    return detail;
}

int main(void)
{
    // Left alone, and fast enough: what the player chose.
    assert(play(5, 0, 200, 20, 20, 1000) == 200);
    assert(play(30, 60, 200, 5, 2, 1000) == 200 && !changes);
    // Too slow: less, until it is fast enough. The game needs 12 of 16.7 ms.
    int slow = play(30, 60, 200, 12, 8, 1000);
    printf("detail %d at 60 frames, %.1f ms\n", slow, 12 + 8 * pow(slow / 100.0, 1.5));
    assert(slow < 100 && slow > 40);
    // It hardly moves then, also where the screen hides how much time is left.
    play(120, 60, 200, 12, 8, 1000);
    assert(changes <= 24);
    play(300, 60, 200, 12, 8, 60);
    printf("%d changes in 5 minutes with a limit of 60\n", changes);
    assert(changes <= 24);
    // Out of the forest there is time again.
    assert(play(300, 60, 200, 5, 2, 60) == 200);
    // The game alone is too slow: there is nothing to win.
    play(5, 0, 100, 30, 0.2, 1000);
    assert(play(30, 60, 100, 30, 0.2, 1000) == 100);
    // Neither is there once the forest is left, though the game never gets as fast as wished.
    play(60, 144, 100, 5, 6, 1000);
    assert(play(1, 144, 100, 5, 6, 1000) < 100);
    assert(play(60, 144, 100, 9, 0.5, 1000) == 100);
    play(30, 144, 100, 9, 0.5, 1000);
    assert(!changes);
    // Too slow whatever it does: it stops where it is a small part, and a pause of the game does not count.
    int least = play(60, 144, 100, 30, 20, 1000);
    assert(least >= 25 && least < 35);
    now += 20;
    assert(play(1, 144, 100, 30, 20, 1000) == least);
    // Another choice counts at once.
    assert(play(0.1, 30, 150, 5, 2, 1000) == 150);
    puts("PASS: pace");
}
