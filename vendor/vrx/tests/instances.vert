#version 450
layout(location=0) in vec2 vertex;
layout(location=0) out float valid;
layout(set=0,binding=0,std430) readonly buffer Payloads { uint data[]; };
layout(set=0,binding=1,std140) readonly buffer References { uvec4 records[]; };
layout(set=1,binding=0) uniform Base { uint base; };

void main() {
    vec2 points[] = vec2[](vec2(-.3,-.18),vec2(.3,-.18),vec2(0,.18));
    uint row = uint(vertex.y);
    uint widths[] = uint[](4, 12, 16, 20);
    uint local = uint(gl_InstanceIndex);
    uvec4 ref = records[base + local];
    bool ok = ref.yzw == uvec3(row+10, local, 0);
    for (uint i = 0; i < widths[row]; ++i)
        ok = ok && data[ref.x / 4u + i] == 1000u * (row+1) + local * widths[row] + i;
    valid = ok ? 1 : 0;
    vec2 center = vec2(float(local) - .5, float(row)*.5 - .75);
    gl_Position = vec4(points[int(vertex.x)] + center, 0, 1);
}
