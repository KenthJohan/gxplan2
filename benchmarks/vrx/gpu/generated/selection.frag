#version 450
layout(constant_id=0) const uint pipeline = 0;
layout(location=0) flat in uvec3 observed;
layout(location=0) out vec4 color;
void main() {
    uint tag = pipeline + 2 * observed.y + 4 * observed.z;
    color = vec4(observed.x & 255, observed.x >> 8, tag, 255) / 255.0;
}
