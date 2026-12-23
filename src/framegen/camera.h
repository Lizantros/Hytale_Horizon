// What the generator is told about the camera, from the scenes of two frames.
#pragma once

extern struct FgCamera {
    int valid;
    float toPrevious[16]; // column by column, for OpenGL; the others row by row, for NGX
    float viewToClip[16], clipToView[16], lens[16], clipToPrevious[16], previousToClip[16];
    float position[3], axes[12], near, far, fov, aspect;
} fg_camera;

void fg_camera_of(const float *scene, const float *previous, int width, int height);
