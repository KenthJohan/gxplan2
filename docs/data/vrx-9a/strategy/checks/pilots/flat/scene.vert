#version 450
layout(location=0) in vec2 vertex;
layout(location=0) flat out float valid;
layout(set=0,binding=0,std430) readonly buffer Matrices { mat4 models[]; };
layout(set=0,binding=1,std430) readonly buffer Records { uvec4 records[]; };
layout(set=1,binding=0) uniform Base { uint base; };
void main() {
    uvec4 record = records[base + gl_InstanceIndex];
    mat4 m = models[record.x / 64u];
    gl_Position = vec4(vertex * m[0].xy + m[3].xy,0,1);
    valid = (record.y + record.z == uint(m[2].x) && record.w == 0) ? m[1].x : 0;
}
