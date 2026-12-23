#version 410 core
#extension GL_ARB_explicit_uniform_location : require
// Opens the depth of the distant terrain, closed at first, wherever the scene shows the sky, and
// from where the game's terrain begins to turn into the distant one.
layout(location=0) uniform sampler2D sceneDepth; // view distance over the far plane, 1 for the sky
layout(location=1) uniform mat4 inverseVP;
layout(location=5) uniform vec3 ahead;
layout(location=6) uniform vec2 farAndFade;
// Where the game's terrain ends, in each direction around the camera.
layout(location=8) uniform float edge[32];
float edgeTowards(vec2 way) {
    float sector = atan(way.y,way.x)*(32.0/6.28318531)+31.5;
    int first = int(floor(sector));
    return mix(edge[first&31],edge[(first+1)&31],fract(sector));
}
void main() {
    float depth = texelFetch(sceneDepth,ivec2(gl_FragCoord.xy),0).r;
    gl_FragDepth = 1.0;
    if (depth >= 1.0) return;
    vec4 point = inverseVP*vec4(gl_FragCoord.xy/vec2(textureSize(sceneDepth,0))*2.0-1.0,0.5,1.0);
    vec3 ray = point.xyz/point.w;
    ray *= depth*farAndFade.x/max(dot(ray,normalize(ahead)),0.0001);
    float end = edgeTowards(ray.xz);
    if (!(length(ray.xz) > min(end*farAndFade.y,end-48.0))) discard;
}
