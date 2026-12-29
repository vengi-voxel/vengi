const float aovalues[] = float[](0.15, 0.6, 0.8, 1.0);

void voxelMaterial(uint a_colorindex, uint a_normalindex, uint a_flags, mat3 normalMatrix, int grayFlag,
				   int lockedFlag, float opacity, out vec4 v_color, out vec4 v_glow, out vec3 v_normal, out uint v_flags) {
	int materialColorIndex = int(a_colorindex);
#ifdef BVH_PALETTE
	vec4 materialColor = texelFetch(u_palettes, ivec2(materialColorIndex, paletteRow), 0);
	vec4 glowColor = texelFetch(u_palettes, ivec2(materialColorIndex + MATERIALCOLORS, paletteRow), 0);
#else
	vec4 materialColor = u_materialcolor[materialColorIndex];
	vec4 glowColor = u_glowcolor[materialColorIndex];
#endif

	int normalIndex = int(a_normalindex);
#ifdef BVH_PALETTE
	vec4 normal = texelFetch(u_palettes, ivec2(normalIndex + 2 * MATERIALCOLORS, paletteRow), 0);
#else
	vec4 normal = u_normals[normalIndex];
#endif
	v_normal = (normalIndex > 0) ? normalize(normalMatrix * normal.xyz) : normal.xyz;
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

	if (grayFlag != 0) {
		glowColor = vec4(0.0);
		float gray = (0.21 * materialColor.r + 0.72 * materialColor.g + 0.07 * materialColor.b) / 3.0;
		v_color = vec4(gray, gray, gray, materialColor.a);
	} else if (lockedFlag != 0) {
		// blue tint: reduce red/green to visually distinguish locked nodes
		const float lockedTintR = 0.6;
		const float lockedTintG = 0.8;
		const float lockedTintB = 1.0;
		v_color = vec4(materialColor.r * lockedTintR, materialColor.g * lockedTintG, materialColor.b * lockedTintB, materialColor.a);
	} else {
		v_color = materialColor;
	}
	v_color.a *= opacity;
	v_glow = glowColor;
}
