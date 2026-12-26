#version 450
layout(location=0) in vec2 vertex; // expected vertex ID, row
layout(location=0) out float valid;
#ifdef ARRAY
layout(set=1,binding=0) uniform Model { mat4 model; };
#else
layout(set=0,binding=0,std140) readonly buffer Matrices { mat4 models[]; };
layout(set=0,binding=1,std140) readonly buffer Records { uvec4 records[]; };
layout(set=1,binding=0) uniform Base { uint base; };
#endif

void main() {
    // All three vertices contribute to the center sample. Even one wrong
    // vertex ID moves the interpolated result away from one.
    vec2 points[] = vec2[](vec2(-.3,-.25),vec2(.3,-.25),vec2(0,.25));
    uint instance = uint(gl_InstanceIndex);
    bool ok = gl_VertexIndex == int(vertex.x) && instance < 2;
#ifndef ARRAY
    uvec4 record = records[base + instance];
    mat4 model = models[record.x / 64u];
    uvec3 expected = vertex.y == 1 ? uvec3(41,instance,0) : uvec3(0);
    if (vertex.y == 1 && record.y >= 42) {
        // This pair can be batched. Only the logical ID determines placement.
        instance = record.y - 42;
        expected = uvec3(record.y,0,0);
    }
    ok = ok && record.yzw == expected && model[0].x == float(instance + 1);
#endif
    valid = ok && model[1].y == 1 ? 1 : 0;
#ifdef TINT
    valid *= .5;
#endif
    vec2 center = vec2(float(instance)-.5, (vertex.y-1)*.625);
#ifdef ARRAY
    center.x += model[3].x;
#endif
    gl_Position = vec4(points[int(vertex.x)] + center, 0, 1);
}
