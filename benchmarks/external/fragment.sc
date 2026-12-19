$input v_color0
#include <bgfx_shader.sh>

SAMPLER2D(material, 2);

void main()
{
    gl_FragColor = vec4(v_color0.r, texture2D(material, vec2_splat(0.5)).g, v_color0.b, 1.0);
}
