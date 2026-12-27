#include "_rayhit.glsl"
#include "_world.glsl"

layout(binding = 7) uniform sampler2D u_opaquedepth;
layout(binding = 8) uniform sampler2D u_opaquecolor;

vec3 reflectedLight(vec3 pos, vec3 ray, mat3 normalMatrix, vec3 sky) {
	vec3 local = transpose(normalMatrix) * ray / u_step;
	vec4 start = u_project[v_instance] * vec4(pos, 1.0);
	vec4 stepClip = u_project[v_instance] * vec4(local, 0.0);
	ivec2 size = textureSize(u_opaquedepth, 0);
	float previous = 0.0;
	for (int i = 1; i <= 16; ++i) {
		float distanceAlongRay = float(i * i) * 0.125;
		vec4 clip = start + stepClip * distanceAlongRay;
		if (clip.w <= 0.0) {
			break;
		}
		vec3 ndc = clip.xyz / clip.w;
		vec2 uv = ndc.xy * 0.5 + 0.5;
#ifdef CLIPORIGINUPPERLEFT
		uv.y = 1.0 - uv.y;
#endif
		if (any(lessThan(uv, vec2(0.0))) || any(greaterThanEqual(uv, vec2(1.0)))) {
			break;
		}
		ivec2 pixel = ivec2(uv * vec2(size));
		float depth = texelFetch(u_opaquedepth, pixel, 0).r;
#ifndef CLIPDEPTHZ0TO1
		depth = depth * 2.0 - 1.0;
#endif
		if (ndc.z >= depth && depth < 1.0) {
			vec4 samplePos = u_unproject[v_instance] * vec4(ndc.xy, depth, 1.0);
			vec3 delta = samplePos.xyz / samplePos.w - pos - local * distanceAlongRay;
			float gap = length(mat3(u_models[v_instance]) * delta * u_step);
			if (gap < distanceAlongRay - previous + 0.25) {
				vec2 edge = min(uv, 1.0 - uv);
				float fade = smoothstep(0.0, 0.05, min(edge.x, edge.y)) * (1.0 - smoothstep(24.0, 32.0, distanceAlongRay));
				return mix(sky, texelFetch(u_opaquecolor, pixel, 0).rgb, fade);
			}
			break;
		}
		previous = distanceAlongRay;
	}
	vec3 hit, face;
	uint voxel = traceWorld(v_lightspacepos + rayNormal * 0.55, ray, 48, hit, face);
	if (voxel != 0u) {
		return sqrt(secondaryRadiance(voxel, hit, face));
	}
	return sky;
}

const int OitPass = 1;
const int SortedPass = 2;

float opaqueDepth;
float nearestDepth = 2.0;
vec4 accum = vec4(0.0);
vec4 glow = vec4(0.0);

bool acceptVoxel(vec3 origin, vec3 dir, ivec3 cell, uint index, bool insideMedium, inout float dist) {
	if (index == 0u) {
		return false;
	}
	bool solid = (index & Opaque) != 0u;
	if (solid && u_options[v_instance].x >= 1.0 - 1e-5) {
		return true;
	}
	vec3 face = faceNormal(origin, dir, cell);
	// Only front-facing boundaries contribute. Adjacent voxels form one layer.
	uint mask = index & (Opaque | Transparent);
	vec3 pos = origin + dir * dist;
	if (occupied(cell + ivec3(face), mask)) {
		// At an edge the chosen axis can be interior to a continuous pane. Check the other entry planes.
		vec3 entry = vec3(cell) + vec3(lessThan(dir, vec3(0.0)));
		vec3 delta = abs((pos - entry) / dir);
		vec3 candidate = -sign(dir);
		if (delta.x < 0.0001 && !occupied(cell + ivec3(int(candidate.x), 0, 0), mask)) {
			face = vec3(candidate.x, 0.0, 0.0);
		} else if (delta.y < 0.0001 && !occupied(cell + ivec3(0, int(candidate.y), 0), mask)) {
			face = vec3(0.0, candidate.y, 0.0);
		} else if (delta.z < 0.0001 && !occupied(cell + ivec3(0, 0, int(candidate.z)), mask)) {
			face = vec3(0.0, 0.0, candidate.z);
		} else {
			return false;
		}
	}
	if (clippedFace(origin, cell, face, mask)) {
		return false;
	}
	float z = hitDepth(pos);
	if (z > opaqueDepth) {
		return true;
	}
	mat3 nm;
	vec4 color = shadeHit(pos, dir, dist, cell, index, face, u_binary != 0 && !solid ? Transparent : Opaque, nm);
	if (color.a < 1e-4) {
		return false;
	}
	if (!solid && u_options[v_instance].w > 0.0 && nearestDepth > 1.0) {
		vec3 incoming = normalize(mat3(u_models[v_instance]) * dir);
		vec3 reflected = reflect(incoming, rayNormal);
		float grazing = 1.0 - clamp(dot(-incoming, rayNormal), 0.0, 1.0);
		float fresnel = 0.04 + 0.96 * pow(grazing, 5.0);
		vec3 sky = u_ambientcolor * mix(0.4, 1.0, max(0.0, reflected.y));
		vec3 radiance = reflectedLight(pos, reflected, nm, sky);
		float alpha = mix(color.a, 1.0, fresnel);
		color.rgb = mix(color.rgb, radiance, fresnel / alpha);
		color.a = alpha;
	}
	nearestDepth = min(nearestDepth, z);
	if (u_pass == OitPass) {
		vec4 contribution, reveal;
		oitContribution(color, z, contribution, reveal);
		accum += contribution;
		glow += reveal;
	} else {
		float weight = (1.0 - accum.a) * color.a;
		accum += vec4(color.rgb, 1.0) * weight;
		glow += (1.0 - glow.a) * vec4(v_glow.rgb * v_glow.a, v_glow.a);
	}
	return false;
}

#include "_traverse.glsl"

void main() {
	opaqueDepth = texelFetch(u_opaquedepth, ivec2(gl_FragCoord.xy), 0).r;
	vec3 origin, dir;
	float maxDist, dist;
	primaryRay(origin, dir, maxDist);
	ivec3 cell;
	uint index;
	traceVoxelsDda(origin, dir, maxDist, false, dist, cell, index);
	if (nearestDepth > 1.0) {
		discard;
	}
	gl_FragDepth = nearestDepth;
	if (u_pass == SortedPass) {
		accum.rgb /= max(accum.a, 1e-5);
		glow.rgb /= max(glow.a, 1e-5);
	}
	o_color = accum;
	o_glow = glow;
}
