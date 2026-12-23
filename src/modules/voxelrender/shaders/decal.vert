layout(location = 0) in vec2 a_pos;
layout(std140, binding = 2) uniform u_vert {
	mat4 u_projector;
};

out vec2 v_ndc;

void main() {
	// Restrict depth sampling to the screen bounds of the oriented projector box.
	vec2 lo = vec2(1.0), hi = vec2(-1.0);
	for (int i = 0; i < 8; ++i) {
		vec3 corner = vec3(i & 1, (i >> 1) & 1, (i >> 2) & 1) - 0.5;
		vec4 clip = u_projector * vec4(corner, 1.0);
		vec2 p = clip.xy / max(clip.w, 0.00001);
		lo = min(lo, p);
		hi = max(hi, p);
	}
	v_ndc = clamp(mix(lo, hi, a_pos * 0.5 + 0.5), -1.0, 1.0);
	gl_Position = vec4(v_ndc, 0.0, 1.0);
}
