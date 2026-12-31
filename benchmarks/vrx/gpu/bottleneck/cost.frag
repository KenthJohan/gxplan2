#version 450
layout(location=0) flat in uvec4 surface;
layout(location=0) out vec4 color;

void main() {
    // Keep every iteration on the output path. Two triangular updates
    // are inverted in reverse order with exact uint32 wraparound.
    uvec2 xy=uvec2(gl_FragCoord.xy);
    uvec3 c=surface.rgb+((xy.x+xy.y+surface.w)&7u);
    uint n=ROUNDS+(surface.w&1u);
    for(uint i=0;i<n;++i) {
        c.x+=c.y*17u+i;
        c.y^=c.z+c.x;
        c.z+=c.x*c.y;
    }
    for(uint i=n;i>0;--i) {
        c.z-=c.x*c.y;
        c.y^=c.z+c.x;
        c.x-=c.y*17u+(i-1u);
    }
    color=vec4(vec3(c)/255.0,1);
}
