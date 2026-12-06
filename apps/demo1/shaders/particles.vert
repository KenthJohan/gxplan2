#version 450

layout(location = 0) in vec2 position;
layout(location = 1) in vec3 color;
layout(location = 0) out vec3 vertex_color;
layout(set = 1, binding = 0) uniform Emitter {
    vec4 position;
} emitter;

void main() {
    uint instance = uint(gl_InstanceIndex);
    vec2 grid = vec2(float(instance % 8u), float(instance / 8u)) - vec2(3.5, 1.5);
    vec2 offset = emitter.position.xy + grid * 0.14;
    gl_Position = vec4(position * 0.055 + offset, 0.0, 1.0);
    vertex_color = color;
}
