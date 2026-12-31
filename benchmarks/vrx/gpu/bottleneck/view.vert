#version 450
layout(location=0) in vec4 corner;
layout(location=0) flat out uvec4 surface;
layout(set=0,binding=0,std430) readonly buffer Objects { mat4 objects[]; };
layout(set=0,binding=1,std430) readonly buffer Records { uvec4 records[]; };
layout(set=1,binding=0) uniform Base { uint base; };
void main() {
    uvec4 ref=records[base+gl_InstanceIndex];
    mat4 tile=objects[ref.x/64];
    uint pan=ref.y-1;
    vec2 origin=vec2(pan%128,pan/128)+corner.zw;
    bool mirror=corner.x>=2;
    vec2 point=corner.xy-vec2(mirror?2:0,0);
    if(tile[1].x>0) point=1-point;
    vec2 uv=(tile[2].xy-origin+point)/vec2(64,36);
    if(mirror) uv.x=1-uv.x;
    gl_Position=vec4(2*uv.x-1,1-2*uv.y,0,1);
    surface=ref.z==gl_InstanceIndex && ref.w==0 ? uvec4(tile[0]) : uvec4(0);
}
