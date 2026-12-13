#version 450

layout(location = 0) in vec2 uv;
layout(location = 0) out vec4 output_color;
layout(set = 2, binding = 0) uniform sampler2D source_texture;

void main() {
    output_color = texture(source_texture, uv);
}
