#version 450
layout(constant_id=0) const uint pipeline = 0;
layout(location=0) flat in uvec4 observed;
layout(location=0) out vec4 color;
void main() {
    // Touch a unique diagonal pixel and exactly one common pixel per pair.
    uvec2 xy = uvec2(gl_FragCoord.xy);
    if (xy.x > xy.y || xy.y >= 24 || (xy.x != observed.y && xy.y != observed.y))
        discard;
    color = vec4(observed + uvec4(0,0,0,pipeline)) / 255.0;
}
