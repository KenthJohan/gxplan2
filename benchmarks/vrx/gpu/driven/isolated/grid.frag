#version 460
#ifdef BINDLESS
#extension GL_EXT_nonuniform_qualifier : require
layout(set=0,binding=0,std430) readonly buffer Material { uint value; } materials[64];
#else
layout(set=0,binding=0,std430) readonly buffer Material { uint words[]; };
#endif
layout(location=0) flat in uint tile;
layout(location=0) out uvec4 color;
void main() {
#ifdef BINDLESS
    uint material = materials[nonuniformEXT(tile/64)].value;
#elif defined(GROUPED)
    uint material = words[0];
#else
    uint material = words[tile];
#endif
    color = uvec4(material, tile%64, uint(gl_FragCoord.x)%4, uint(gl_FragCoord.y)%4);
}
