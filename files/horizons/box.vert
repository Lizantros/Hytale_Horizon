#version 420 core
#extension GL_ARB_explicit_uniform_location : require
#extension GL_ARB_shader_storage_buffer_object : require
#extension GL_ARB_shading_language_420pack : require
// The box around a node, see src/horizons/cull.h.
struct Box { vec3 low; int first; vec3 high; int count; }; // the commands of the node
layout(std430,binding=1) readonly buffer Boxes { Box box[]; };
layout(location=0) uniform mat4 vp;
layout(location=4) uniform vec3 eye; // relative to the window
flat out ivec2 commands;
// The corners of a cube, for a strip of triangles.
const int strip[14] = int[14](3,2,6,7,4,2,0,3,1,6,5,4,1,0);
void main() {
    Box b = box[gl_InstanceID];
    vec4 clip = vec4(0);
    float nearest = 1e9;
    for (int i = 0; i < 8; i++) {
        vec3 at = mix(b.low,b.high,vec3(i&1,(i>>1)&1,(i>>2)&1))-eye;
        vec4 corner = vp*vec4(at,1);
        nearest = min(nearest,corner.w);
        if (i == strip[gl_VertexID]) clip = corner;
    }
    commands = ivec2(b.first,b.count);
    // As far as the nearest corner everywhere, as the depth of voxel.vert is not straight along a large face.
    float depth = log2(max(nearest,0.0)+1.0)/14.0;
    gl_Position = vec4(clip.xy,(depth*2.0-1.0)*clip.w,clip.w);
}
