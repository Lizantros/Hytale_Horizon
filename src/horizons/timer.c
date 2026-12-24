// See timer.h. Two points in time rather than a measured stretch, of which there can be only one at
// once: the game may be measuring as well.
#include "horizons/terrain.h"
#include "horizons/timer.h"

enum { SLOTS = 6 }; // pictures that the graphics card may be behind

static struct {
    GLuint query[SLOTS][2];
    int works, oldest, waiting, open;
    int way, ways[SLOTS], pictures[2];
    double took[2];
    float latest;
} timer = {.latest = -1};

void timer_setup(void)
{
    GLint bits = 0;
    gl.GetQueryiv(GL_TIMESTAMP, GL_QUERY_COUNTER_BITS, &bits);
    timer.works = bits > 0;
    if (timer.works)
        gl.GenQueries(SLOTS * 2, timer.query[0]);
}

static void collect(void)
{
    while (timer.waiting) {
        const GLuint *query = timer.query[timer.oldest];
        GLint done = 0;
        GLuint64 from = 0, to = 0;
        gl.GetQueryObjectiv(query[1], GL_QUERY_RESULT_AVAILABLE, &done);
        if (!done)
            return;
        gl.GetQueryObjectui64v(query[0], GL_QUERY_RESULT, &from);
        gl.GetQueryObjectui64v(query[1], GL_QUERY_RESULT, &to);
        const int way = timer.ways[timer.oldest];
        timer.oldest = (timer.oldest + 1) % SLOTS;
        timer.waiting--;
        if (to < from) // the clock started again
            continue;
        float took = (float)((double)(to - from) / 1e6);
        timer.latest = timer.latest < 0 ? took : timer.latest + (took - timer.latest) * 0.05f;
        timer.pictures[way]++;
        timer.took[way] += took;
        hz.health.card += took;
        hz.health.cardMost = took > hz.health.cardMost ? took : hz.health.cardMost;
        hz.health.timed++;
    }
}

void timer_begin(void)
{
    if (!timer.works)
        return;
    collect();
    timer.open = timer.waiting < SLOTS;
    if (timer.open)
        gl.QueryCounter(timer.query[(timer.oldest + timer.waiting) % SLOTS][0], GL_TIMESTAMP);
}

void timer_end(void)
{
    if (!timer.open)
        return;
    gl.QueryCounter(timer.query[(timer.oldest + timer.waiting) % SLOTS][1], GL_TIMESTAMP);
    timer.ways[(timer.oldest + timer.waiting) % SLOTS] = timer.way;
    timer.waiting++;
    timer.open = 0;
}

int timer_way(int way) { return timer.way = way; }

void timer_compare(void)
{
    for (int i = 0; i < 2; i++)
        timer.pictures[i] = 0, timer.took[i] = 0;
}

int timer_compared(float took[2], int least)
{
    if (timer.pictures[0] < least || timer.pictures[1] < least)
        return 0;
    for (int i = 0; i < 2; i++)
        took[i] = (float)(timer.took[i] / timer.pictures[i]);
    return 1;
}

float timer_latest(void) { return timer.latest; }
