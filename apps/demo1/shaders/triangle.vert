#version 450

layout(location = 0) in vec2 position;
layout(location = 1) in vec3 color;
layout(location = 0) out vec3 vertex_color;
layout(set = 1, binding = 0, std140) uniform Transform {
    mat4 model;
} transform;

void main() {
    gl_Position = transform.model * vec4(position, 0.0, 1.0);
    vertex_color = color;
}
