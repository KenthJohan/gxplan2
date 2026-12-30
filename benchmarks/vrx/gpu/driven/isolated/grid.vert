#version 460
#extension GL_GOOGLE_include_directive : require
#include "grid.glsl"
layout(location=0) flat out uint tile;
void main() {
    tile = uint(gl_VertexIndex)/25;
    gl_Position = position(tile, uint(gl_VertexIndex)%25);
}
