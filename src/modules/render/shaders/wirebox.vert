#ifdef VULKAN
#define WIREBOXVERTEXINDEX gl_VertexIndex
#else
#define WIREBOXVERTEXINDEX gl_VertexID
#endif

layout(location = 0) in vec3 a_origin;
layout(location = 1) in vec3 a_axisx;
layout(location = 2) in vec3 a_axisy;
layout(location = 3) in vec3 a_axisz;
layout(location = 4) in vec4 a_color;

layout(std140, binding = 0) uniform u_vert {
	mat4 u_viewprojection;
	vec4 u_viewport;
};

out vec4 v_color;
noperspective out float v_edge;
noperspective out float v_half;

#include "_linequad.glsl"

const ivec2 edges[12] = ivec2[12](
	ivec2(0, 1), ivec2(1, 3), ivec2(3, 2), ivec2(2, 0),
	ivec2(4, 5), ivec2(5, 7), ivec2(7, 6), ivec2(6, 4),
	ivec2(0, 4), ivec2(2, 6), ivec2(1, 5), ivec2(3, 7)
);

vec4 cornerPosition(int corner) {
	vec3 position = a_origin +
		((corner & 2) != 0 ? a_axisx : -a_axisx) +
		((corner & 1) != 0 ? -a_axisy : a_axisy) +
		((corner & 4) != 0 ? -a_axisz : a_axisz);
	return u_viewprojection * vec4(position, 1.0);
}

void main() {
	ivec2 edge = edges[WIREBOXVERTEXINDEX / 4];
	vec4 clip0 = cornerPosition(edge.x);
	vec4 clip1 = cornerPosition(edge.y);
	gl_Position = lineQuad(clip0, clip1, float(WIREBOXVERTEXINDEX % 4), u_viewport.xyz, v_edge, v_half);
	v_color = a_color;
}
