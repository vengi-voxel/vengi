vec4 calcColor(void) {
	// Shadows follow the geometric face even when the palette supplies a shading normal.
	vec3 receiverNormal = cubicWorldNormal(v_pos);
	vec3 normal = (v_flags & FLAGHASNORMALPALETTECOLOR) != 0u ? v_normal : receiverNormal;
	vec3 shaded = shadeLit(normal, v_color.rgb, v_ambientocclusion, receiverNormal);
	vec3 color = checkerBoardColor(normal, v_pos, shaded);
	vec4 ocolor = vec4(color, v_color.a);
	if ((v_flags & FLAGOUTLINE) != 0u) {
		if (u_renderoutline != 0) {
			if ((v_flags & FLAGOUTLINEPULSE) != 0u) {
				ocolor.rgb = mix(ocolor.rgb, u_selectiontint.rgb, u_selectiontint.a);
				float pulse = 0.5 + 0.5 * sin(float(u_timemillis) * 0.005);
				return outline(v_pos, ocolor, normal, pulse);
			}
			return outline(v_pos, ocolor, normal, 1.0);
		}
		ocolor.rgb = mix(ocolor.rgb, u_selectiontint.rgb, u_selectiontint.a);
		return outline(v_pos, ocolor, normal, 1.0);
	}
	return ocolor;
}
