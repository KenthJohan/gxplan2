#version 450

layout(location = 0) in vec2 position;
layout(location = 1) in vec3 color;
layout(location = 2) in vec2 projection;
layout(location = 0) out vec3 vertex_color;
layout(set = 0, binding = 0, std430) readonly buffer Asteroids { vec4 bodies[]; };
layout(set = 0, binding = 1, std430) readonly buffer Records { uvec4 records[]; };
layout(set = 1, binding = 0, std140) uniform Base { uint base; };

void main() {
    uint address = records[base + gl_InstanceIndex].x;
    vec4 body = bodies[address / 16u];
    // Round the projected columns separately, as in the CPU matrix control.
    precise vec2 x = projection * body.zw;
    precise vec2 y = projection * vec2(-body.w, body.z);
    precise vec2 center = projection * body.xy;
    gl_Position = vec4(x * position.x + y * position.y + center, 0.0, 1.0);
    vertex_color = color;
}
