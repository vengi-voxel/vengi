layout(location = 0) in vec4 a_start;
layout(location = 1) in vec4 a_end;
layout(location = 2) in vec4 a_color;

layout(std140, binding = 0) uniform u_vert {
	mat4 u_viewprojection;
	mat4 u_model;
	// xy = viewport in pixels, z = line width in pixels
	vec4 u_viewport;
};

out vec4 v_color;
noperspective out float v_edge;
noperspective out float v_half;

#include "_linequad.glsl"

void main() {
	vec4 clip0 = u_viewprojection * (u_model * vec4(a_start.xyz, 1.0));
	vec4 clip1 = u_viewprojection * (u_model * vec4(a_end.xyz, 1.0));
	gl_Position = lineQuad(clip0, clip1, a_start.w, u_viewport.xyz, v_edge, v_half);
	v_color = a_color;
}
