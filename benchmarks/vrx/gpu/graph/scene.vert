#version 450
layout(location=0) in vec2 point;
layout(location=0) out float valid;
#ifdef ARRAY
layout(set=1,binding=0) uniform Model { mat4 model; };
#else
layout(set=0,binding=0,std140) readonly buffer Matrices { mat4 models[]; };
layout(set=0,binding=1,std140) readonly buffer Records { uvec4 records[]; };
layout(set=1,binding=0) uniform Base { uint base; };
#endif
void main() {
#ifndef ARRAY
    uvec4 record = records[base + gl_InstanceIndex];
    mat4 model = models[record.x / 64u];
#endif
    gl_Position = vec4(point + model[3].xy,0,1);
    valid = model[0].x;
}
