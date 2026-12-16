#version 450
layout(location = 0) in vec3 vertex_color;
layout(location = 0) out vec4 output_color;

void main() {
    // Keep green as the visibility oracle. Every iteration contributes to RGB.
    vec3 x = fract(gl_FragCoord.xyz * vec3(0.013, 0.017, 3.1) + vertex_color);
    for (int i = 0; i < 32; ++i)
        x = fract(x.yzx * (x.zxy + 1.31) + vec3(0.11, 0.23, 0.37));
    output_color = vec4(x.r, vertex_color.g, x.b, 1.0);
}
