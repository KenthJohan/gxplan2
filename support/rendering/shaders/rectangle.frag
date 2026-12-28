#version 450

layout(location = 0) in vec2 view_position;
layout(location = 1) in vec4 color;
layout(location = 0) out vec4 output_color;

void main() {
    if (any(greaterThan(abs(view_position), vec2(1.0))))
        discard;
    output_color = color;
}
