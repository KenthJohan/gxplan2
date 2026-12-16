#version 450
layout(location = 0) in vec3 vertex_color;
layout(set = 2, binding = 0) uniform sampler2D material;
layout(location = 0) out vec4 output_color;

#ifndef ALPHA
#define ALPHA 1.0
#endif

void main() {
    output_color = vec4(vertex_color.r, texture(material, vec2(0.5)).g, vertex_color.b, ALPHA);
}
