#version 450
layout(location=0) in float valid;
layout(location=0) out vec4 color;
void main() {
    color = vec4(0,valid,0,1);
}
