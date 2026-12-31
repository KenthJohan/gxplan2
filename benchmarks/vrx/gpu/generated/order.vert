#version 460
layout(location=0) in vec2 vertex;
layout(location=0) flat out uvec4 observed;
layout(set=0,binding=0,std430) readonly buffer Records { uint ids[]; };
layout(set=1,binding=0) uniform Base { uint base; };
void main() {
    // The fractional tag identifies the actual mesh and vertex bank.
    // The first vertex of the cyclic permutation identifies the index bank.
    uint tag = uint(fract(vertex.y) * 32.0);
    observed = uvec4(ids[base + gl_InstanceIndex], gl_InstanceIndex,
                     gl_VertexIndex, 8*tag + 2*gl_DrawID);
    gl_Position = vec4(floor(vertex), 0, 1);
}
