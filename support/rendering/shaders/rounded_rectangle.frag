#version 450

layout(location = 0) in vec2 view_position;
layout(location = 1) in vec4 color;
layout(location = 2) in vec4 bounds;
layout(location = 0) out vec4 output_color;

void main() {
    float radius = 0.5 * min(bounds.z, bounds.w);
    vec2 q = abs(bounds.xy) - bounds.zw + radius;
    float d = length(max(q, vec2(0.0))) + min(max(q.x, q.y), 0.0) - radius;
    float coverage = clamp(0.5 - d / max(fwidth(d), 1e-5), 0.0, 1.0);
    if (any(greaterThan(abs(view_position), vec2(1.0))))
        discard;
    output_color = vec4(color.rgb, color.a * coverage);
}
