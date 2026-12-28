#version 450

layout(location = 0) in vec2 view_position;
layout(location = 1) in vec4 color;
layout(location = 2) in vec4 bounds;
layout(location = 0) out vec4 output_color;

void main() {
    float d = length(bounds.xy) - bounds.z;
    float coverage = clamp(0.5 - d / max(fwidth(d), 1e-5), 0.0, 1.0);
    if (any(greaterThan(abs(view_position), vec2(1.0))))
        discard;
    output_color = vec4(color.rgb, color.a * coverage);
}
