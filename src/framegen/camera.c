// See camera.h.
#include <math.h>
#include <string.h>
#include "framegen/camera.h"

struct FgCamera fg_camera;

static void fg_mul(float *out, const float *a, const float *b)
{
    float p[16] = {0};
    for (int c = 0; c < 4; c++)
        for (int r = 0; r < 4; r++)
            for (int k = 0; k < 4; k++) p[c * 4 + r] += a[k * 4 + r] * b[c * 4 + k];
    memcpy(out, p, sizeof(p));
}

static int fg_invert(float *out, const float *m)
{
    float rows[4][8] = {{0}};
    for (int r = 0; r < 4; r++) {
        for (int c = 0; c < 4; c++) rows[r][c] = m[c * 4 + r];
        rows[r][r + 4] = 1.0f;
    }
    for (int c = 0; c < 4; c++) {
        int pivot = c;
        for (int r = c + 1; r < 4; r++) if (fabsf(rows[r][c]) > fabsf(rows[pivot][c])) pivot = r;
        if (fabsf(rows[pivot][c]) < 1e-8f) return 0;
        for (int i = 0; i < 8; i++) { float t = rows[c][i]; rows[c][i] = rows[pivot][i]; rows[pivot][i] = t; }
        float s = rows[c][c];
        for (int i = 0; i < 8; i++) rows[c][i] /= s;
        for (int r = 0; r < 4; r++) if (r != c) {
            float f = rows[r][c];
            for (int i = 0; i < 8; i++) rows[r][i] -= f * rows[c][i];
        }
    }
    for (int r = 0; r < 4; r++) for (int c = 0; c < 4; c++) out[c * 4 + r] = rows[r][c + 4];
    return 1;
}

// NGX wants its matrices row by row.
static void fg_by_rows(float *rows, const float *columns)
{
    for (int i = 0; i < 16; i++) rows[i] = columns[i % 4 * 4 + i / 4];
}

// Offsets in the game's scene block.
enum { SCENE_VIEW = 32, SCENE_PROJECTION = 48, SCENE_AXES = 80, SCENE_POSITION = 132, SCENE_NEAR = 144, SCENE_FAR = 145 };

// From positions around the camera to Vulkan's clip space, whose y points down and whose z starts at 0.
static void fg_to_clip(const float *scene, float *projection, float *clip)
{
    memcpy(projection, scene + SCENE_PROJECTION, 16 * sizeof(float));
    projection[8] = projection[9] = 0; // no jitter
    for (float *column = projection; column < projection + 16; column += 4) {
        column[1] = -column[1];
        column[2] = (column[2] + column[3]) / 2;
    }
    fg_mul(clip, projection, scene + SCENE_VIEW);
}

void fg_camera_of(const float *scene, const float *previous, int width, int height)
{
    struct FgCamera *camera = &fg_camera;
    float projection[16], unused[16], now[16], before[16], inverse[16];
    camera->valid = 0;
    fg_to_clip(scene, projection, now);
    fg_to_clip(previous, unused, before);
    // Both are around their own camera: what is at p now was at p + (now - before) then.
    const float *here = scene + SCENE_POSITION, *there = previous + SCENE_POSITION;
    for (int row = 0; row < 4; row++)
        before[12 + row] += before[row] * (here[0] - there[0]) + before[4 + row] * (here[1] - there[1]) + before[8 + row] * (here[2] - there[2]);

    if (!fg_invert(inverse, projection)) return;
    fg_by_rows(camera->viewToClip, projection);
    fg_by_rows(camera->clipToView, inverse);
    if (!fg_invert(inverse, now)) return;
    fg_mul(camera->toPrevious, before, inverse);
    fg_by_rows(camera->clipToPrevious, camera->toPrevious);
    if (!fg_invert(inverse, camera->toPrevious)) return;
    fg_by_rows(camera->previousToClip, inverse);
    for (int i = 0; i < 16; i++) camera->lens[i] = i % 5 == 0; // the lens does not bend anything

    memcpy(camera->position, here, sizeof camera->position);
    memcpy(camera->axes, scene + SCENE_AXES, sizeof camera->axes);
    camera->near = scene[SCENE_NEAR];
    camera->far = scene[SCENE_FAR];
    camera->aspect = (float)width / (float)height;
    camera->fov = 2 * atanf(1 / fabsf(projection[5]));
    camera->valid = isfinite(camera->near) && camera->near > 0 && camera->far > camera->near;
}
