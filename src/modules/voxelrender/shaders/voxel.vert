// attributes from the VAOs (see VoxelVertex.h)
layout (location = 0) in vec3 a_pos;
layout (location = 1) in uvec2 a_info;
layout (location = 2) in uvec2 a_info2;
out float v_ambientocclusion;

#include "_sharedvert.glsl"
#include "_shared.glsl"

void main(void) {
	uint a_ao = (a_info[0] & 3u);
	uint a_flags = ((a_info[0] & ~3u) >> 2u);
	uint a_colorindex = a_info[1];
	uint a_normalindex = a_info2[0];
	vec4 pos = getModelMatrix() * vec4(a_pos, 1.0);
	v_pos = a_pos;
	writeNormalMatrix();

	int materialColorIndex = int(a_colorindex);
	vec4 materialColor = u_materialcolor[materialColorIndex];
	vec4 glowColor = u_glowcolor[materialColorIndex];

	int normalIndex = int(a_normalindex);
	vec4 normal = u_normals[normalIndex];
	v_normal = (normalIndex > 0) ? normalize(v_nm0 * normal.x + v_nm1 * normal.y + v_nm2 * normal.z) : normal.xyz;
	v_flags = 0u;

	if (u_vertrenderoutline != 0) {
		v_flags |= FLAGOUTLINE;
		if ((a_flags & FLAGOUTLINE) != 0u) {
			v_flags |= FLAGOUTLINEPULSE;
		}
	} else {
		if ((a_flags & FLAGOUTLINE) != 0u) {
			v_flags |= FLAGOUTLINE;
		}
	}

	if (normalIndex > 0) { // NO_NORMAL
		v_flags |= FLAGHASNORMALPALETTECOLOR;
		if (u_shownormals != 0) {
			// Map the normal components back to [0, 1] range
			float rf = (normal.x + 1.0) / 2.0;
			float gf = (normal.y + 1.0) / 2.0;
			float bf = (normal.z + 1.0) / 2.0;
			materialColor = vec4(rf, gf, bf, materialColor.a);
		}
	}

	if (getGrayFlag() != 0) {
		glowColor = vec4(0.0);
		float gray = (0.21 * materialColor.r + 0.72 * materialColor.g + 0.07 * materialColor.b) / 3.0;
		v_color = vec4(gray, gray, gray, materialColor.a);
	} else if (getLockedFlag() != 0) {
		// blue tint: reduce red/green to visually distinguish locked nodes
		const float lockedTintR = 0.6;
		const float lockedTintG = 0.8;
		const float lockedTintB = 1.0;
		v_color = vec4(materialColor.r * lockedTintR, materialColor.g * lockedTintG, materialColor.b * lockedTintB, materialColor.a);
	} else {
		v_color = materialColor;
	}
	v_color.a *= getOpacity();
	v_glow = glowColor;
	v_ambientocclusion = aovalues[a_ao];

	v_lightspacepos = pos.xyz;

	gl_Position = u_viewprojection * pos;
}
