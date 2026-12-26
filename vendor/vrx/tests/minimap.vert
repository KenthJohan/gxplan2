#version 450
layout(location=0) in vec2 point;
layout(location=0) out float intensity;
layout(set=1,binding=0) uniform Model { mat4 model; };
void main() {
    gl_Position = vec4(point + model[3].xy,0,1);
    intensity = model[0].x;
}
