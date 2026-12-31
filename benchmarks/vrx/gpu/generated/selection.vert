#version 450
layout(location=0) in vec2 vertex;
layout(location=0) flat out uvec3 observed;
layout(set=0,binding=0,std430) readonly buffer Objects { mat4 objects[]; };
layout(set=0,binding=1,std430) readonly buffer Records { uvec4 records[]; };
layout(set=1,binding=0) uniform Base { uint base; };
void main() {
    uvec4 ref = records[base + gl_InstanceIndex];
    mat4 object = objects[ref.x / 64];
    // The fractional y tag travels with the actual vertex. The cyclic
    // index permutation changes the first (provoking) vertex independently.
    observed = uvec3(uint(object[1].x), uint(fract(vertex.y) != 0), gl_VertexIndex % 3);
    float view = ref.y >= 1000000 ? 1 : 0;
    gl_Position = vec4(vertex * object[0].xy + object[3].xy + vec2(0,view-.5),0,1);
}
