vec4 position(uint tile, uint vertex) {
    uvec2 pixel = 4*uvec2(tile % 64, tile / 64) + uvec2(vertex % 5, vertex / 5);
    return vec4(vec2(pixel)/128.0 - 1.0, 0, 1);
}
