#version 450
layout(location = 0) in vec2 position;
layout(location = 1) in vec3 color;
layout(location = 0) out vec3 vertex_color;
layout(set = 0, binding = 0, std140) readonly buffer TransformTable {
    mat4 models[];
};
layout(set = 0, binding = 1, std140) readonly buffer InstanceIndexTable {
    uvec4 selections[];
};
layout(set = 1, binding = 0, std140) uniform TransformIndex {
    uint index;
} transform;

void main() {
    uvec4 record = selections[transform.index + uint(gl_InstanceIndex)];
    uint model = record.x / 64u;
    gl_Position = models[model] * vec4(position, 0.0, 1.0);
    // One instance per input, at the beginning of each of three storage slots.
    uint sequence = model % (uint(models.length()) / 3u);
    vertex_color = all(equal(record.yzw, uvec3(sequence, 0, 0))) ? color : vec3(0);
}
