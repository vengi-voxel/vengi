in vec3 v_pos;
in vec3 v_normal;
in vec4 v_color;
in vec4 v_glow;
in float v_ambientocclusion;
flat in uint v_flags;
#include "_shared.glsl"
#define CUBICSHADOWRECEIVER
#include "_sharedfrag.glsl"

#include "_voxelcolor.glsl"

void main(void) {
	vec4 color = calcColor();
	color.rgb = pow(color.rgb, vec3(1.0 / u_gamma));
	writeOIT(color);
}
