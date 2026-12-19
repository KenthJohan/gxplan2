#version 450
layout(location=0) in float valid;
layout(location=0) out vec4 color;
#ifndef PLAIN
layout(set=2,binding=0) uniform sampler2D first;
layout(set=2,binding=1) uniform sampler2D second;
void main() {
    color = vec4(texture(first,vec2(.5)).r,valid,texture(second,vec2(.5)).b,1);
}
#else
void main() {
    color = vec4(0,valid,0,1);
}
#endif
