#version 450

layout(location = 0) in vec2 position;
layout(location = 1) in vec3 color;
layout(location = 0) out vec3 vertex_color;
layout(set = 0, binding = 0, std140) readonly buffer TransformTable {
    mat4 models[];
};
struct InstanceIndex {
    uint byteOffset;
    uint padding0;
    uint padding1;
    uint padding2;
};
layout(set = 0, binding = 1, std140) readonly buffer InstanceIndexTable {
    InstanceIndex indices[];
};
#ifdef PUSH_BASE
layout(push_constant) uniform TransformIndex {
#else
layout(set = 1, binding = 0, std140) uniform TransformIndex {
#endif
    uint index;
} transform;

void main() {
    uint modelIndex = indices[transform.index + uint(gl_InstanceIndex)].byteOffset / 64u;
#ifdef AFFINE_XY
    mat4 m = models[modelIndex];
    gl_Position = m[0] * position.x + m[1] * position.y + m[3];
#else
    gl_Position = models[modelIndex] * vec4(position, 0.0, 1.0);
#endif
    vertex_color = color;
}
