#version 420 core
#extension GL_ARB_explicit_uniform_location : require
#extension GL_ARB_shader_storage_buffer_object : require
#extension GL_ARB_shading_language_420pack : require
// One quad for each surfel of src/horizons/voxels.h: the face of a voxel, a tuft of leaves, or a post.
layout(std430,binding=1) readonly buffer Surfels { uvec2 surfels[]; };
layout(std430,binding=2) readonly buffer Native { uint native[]; };
// Origin in blocks, relative to the window. Then blocks for one voxel, and above these 6 bits the pixels it may cover.
layout(location=0) in ivec4 node;
layout(location=0) uniform mat4 vp;
layout(location=4) uniform vec3 eye; // relative to the window
layout(location=5) uniform ivec2 wrap; // chunk of the world at the corner of the window
flat out vec3 color;
flat out uint lamps;
flat out uint info;   // kind, 1 for lava, sky light, detail (0 for plants on the ground), two bits (see below), and from bit 18 the pixels it may cover
flat out uint seed;
layout(location=6) uniform float fade; // from this part of the way to its end the game's terrain turns into this one
layout(location=7) uniform vec3 tint; // of water, from the weather
flat out vec3 normal;
flat out float share; // of this terrain, where the game has its own
out vec2 uv;
out float viewDepth;

