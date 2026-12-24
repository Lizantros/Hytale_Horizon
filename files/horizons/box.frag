#version 420 core
#extension GL_ARB_shader_storage_buffer_object : require
#extension GL_ARB_shading_language_420pack : require
// Only where the box is not hidden: switches on the commands of its node.
layout(early_fragment_tests) in;
layout(std430,binding=2) buffer Commands { uint command[]; }; // 5 numbers each, the second is how often it is drawn
flat in ivec2 commands;
void main() {
    if (command[commands.x*5+1] == 1u) return; // reading is cheaper
    for (int i = 0; i < commands.y; i++) command[(commands.x+i)*5+1] = 1u;
}
