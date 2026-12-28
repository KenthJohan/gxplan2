#version 450

layout(location = 0) in vec2 position;
layout(location = 0) out vec2 view_position;
layout(location = 1) out vec4 color;

struct Rectangle {
    vec4 basis;
    vec2 center;
    vec2 size;
    vec4 color;
    vec4 viewport;
};

layout(set = 0, binding = 0, std140) readonly buffer Rectangles {
    Rectangle rectangles[];
};
layout(set = 0, binding = 1, std140) readonly buffer InstanceIndices {
    uvec4 indices[];
};
layout(set = 1, binding = 0, std140) uniform Draw {
    uint base;
};

void main() {
    uint byte_offset = indices[base + uint(gl_InstanceIndex)].x;
    Rectangle rect = rectangles[byte_offset / 64u];
    mat2 basis = mat2(rect.basis.xy, rect.basis.zw);
    view_position = rect.center + basis * (position * rect.size);
    gl_Position = vec4(view_position * rect.viewport.xy + rect.viewport.zw, 0.0, 1.0);
    color = rect.color;
}