const vec2 corner[4] = vec2[4](vec2(0),vec2(1,0),vec2(1),vec2(0,1));
// Where the game's terrain ends, in each direction around the camera.
layout(location=8) uniform float edge[32];
float edgeTowards(vec2 way) {
    float sector = atan(way.y,way.x)*(32.0/6.28318531)+31.5;
    int first = int(floor(sector));
    return mix(edge[first&31],edge[(first+1)&31],fract(sector));
}
// The quarters of a block that a piece of a model covers, see HV_PATCH.
const ivec2 span[10] = ivec2[10](ivec2(0,1),ivec2(0,2),ivec2(0,3),ivec2(0,4),ivec2(1,2),ivec2(1,3),ivec2(1,4),ivec2(2,3),ivec2(2,4),ivec2(3,4));
void main() {
    uvec2 s = surfels[gl_VertexID>>2];
    ivec3 voxel = ivec3(s.x&31u,(s.x>>5)&31u,(s.x>>10)&31u);
    uint kind = (s.x>>15)&7u;
    int size = node.w&63;
    float scale = float(size);
    ivec3 block = node.xyz + voxel*size;
    // Where lamps shine, their light is in the lowest bits, all of them for what shines itself.
    lamps = (s.y&65536u) != 0u ? s.y&0x070707u : 0u;
    uint rgb = lamps != 0u ? (s.y&0xf8f8f8u)|0x040404u : s.y;
    color = vec3(rgb&255u,(rgb>>8)&255u,(rgb>>16)&255u)/255.0;
    // As in the game's MapChunkVS.glsl. White water got its color there, after it was recorded.
    uint effect = (s.x>>22)&31u;
    if (kind == 7u && effect == 18u) color *= mix(vec3(1),tint,0.8);
    else if (kind == 7u && effect == 20u) color = mix(color,0.88*tint,0.8);
    info = kind | ((s.x>>18)&15u)<<4 | (s.y>>24)<<8 | uint(node.w>>6)<<18;
    if (kind == 7u) info = (info&~(255u<<8)) | (s.x>>27)<<8; // its depth, see hv_depth
    if (kind == 7u && effect == 21u) info |= 8u;
    seed = uint(block.x*73856093) ^ uint(block.y*19349663) ^ uint(block.z*83492791);
    normal = vec3(0,1,0);
    uv = corner[gl_VertexID&3];
    vec3 p = vec3(block) - eye;
    // Chunks that Hytale draws in this frame, 64x64 around the camera and 32 high.
    ivec3 chunk = block>>5;
    ivec2 from = abs(chunk.xz-ivec2(floor(eye.xz/32.0)));
    bool close = max(from.x,from.y) < 32 && chunk.y >= 0 && chunk.y < 32;
    int place = ((chunk.z+wrap.y)&63)*64+((chunk.x+wrap.x)&63);
    bool hidden = close && (native[place] & (1u<<chunk.y)) != 0u;
    share = 1.0;
    vec2 way = p.xz+scale*0.5;
    // Most surfels are far from there, and need not know.
    float end = hidden || kind == 7u ? edgeTowards(way) : 0.0;
    // The game draws its water after everything else, and one sees through it to a ground that may
    // lie beyond the end of its terrain. There this water stays behind the game's, seen from above.
    bool water = kind == 7u && length(way) < end;
    // The height of the surface: 0.1 below that of the block, whatever the size of the voxel.
    float top = float(s.y>>24)/255.0*scale-0.1;
    if (hidden || water) {
        share = smoothstep(min(end*fade,end-48.0),end-24.0,length(way));
        hidden = water ? p.y+top > 0.0 : share <= 0.0;
        // Toward the end the game may have the ground of a chunk and not its water yet.
        if (water && length(way) > end*0.5 && close && (native[4096+place] & (1u<<chunk.y)) == 0u) share = 1.0;
        info |= 1u<<17;
    }
    if (kind == 6u && s.x>>22 == 1023u) {
        // As wide as what it stands for, and upright, so that those of a trunk make one.
        info |= 1u<<16;
        p += scale*0.5;
        vec2 ahead = normalize(p.xz+vec2(1e-5,0));
        normal = normalize(vec3(-ahead.x,0.5,-ahead.y));
        float across = (uv.x-0.5)*scale*max(float(s.y>>24)/255.0,0.2);
        p += vec3(-ahead.y*across,(uv.y-0.5)*scale,ahead.x*across);
    } else if (kind == 6u && (s.x>>22 == 1022u || (size == 1 && s.y>>24 <= 77u))) {
        // Plants on the ground take its light, and no more room than they cover. Like those of the game,
        // grass sinks into the ground with the distance.
        float cover = float(s.y>>24)/255.0;
        info &= ~(255u<<8);
        vec3 ahead = normalize(p+scale*0.5);
        vec3 side = normalize(vec3(-ahead.z,0.0,ahead.x)+vec3(1e-5,0,0)), up = cross(side,ahead);
        if (s.y>>24 <= 77u) p.y -= min(length(p)*0.0044,1.0);
        vec2 at = (uv-0.5)*scale*sqrt(cover);
        p += scale*vec3(0.5,0.5*sqrt(cover),0.5) + side*at.x + up*at.y;
    } else if (kind == 6u) {
        vec2 o = vec2((s.x>>22)&31u,(s.x>>27)&31u)/15.5-1.0;
        normal = vec3(o.x,1.0-abs(o.x)-abs(o.y),o.y);
        if (normal.y < 0.0) normal.xz = (1.0-abs(normal.zx))*vec2(normal.x < 0.0 ? -1.0 : 1.0,normal.z < 0.0 ? -1.0 : 1.0);
        normal = normalize(normal);
        // Turned to the camera, a little off the grid.
        vec3 shift = vec3((seed>>3)&31u,(seed>>9)&31u,(seed>>15)&31u)/31.0-0.5;
        p += scale*(0.5+0.4*shift);
        vec3 ahead = normalize(p);
        vec3 side = normalize(vec3(-ahead.z,0.0,ahead.x)+vec3(1e-5,0,0)), up = cross(side,ahead);
        vec2 at = (uv*2.0-1.0)*0.8*scale*sqrt(max(float(s.y>>24)/255.0,0.3));
        p += side*at.x + up*at.y;
    } else if (kind < 6u && size == 1 && (s.x&(1u<<22)) != 0u && s.x>>23 >= 3u) {
        int code = int(s.x>>23)-3, plane = int(s.y>>24);
        ivec2 across = span[code%10], up = span[(code/10)%10];
        uint axis = kind>>1;
        float outward = (kind&1u) == 1u ? 1.0 : -1.0;
        vec3 depth = vec3(plane%5,(plane/5)%5,plane/25)*0.25; // at the corner, and at the next along u and v
        vec3 along = vec3(0), above = vec3(0), first = vec3(0);
        int u = axis == 0u ? 2 : 0, v = axis == 1u ? 2 : 1;
        first[u] = float(across.x)*0.25;
        first[v] = float(up.x)*0.25;
        first[axis] = outward > 0.0 ? 1.0-depth.x : depth.x;
        along[u] = float(across.y-across.x)*0.25;
        above[v] = float(up.y-up.x)*0.25;
        along[axis] = (depth.x-depth.y)*outward;
        above[axis] = (depth.x-depth.z)*outward;
        normal = normalize(cross(along,above));
        if (normal[axis]*outward < 0.0) normal = -normal;
        p += first;
        hidden = hidden || dot(normal,p) > 0.0;
        // As below, for those that make a roof together.
        vec2 at = uv+(uv-0.5)*0.0004*length(p);
        p += along*at.x+above*at.y;
        info = (info&~(255u<<8)) | 85u<<8;
    } else {
        uint face = kind == 7u ? 3u : kind;
        uint axis = face>>1;
        normal = vec3(0);
        normal[axis] = (face&1u) == 1u ? 1.0 : -1.0;
        // Faces overlap by a fraction of a pixel, or pinholes show between them.
        vec2 at = uv+(uv-0.5)*0.0004*length(p)/scale;
        // Not upwards: the side of a node would show as dots in the flat ground above it.
        if (axis != 1u) at.y = min(at.y,1.0);
        vec3 local = axis == 0u ? vec3(0,at.y,at.x) : axis == 1u ? vec3(at.x,0,at.y) : vec3(at.x,at.y,0);
        local[axis] = float(face&1u);
        if (kind == 7u) local.y = top/scale;
        else {
            // The ground may lie below the top of its voxel.
            float ground = 1.0-float((s.x>>23)&255u)/255.0;
            local.y *= ground;
            hidden = hidden || ((face&1u) == 1u ? p[axis]+(axis == 1u ? ground : 1.0)*scale > 0.0 : p[axis] < 0.0);
        }
        p += local*scale;
    }
    vec4 clip = vp*vec4(p,1);
    // A separate depth target, logarithmic, extends past Hytale's far clip. The quads are too
    // small for its curve to matter inside one.
    viewDepth = clip.w;
    float depth = log2(max(clip.w,0.0)+1.0)/14.0; // 16,384 blocks
    gl_Position = hidden ? vec4(0,0,-2,1) : vec4(clip.xy,(depth*2.0-1.0)*clip.w,clip.w);
}
