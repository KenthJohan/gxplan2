#version 450
layout(location=0) in vec2 vertex;
layout(location=0) out float valid;
layout(set=0,binding=0,std430) readonly buffer Objects { mat4 objects[]; };
layout(set=0,binding=1,std430) readonly buffer Records { uvec4 records[]; };
layout(set=1,binding=0) uniform Base { uint base; };
void main() {
    uvec4 ref = records[base + gl_InstanceIndex];
    mat4 object = objects[ref.x / 64];
    uint sequence = ref.y + ref.z;
    float view = sequence >= 1000000 ? 1 : 0;
    // Make both order and object identity observable at overlapping pixels.
    valid = ref.w == 0 && ref.z == gl_InstanceIndex ?
        float(1 + ((sequence * 17 + uint(object[1].x)) % 254)) / 255.0 : 0;
    gl_Position = vec4(vertex * object[0].xy + object[3].xy + vec2(0,view-.5),0,1);
}
