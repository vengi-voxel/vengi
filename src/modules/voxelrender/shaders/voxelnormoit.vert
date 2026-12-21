// shader for marching cubes weighted OIT

// attributes from the VAOs
layout (location = 0) in vec3 a_pos;
layout (location = 1) in uvec2 a_info;
layout (location = 2) in vec3 a_normal;

#include "_sharedvert.glsl"
#include "_shared.glsl"

void main(void) {
	uint a_flags = ((a_info[0] & ~3u) >> 2u);
	uint a_colorindex = a_info[1];
	vec4 pos = getModelMatrix() * vec4(a_pos, 1.0);
	v_pos = a_pos;
	writeNormalMatrix();
	v_normal = normalize(v_nm0 * a_normal.x + v_nm1 * a_normal.y + v_nm2 * a_normal.z);

	int materialColorIndex = int(a_colorindex);
	vec4 materialColor = u_materialcolor[materialColorIndex];
	vec4 glowColor = u_glowcolor[materialColorIndex];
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

	v_lightspacepos = pos.xyz;

	gl_Position = u_viewprojection * pos;
}
