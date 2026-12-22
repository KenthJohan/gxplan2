$input a_position, a_color0
$output v_color0

#include <bgfx_compute.sh>

BUFFER_RO(models, vec4, 0);
BUFFER_RO(records, uvec4, 1);
uniform vec4 u_base;

void main()
{
    uint i = records[uint(u_base.x) + uint(gl_InstanceID)].x / 16u;
    gl_Position = models[i] * a_position.x + models[i+1u] * a_position.y + models[i+3u];
    v_color0 = a_color0;
}
