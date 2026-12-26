#include "_lighting.glsl"
#include "_scenelights.glsl"
layout(binding = 0) uniform sampler2D u_depth;
layout(binding = 2) uniform sampler2DArrayShadow u_shadowmaptex;
layout(binding = 4) uniform sampler2D u_history;
layout(binding = 5) uniform sampler2D u_scene;
layout(std140, binding = 3) uniform u_trace {
	mat4 u_unproject;
	mat4 u_previous;
	vec4 u_previousview;
	ivec3 u_worldlower;
	int u_phase;
	ivec3 u_changedmin;
	ivec3 u_changedmax;
};
#include "_raydepth.glsl"
#include "_world.glsl"
layout(location = 0) out vec4 o_light;

vec3 sunlightInAir(vec3 point, float depth, float jitter) {
	if (u_shadowmap == 0 || u_sceneShadowLight < 0) {
		return vec3(0.0);
	}
	vec3 dir = u_cameradir.w != 0.0 ? u_cameradir.xyz : normalize(point - u_camerapos.xyz);
	float span = clamp(depth, 0.0, 60.0);
	float lit = 0.0;
	for (int i = 0; i < 6; ++i) {
		vec3 samplePoint = point - dir * ((float(i) + jitter) * span / 6.0);
		int layer = shadowCascade(samplePoint);
		vec3 uv = calculateShadowUVZ(vec4(samplePoint, 1.0), layer);
		lit += textureGrad(u_shadowmaptex, vec4(uv.xy, layer, uv.z), vec2(0.0), vec2(0.0));
	}
	vec3 radiance = u_sceneLightData[3 * u_sceneShadowLight + 2].rgb;
	float phase = 0.35 + pow(max(0.0, dot(dir, u_lightdir)), 4.0);
	return radiance * phase * lit * (0.002 / 6.0) * span;
}

void main() {
	ivec2 size = textureSize(u_depth, 0);
	ivec2 pixel = ivec2(gl_FragCoord.xy) * 2;
	float z = texelFetch(u_depth, pixel, 0).r;
	o_light = vec4(0.0);
	if (z >= 1.0) {
		return;
	}
	vec2 scale = 2.0 / vec2(size);
	vec3 point = unproject(pixel, z, scale);
	float viewDepth = dot(point - u_camerapos.xyz, u_cameradir.xyz);
	vec3 dx = tangentAt(pixel, ivec2(1, 0), size - 1, scale, point);
	vec3 dy = tangentAt(pixel, ivec2(0, 1), size - 1, scale, point);
	vec3 normal = cross(dx, dy);
	if (dot(normal, normal) < 1e-20) {
		return;
	}
	normal = normalize(normal);
#ifdef CLIPORIGINUPPERLEFT
	normal = -normal;
#endif
	// Only discard history within one bounce of modified world tiles.
	bool changed = all(greaterThanEqual(point, vec3(u_changedmin) - 13.0)) &&
				   all(lessThan(point, vec3(u_changedmax) + 13.0));
	float randomValue = fract(52.982 * fract(dot(gl_FragCoord.xy, vec2(0.06711, 0.00584))) + float(changed ? 0 : u_phase) * 0.618034);
	vec3 axis = abs(normal.y) > 0.9 ? vec3(1,0,0) : vec3(0,1,0);
	vec3 tangent = normalize(cross(normal, axis));
	vec3 bitangent = cross(normal, tangent);
	vec3 incoming = vec3(0.0);
	for (int i = 0; i < 3; ++i) {
		float angle = (randomValue + float(i) / 3.0) * 6.283185;
		float r = sqrt((float(i) + 0.5) / 3.0);
		vec3 ray = normal * sqrt(1.0 - r*r) + r * (tangent * cos(angle) + bitangent * sin(angle));
		vec3 hit, face;
		uint voxel = traceWorld(point + normal * 0.55, ray, 15, hit, face);
		if (voxel != 0u) {
			incoming += secondaryRadiance(voxel, hit, face) * (1.0 - smoothstep(6.0, 12.0, length(hit - point)));
		}
	}
	vec3 albedo = texelFetch(u_scene, pixel, 0).rgb;
	vec3 result = min(vec3(0.35), albedo * incoming * (0.45 / 3.0)) + sunlightInAir(point, viewDepth, randomValue);
	// Reject disocclusions in the previous camera's linear depth range.
	if (u_phase > 0 && !changed) {
		vec4 clip = u_previous * vec4(point, 1.0);
		vec2 uv = clip.xy / max(clip.w, 1e-6) * 0.5 + 0.5;
#ifdef CLIPORIGINUPPERLEFT
		uv.y = 1.0 - uv.y;
#endif
		if (clip.w > 0.0 && all(greaterThanEqual(uv,vec2(0.0))) && all(lessThan(uv,vec2(1.0)))) {
			vec4 last = texelFetch(u_history, ivec2(uv * vec2(textureSize(u_history, 0))), 0);
			if (abs(last.a - dot(u_previousview, vec4(point,1.0))) < 0.12) {
				result = mix(result, clamp(last.rgb, result - 0.12, result + 0.12), 0.84);
			}
		}
	}
	o_light = vec4(result, viewDepth);
}
