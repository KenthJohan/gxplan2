#version 450
// The signature belongs to the instance. Interpolation can perturb the
// half-way UNORM value at edit 63 even when all three vertices agree.
layout(location=0) flat in float valid;
layout(location=0) out vec4 color;
layout(set=2,binding=0) uniform sampler2D first;
layout(set=2,binding=1) uniform sampler2D second;
void main() {
    color = vec4(texture(first,vec2(.5)).r,valid,texture(second,vec2(.5)).b,1);
}
