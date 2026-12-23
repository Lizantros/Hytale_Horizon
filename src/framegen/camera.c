// See camera.h.
#include <math.h>
#include <string.h>
#include "framegen/camera.h"

struct FgCamera fg_camera;

static void fg_identity(float *m)
{
    memset(m, 0, 16 * sizeof(float));
    m[0] = m[5] = m[10] = m[15] = 1.0f;
}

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

static void fg_transpose_to_rowmajor(float dst[16], const float src[16])
{
    for (int r = 0; r < 4; r++)
        for (int c = 0; c < 4; c++) dst[r * 4 + c] = src[c * 4 + r];
}

void fg_camera_of(const float *scene, const float *previous, int width, int height)
{
    float projection[16], last[16], flip[16], move[16], now[16], before[16], back[16];
    fg_camera.valid = 0;
    memcpy(projection, scene + 48, sizeof projection);
    memcpy(last, previous + 48, sizeof last);
    projection[8] = projection[9] = last[8] = last[9] = 0; // no jitter
    fg_identity(flip); // OpenGL's clip space to Vulkan's
    flip[5] = -1;
    flip[10] = flip[14] = 0.5f;
    fg_mul(projection, flip, projection);
    fg_mul(last, flip, last);
    fg_mul(now, projection, scene + 32);
    fg_mul(before, last, previous + 32);
    fg_identity(move); // positions are relative to the camera
    for (int axis = 0; axis < 3; axis++) move[12 + axis] = scene[132 + axis] - previous[132 + axis];
    float toView[16], fromPrevious[16];
    if (!fg_invert(back, now) || !fg_invert(toView, projection)) return;
    fg_mul(fg_camera.toPrevious, move, back);
    fg_mul(fg_camera.toPrevious, before, fg_camera.toPrevious);
    if (!fg_invert(fromPrevious, fg_camera.toPrevious)) return;
    fg_transpose_to_rowmajor(fg_camera.viewToClip, projection);
    fg_transpose_to_rowmajor(fg_camera.clipToView, toView);
    fg_transpose_to_rowmajor(fg_camera.clipToPrevious, fg_camera.toPrevious);
    fg_transpose_to_rowmajor(fg_camera.previousToClip, fromPrevious);
    fg_identity(fg_camera.lens);
    memcpy(fg_camera.position, scene + 132, 3 * sizeof(float));
    memcpy(fg_camera.axes, scene + 80, 12 * sizeof(float));
    fg_camera.near = scene[144];
    fg_camera.far = scene[145];
    fg_camera.fov = 2 * atanf(1 / fabsf(projection[5]));
    fg_camera.aspect = (float)width / (float)height;
    fg_camera.valid = isfinite(fg_camera.near) && fg_camera.near > 0 && fg_camera.far > fg_camera.near;
}
