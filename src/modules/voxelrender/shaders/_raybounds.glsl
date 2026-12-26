layout(location = 0) in vec2 a_pos;
layout(std140, binding = 3) uniform u_bounds {
	mat4 u_projector[8];
};
out vec2 v_ndc;
flat out int v_instance;

void main() {
#if defined(VK) || defined(VULKAN)
	v_instance = gl_InstanceIndex;
#else
	v_instance = gl_InstanceID;
#endif
	// Project the eight corners. The rectangle also covers cameras inside the box.
	vec2 lo = vec2(1.0), hi = vec2(-1.0);
	for (int i = 0; i < 8; ++i) {
		vec3 corner = vec3(i & 1, (i >> 1) & 1, (i >> 2) & 1);
		vec4 clip = u_projector[v_instance] * vec4(corner, 1.0);
		if (clip.w <= 0.0) {
			lo = vec2(-1.0);
			hi = vec2(1.0);
			break;
		}
		vec2 p = clamp(clip.xy / clip.w, -1.0, 1.0);
		lo = min(lo, p);
		hi = max(hi, p);
	}
	v_ndc = mix(lo, hi, a_pos * 0.5 + 0.5);
	gl_Position = vec4(v_ndc, 0.0, 1.0);
}
