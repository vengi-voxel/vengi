layout(binding = 0) uniform sampler2D u_scene;
layout(binding = 1) uniform sampler2D u_depth;
layout(binding = 4) uniform sampler2D u_bounce;
layout(std140, binding = 3) uniform u_frag {
	mat4 u_unproject;
	vec4 u_view;
};
layout(location = 0) out vec4 o_light;
layout(location = 1) out vec4 o_glow;

#include "_raydepth.glsl"
void main() {
	o_light = vec4(0.0);
	o_glow = vec4(0.0);
	ivec2 pixel = ivec2(gl_FragCoord.xy);
	float depth = texelFetch(u_depth, pixel, 0).r;
	if (depth >= 1.0) {
		return;
	}
	ivec2 size = textureSize(u_depth, 0);
	vec2 scale = 2.0 / vec2(size);
	vec3 point = unproject(pixel, depth, scale);
	vec3 dx = tangentAt(pixel, ivec2(1, 0), size - 1, scale, point);
	vec3 dy = tangentAt(pixel, ivec2(0, 1), size - 1, scale, point);
	vec3 n = cross(dx, dy);
	if (dot(n, n) < 1e-20) {
		return;
	}
	n = normalize(n);
#ifdef CLIPORIGINUPPERLEFT
	n = -n;
#endif
	// A fixed spiral is stable on a stationary board. Limit the footprint in both world and screen space.
	float width = max(min(length(dx), length(dy)), 1e-5);
	float radius = min(3.0, 56.0 * width);
	float pixels = radius / width;
	vec2 dir = vec2(1.0, 0.0);
	vec3 loss = vec3(0.0);
	for (int i = 0; i < 16; ++i) {
		float t = (float(i) + 0.5) / 16.0;
		ivec2 q = pixel + ivec2(round(dir * (1.0 + pixels * t * t)));
		dir = mat2(-0.73737, 0.67549, -0.67549, -0.73737) * dir;
		if (any(lessThan(q, ivec2(0))) || any(greaterThanEqual(q, size))) {
			continue;
		}
		float z = texelFetch(u_depth, q, 0).r;
		if (z >= 1.0) {
			continue;
		}
		vec3 delta = unproject(q, z, scale) - point;
		float dist = max(length(delta), 1e-5);
		float cosine = max(0.0, (dot(n, delta) - 0.1 * width) / dist - 0.035);
		float weight = cosine * (1.0 - smoothstep(0.15 * radius, radius, dist));
		vec3 reflected = texelFetch(u_scene, q, 0).rgb;
		loss += weight * (1.0 - 0.85 * reflected * reflected);
	}
	// Bilateral upsampling in view space keeps light from leaking across silhouettes.
	float distanceToEye = dot(u_view, vec4(point, 1.0));
	vec2 halfPixel = gl_FragCoord.xy * 0.5 - 0.5;
	ivec2 base = ivec2(floor(halfPixel));
	vec2 fraction = fract(halfPixel);
	vec3 indirect = vec3(0.0);
	float total = 0.0;
	for (int i = 0; i < 4; ++i) {
		ivec2 corner = ivec2(i & 1, i >> 1);
		ivec2 q = clamp(base + corner, ivec2(0), textureSize(u_bounce, 0) - 1);
		vec4 tap = texelFetch(u_bounce, q, 0);
		vec2 f = mix(1.0 - fraction, fraction, vec2(corner));
		float weight = f.x * f.y * (1.0 - smoothstep(0.1, max(0.5, width * 6.0), abs(tap.a - distanceToEye)));
		indirect += tap.rgb * weight;
		total += weight;
	}
	indirect /= max(total, 0.001);
	vec3 surface = texelFetch(u_scene, pixel, 0).rgb;
	vec3 occlusion = min(vec3(0.48), loss * (1.8 / 16.0));
	float extinction = 1.0 - exp(-0.002 * clamp(distanceToEye, 0.0, 60.0));
	float attenuation = max(occlusion.r, max(occlusion.g, occlusion.b));
	vec3 scatter = (surface * (attenuation - occlusion) + indirect) * (1.0 - extinction);
	o_light = vec4(scatter, mix(attenuation, 1.0, extinction));
}
