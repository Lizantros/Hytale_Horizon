#version 410 core
flat in vec3 color;
flat in uint info;
flat in uint lamps; // their light, as in the lowest bits of a surfel
flat in uint seed;
flat in vec3 normal;
flat in float share;
in vec2 uv;
in float viewDepth;
layout(location=0) out vec4 result; // albedo, surface (24 bits each, see horizonNormal in game.glsl), share, view depth

float hash(uint n) {
    n = (n^61u)^(n>>16); n *= 9u; n ^= n>>4; n *= 0x27d4eb2du; n ^= n>>15;
    return float(n&65535u)/65535.0;
}
void main() {
    uint part = info>>18;
    if (part != 0u) { // a level of detail that turns into another one: each pixel goes to one of both
        uint at = uint(64.0*fract(52.9829189*fract(dot(floor(gl_FragCoord.xy),vec2(0.06711056,0.00583715)))));
        if (at < (part&127u) || at >= part>>7) discard;
    }
    uint kind = info&7u, detail = info>>8&255u;
    vec3 rgb = color, n = normal;
    if ((info&65536u) != 0u) rgb *= 0.9+0.2*hash(seed); // a post
    else if (kind == 6u) {
        // A ragged clump of about eight leaves across, solid once it is only some pixels wide. On average it
        // is as bright as its color: what is left of it has an h of 0.6.
        vec2 p = uv*2.0-1.0;
        float pixel = max(length(dFdx(uv)),length(dFdy(uv)));
        ivec2 leaf = ivec2(floor(uv*8.0));
        float h = hash(seed+uint(leaf.x*31+leaf.y*977));
        float rough = clamp(1.6-pixel*6.0,0.0,1.0);
        if (dot(p,p) > mix(0.8,0.35+1.0*h,rough)) discard;
        bool plant = detail == 0u;
        rgb *= plant ? 0.9+0.2*h : mix(1.0,0.58+0.7*h,rough)*(0.9+0.2*hash(seed));
        if (!plant) n = normalize(n+0.5*rough*(vec3(h,hash(seed+uint(leaf.x*57+leaf.y*131)),0.5)-0.5));
    } else {
        uint face = kind == 7u ? 3u : kind;
        n = vec3(0);
        n[face>>1] = (face&1u) == 1u ? 1.0 : -1.0;
        if (kind != 7u) {
            uint quarter = uint(uv.x >= 0.5)+2u*uint(uv.y >= 0.5);
            rgb *= 1.0+0.15*(float((detail>>(quarter*2u))&3u)-1.0);
        }
    }
    uvec3 c = uvec3(clamp(rgb,0.0,1.0)*255.0+0.5);
    n /= abs(n.x)+abs(n.y)+abs(n.z);
    vec2 o = n.y >= 0.0 ? n.xz : (1.0-abs(n.zx))*vec2(n.x < 0.0 ? -1.0 : 1.0,n.z < 0.0 ? -1.0 : 1.0);
    uvec2 e = uvec2(clamp(o*0.5+0.5,0.0,1.0)*254.0+0.5); // exact for the faces
    uint albedo = c.r|c.g<<8|c.b<<16;
    if (lamps != 0u) albedo = (albedo&0xf8f8f8u)|lamps;
    bool water = kind == 7u && (info&8u) == 0u;
    result = vec4(float(albedo), float(e.x|e.y<<8|((info>>4)&15u)<<17|(water ? 1u<<16 : 0u)|(lamps != 0u ? 1u<<23 : 0u)|(kind == 6u ? 1u<<21 : 0u)|((info&131072u) != 0u ? 1u<<22 : 0u)), share, viewDepth);
}
