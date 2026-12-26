// attributes from the VAOs (see VoxelVertex.h)
layout (location = 0) in vec3 a_pos;
layout (location = 1) in uvec2 a_info;
layout (location = 2) in uvec2 a_info2;
out float v_ambientocclusion;

#include "_sharedvert.glsl"
#include "_shared.glsl"
#include "_voxelmaterial.glsl"

void main(void) {
	uint a_ao = (a_info[0] & 3u);
	uint a_flags = ((a_info[0] & ~3u) >> 2u);
	uint a_colorindex = a_info[1];
	uint a_normalindex = a_info2[0];
	vec4 pos = getModelMatrix() * vec4(a_pos, 1.0);
	v_pos = a_pos;
	writeNormalMatrix();

	voxelMaterial(a_colorindex, a_normalindex, a_flags, mat3(v_nm0, v_nm1, v_nm2), getGrayFlag(), getLockedFlag(),
				  getOpacity(), v_color, v_glow, v_normal, v_flags);
	v_ambientocclusion = aovalues[a_ao];
	v_lightspacepos = pos.xyz;

	gl_Position = u_viewprojection * pos;
}
