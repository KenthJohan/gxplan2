#version 450
#ifdef VERTEX
layout(location=0) in vec2 point;
layout(location=0) out vec4 color;
layout(set=0,binding=0,std430) readonly buffer Colors { vec4 colors[]; };
layout(set=0,binding=1,std430) readonly buffer References { uvec4 records[]; };
layout(set=1,binding=0) uniform Base { uint base; };
void main() {
    // Each logical sequence makes a smaller square. All preceding borders
    // must remain visible even after the compiler batches the instances.
    uvec4 record = records[base + gl_InstanceIndex];
    gl_Position = vec4(point * (1.0 - float(record.y) / 40.0), 0, 1);
    color = colors[record.x / 16u];
}
#else
layout(location=0) in vec4 color;
layout(location=0) out vec4 output_color;
void main() {
    output_color = color;
}
#endif
