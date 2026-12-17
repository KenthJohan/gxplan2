#version 450

layout(location = 0) in vec2 position;
layout(location = 1) in vec3 color;
layout(location = 0) out vec3 vertex_color;
layout(set = 0, binding = 0, std140) readonly buffer TransformTable {
    mat4 models[];
};
struct InstanceIndex {
    uint index;
    uint padding0;
    uint padding1;
    uint padding2;
};
layout(set = 0, binding = 1, std140) readonly buffer InstanceIndexTable {
    InstanceIndex indices[];
};
layout(set = 1, binding = 0, std140) uniform TransformIndex {
    uint index;
} transform;

void main() {
    uint modelIndex = indices[transform.index + uint(gl_InstanceIndex)].index;
    gl_Position = models[modelIndex] * vec4(position, 0.0, 1.0);
    vertex_color = color;
}
