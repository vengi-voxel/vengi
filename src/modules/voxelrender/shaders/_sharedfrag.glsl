#include "_lighting.glsl"
#include "_scenelights.glsl"
#include "_tonemapping.glsl"

layout(location = 0) out vec4 o_color;
layout(location = 1) out vec4 o_glow;

#ifdef RAYCAST
vec3 v_lightspacepos;
vec3 cubicWorldNormal(vec3 pos) {
	return rayNormal;
}
#else
in vec3 v_lightspacepos;
#ifdef CUBICSHADOWRECEIVER
flat in vec3 v_nm0;
flat in vec3 v_nm1;
flat in vec3 v_nm2;
#endif
#endif

layout(binding = 2) uniform sampler2DArrayShadow u_shadowmaptex;

// Compare at each texel's receiver-plane depth, rather than at the fragment's depth.
float sampleShadow(in int cascade, in vec3 uv, in vec2 sampleUV, in vec2 depthGradient) {
	// Only cover floating-point error; a large normalized bias detaches shadows in wide scenes.
	float compare = uv.z + dot(sampleUV - uv.xy, depthGradient) - 0.000002;
	// Clear-depth texels must stay lit even when the receiver plane extrapolates past the far plane.
	// Cascades have discontinuous UVs; implicit texture derivatives produce seams between them.
	return textureGrad(u_shadowmaptex, vec4(sampleUV, cascade, min(compare, 1.0 - 0.000002)), vec2(0.0), vec2(0.0));
}

#if defined(BVHPALETTE) || defined(BVHRECEIVER)
float traceShadowFilter(mat3 rows, vec3 worldpos, vec3 uv, vec2 base, vec2 texel, vec2 fraction, vec2 depthGradient) {
	// Invert the orthogonal cascade axes and sample at the same four texel centers.
	vec3 stepX = rows[0] * (2.0 / dot(rows[0], rows[0]));
	vec3 stepY = rows[1] * (2.0 / dot(rows[1], rows[1]));
	vec3 stepZ = rows[2] / dot(rows[2], rows[2]);
#ifndef CLIPDEPTHZ0TO1
	stepZ *= 2.0;
#endif
#ifdef CLIPORIGINUPPERLEFT
	stepY = -stepY;
#endif
	vec3 anchor = worldpos + stepX * (base.x - uv.x) + stepY * (base.y - uv.y) - uv.z * stepZ;
	vec3 dx = stepX * texel.x;
	vec3 dy = stepY * texel.y;
	vec3 mid = anchor + 0.5 * (dx + dy);
	vec3 extent = 0.5 * (abs(dx) + abs(dy));
	vec3 inv = reciprocal(-u_lightdir);
	float depth = uv.z + dot(depthGradient, base - uv.xy) - 0.000002;
	vec2 change = depthGradient * texel;
	vec4 distances = min(depth + vec4(0.0, change.x, change.y, change.x + change.y), vec4(0.999998)) * length(stepZ);
	// Zero-length rays reproduce the white border of the depth texture.
	vec4 edges = vec4(base, 1.0 - base - texel);
	distances *= step(vec4(0.0), min(edges.xzxz, edges.yyww));
	float farthest = max(max(distances.x, distances.y), max(distances.z, distances.w));
	int mask = 15;
	int index = 0;
	// Expand each box by half the bundle width so a single test covers all four rays.
	while (index < u_nodeCount && mask != 0) {
		vec4 lo = nodeData(index * 2);
		vec4 hi = nodeData(index * 2 + 1);
		vec2 bounds = interval((lo.xyz - mid - extent) * inv, (hi.xyz - mid + extent) * inv);
		if (bounds.x >= min(bounds.y, farthest)) {
			index = int(lo.w);
			continue;
		}
		++index;
		if (hi.w == 0.0) {
			continue;
		}
		int leaf = int(abs(hi.w));
		mat3 nm = mat3(nodeData(leaf).xyz, nodeData(leaf + 1).xyz, nodeData(leaf + 2).xyz);
		// Match the slope factor of Shadow::renderLayers in world distance per texel.
		vec3 bias = max(abs(dx * nm), abs(dy * nm)) / max(abs(u_lightdir * nm), vec3(1e-20));
		for (int i = 0; i < 4; ++i) {
			if ((mask & (1 << i)) == 0) {
				continue;
			}
			vec2 corner = vec2(i & 1, i >> 1);
			vec3 start = anchor + dx * corner.x + dy * corner.y;
			float distance = distances[i];
			Hit blocker;
			if (traceModel(leaf, start, -u_lightdir, distance, blocker) &&
				distance + dot(abs(blocker.face), bias) <= distances[i]) {
				mask &= ~(1 << i);
			}
		}
	}
	vec4 taps = vec4(ivec4(mask) & ivec4(1, 2, 4, 8)) / vec4(1, 2, 4, 8);
	return mix(mix(taps.x, taps.y, fraction.x), mix(taps.z, taps.w, fraction.x), fraction.y);
}
#endif

float filteredShadow(in int cascade, in vec3 uv, in vec3 worldpos, vec3 receiverNormal) {
	vec3 toCamera = u_cameradir.w != 0.0 ? -u_cameradir.xyz : u_camerapos.xyz - worldpos;
	if (dot(receiverNormal, toCamera) < 0.0) {
		receiverNormal = -receiverNormal;
	}
	float facing = dot(receiverNormal, normalize(u_lightdir)) / max(length(receiverNormal), 1.0e-20);
	// Opaque alpha can interpolate just below 1.0 in perspective views.
	bool opaque = v_color.a >= 1.0 - 1.0e-5;
	// Rays toward the sun enter the solid volume on an opaque back-facing surface.
	if (opaque && facing <= 0.00001) {
		return 0.0;
	}
	// Orthographic cascade rows are orthogonal; avoid inverting a grazing screen-space Jacobian.
	mat3 rows = transpose(mat3(u_cascades[cascade]));
	vec3 planeNormal = vec3(dot(rows[0], receiverNormal), dot(rows[1], receiverNormal), dot(rows[2], receiverNormal));
	planeNormal /= vec3(dot(rows[0], rows[0]), dot(rows[1], rows[1]), dot(rows[2], rows[2]));
	planeNormal.xy *= 2.0;
#ifndef CLIPDEPTHZ0TO1
	planeNormal.z *= 2.0;
#endif
#ifdef CLIPORIGINUPPERLEFT
	planeNormal.y = -planeNormal.y;
#endif
	vec2 depthGradient = abs(planeNormal.z) > 1.0e-20 ? -planeNormal.xy / planeNormal.z : vec2(0.0);
	if (!opaque) {
		depthGradient *= smoothstep(0.0, 0.05, abs(facing));
	}
	vec2 size = max(u_depthsize, vec2(1.0));
	vec2 texelPosition = uv.xy * size - 0.5;
	vec2 base = (floor(texelPosition) + 0.5) / size;
	vec2 fraction = fract(texelPosition);
	vec2 texel = 1.0 / size;
#if defined(BVHPALETTE) || defined(BVHRECEIVER)
	if (u_shadowmap == 2) {
		return traceShadowFilter(rows, worldpos, uv, base, texel, fraction, depthGradient);
	}
#endif
	float s00 = sampleShadow(cascade, uv, base, depthGradient);
	float s10 = sampleShadow(cascade, uv, base + vec2(texel.x, 0.0), depthGradient);
	float s01 = sampleShadow(cascade, uv, base + vec2(0.0, texel.y), depthGradient);
	float s11 = sampleShadow(cascade, uv, base + texel, depthGradient);
	float visibility = mix(mix(s00, s10, fraction.x), mix(s01, s11, fraction.x), fraction.y);
#if defined(RAYCAST) && !defined(BVHPALETTE)
	if (u_sceneShadowLight >= 0 && u_debugshadow == 0 && u_debugcascade == 0) {
		float cosine = u_sceneLightData[u_sceneShadowLight * 3 + 2].w;
		float radius = min(2.5, 120.0 * sqrt(max(0.0, 1.0 - cosine * cosine)));
		if (radius > 0.5) {
			// Compare at texel centers to keep the receiver-plane correction valid.
			float sum = 0.0;
			vec2 dir = vec2(radius, 0.0);
			for (int i = 0; i < 8; ++i) {
				vec2 sampleUV = (floor(uv.xy * size + dir) + 0.5) * texel;
				sum += sampleShadow(cascade, uv, sampleUV, depthGradient);
				dir = mat2(0.707107, 0.707107, -0.707107, 0.707107) * dir;
			}
			visibility = (4.0 * visibility + sum) / 12.0;
		}
	}
#endif
	// A non-finite depth comparison must not suppress unrelated lighting.
	return visibility >= 0.0 && visibility <= 1.0 ? visibility : 1.0;
}

vec3 shadow(vec3 color, vec3 diffuse, vec3 ambient, vec3 receiverNormal) {
	if (u_shadowmap == 0) {
		return color * (ambient + diffuse);
	}
	int cascade = shadowCascade(v_lightspacepos);

	vec3 uv = calculateShadowUVZ(vec4(v_lightspacepos, 1.0), cascade);
	float shadow = filteredShadow(cascade, uv, v_lightspacepos, receiverNormal);
	if (u_debugcascade != 0) {
		if (cascade == 0) {
			color.r = 0.0;
			color.g = 1.0;
			color.b = 0.0;
		} else if (cascade == 1) {
			color.r = 0.0;
			color.g = 1.0;
			color.b = 1.0;
		} else if (cascade == 2) {
			color.r = 0.0;
			color.g = 0.0;
			color.b = 1.0;
		} else if (cascade == 3) {
			color.r = 0.0;
			color.g = 0.5;
			color.b = 0.5;
		} else {
			color.r = 1.0;
		}
	}
	if (u_debugshadow != 0) {
		// shadow only rendering
		return vec3(shadow);
	}
	// Apply the map to all incoming light. Key-only modulation was invisible
	// when ambient dominated (and in Unlit: diffuse is 0).
	vec3 lightvalue = (ambient + diffuse) * mix(0.25, 1.0, shadow);
	return color * lightvalue;
}

#ifdef CUBICSHADOWRECEIVER
/**
 * Greedy cube faces are axis-aligned in model space. Screen-space dFdx mixes
 * two faces at voxel edges, which skewed lighting. Snap to the dominant cube
 * axis, then transform to world.
 */
vec3 voxelFaceNormal(vec3 n) {
	vec3 an = abs(n);
	if (an.x >= an.y && an.x >= an.z) {
		return vec3(sign(n.x), 0.0, 0.0);
	}
	if (an.y >= an.z) {
		return vec3(0.0, sign(n.y), 0.0);
	}
	return vec3(0.0, 0.0, sign(n.z));
}

vec3 cubicWorldNormal(vec3 pos) {
	vec3 nModel = cross(dFdx(pos), dFdy(pos));
	vec3 normal;
	if (dot(nModel, nModel) < 1.0e-20) {
		vec3 nWorld = cross(dFdx(v_lightspacepos), dFdy(v_lightspacepos));
		if (dot(nWorld, nWorld) < 1.0e-20) {
			return vec3(0.0, 1.0, 0.0);
		}
		normal = voxelFaceNormal(nWorld);
	} else {
		vec3 nFace = voxelFaceNormal(nModel);
		normal = normalize(v_nm0 * nFace.x + v_nm1 * nFace.y + v_nm2 * nFace.z);
	}
	// Screen derivatives follow the clip origin and can reverse the face normal.
	vec3 toCamera = u_cameradir.w != 0.0 ? -u_cameradir.xyz : u_camerapos.xyz - v_lightspacepos;
	return dot(normal, toCamera) < 0.0 ? -normal : normal;
}
#endif

layout(binding = 6) uniform sampler2DArrayShadow u_localshadowtex;

// Match the six right-handed camera views in renderLocalShadows.
float localVisibility(int slot, vec3 delta, float range, vec3 normal) {
	vec3 d = delta + normal * (max(max(abs(delta.x), abs(delta.y)), abs(delta.z)) * 0.006);
	vec3 a = abs(d);
	float face;
	vec2 uv;
	float depth;
	if (a.x >= max(a.y, a.z)) {
		face = d.x > 0.0 ? 0.0 : 1.0;
		uv = vec2(sign(d.x) * d.z, d.y);
		depth = a.x;
	} else if (a.y >= a.z) {
		face = d.y > 0.0 ? 2.0 : 3.0;
		uv = vec2(sign(d.y) * d.x, d.z);
		depth = a.y;
	} else {
		face = d.z > 0.0 ? 4.0 : 5.0;
		uv = vec2(-sign(d.z) * d.x, d.y);
		depth = a.z;
	}
	if (depth <= 0.1) {
		return 1.0;
	}
#ifdef CLIPORIGINUPPERLEFT
	uv.y = -uv.y;
#endif
	float ref = range * (1.0 - 0.1 / depth) / (range - 0.1);
	vec4 samplePos = vec4(uv * (0.5 / depth) + 0.5, float(slot * 6) + face, ref - 0.000002);
	return textureGrad(u_localshadowtex, samplePos, vec2(0.0), vec2(0.0));
}

// One sun (key) is shadowed. Back faces get fill + sky, not a fake opposite sun.
vec3 shadeLit(in vec3 normal, in vec3 color, float ambientOcclusion, in vec3 receiverNormal) {
	vec3 n = normalize(normal);
	vec3 sun = normalize(u_lightdir);
	float key = max(dot(n, sun), 0.0);
	vec3 fillDir = normalize(-sun + vec3(0.0, 0.35, 0.0));
	float fill = max(dot(n, fillDir), 0.0);
	float sky = 0.5 + 0.5 * n.y;
	float lit = step(1.0e-5, dot(u_diffusecolor, u_diffusecolor));
	vec3 ambient = u_ambientcolor * mix(1.0, mix(0.70, 1.0, sky), lit);
	vec3 keyDiffuse = u_diffusecolor * key;
	vec3 fillDiffuse = u_diffusecolor * fill * 0.35 * lit;
	bool debugShadow = u_shadowmap != 0 && (u_debugshadow != 0 || u_debugcascade != 0);
	bool sceneShadow = u_shadowmap != 0 && u_sceneShadowLight >= 0;
	float visibility = 1.0;
	vec3 shaded;
	if (sceneShadow && !debugShadow) {
		int cascade = shadowCascade(v_lightspacepos);
		vec3 uv = calculateShadowUVZ(vec4(v_lightspacepos, 1.0), cascade);
		visibility = filteredShadow(cascade, uv, v_lightspacepos, receiverNormal);
		shaded = color * ambient;
	} else {
		shaded = shadow(color, keyDiffuse, ambient + fillDiffuse, receiverNormal);
	}
	if (debugShadow) {
		return shaded;
	}
	vec3 irradiance = vec3(0.0);
#if __VERSION__ >= 400 || (defined(GL_ES) && __VERSION__ >= 310)
#define LIGHTMASKS
	uint mask = (1u << uint(min(u_sceneLightCount, 31))) - 1u;
	if (u_sceneLightCount == 32) {
		mask = 0xffffffffu;
	}
	if (u_lightScale.w > 0.0) {
		vec3 cell = (v_lightspacepos - u_lightOrigin.xyz) * u_lightScale.xyz;
		ivec3 bin = ivec3(clamp(cell, 0.0, u_lightScale.w));
		// Only an axis-aligned shading normal allows rejecting a whole half-space.
		ivec3 zero = ivec3(equal(n, vec3(0.0)));
		ivec3 side = ivec3(greaterThan(n, vec3(0.0))) + 2 * ivec3(lessThan(n, vec3(0.0)));
		bin += (zero.yzx & zero.zxy) * side * (u_lightMasks.length() / 3);
		mask = u_lightMasks[bin.x].x & u_lightMasks[bin.y].y & u_lightMasks[bin.z].z;
	}
	while (mask != 0u) {
		int i = findLSB(mask);
		mask &= mask - 1u;
#else
	int slot = 0;
	for (int i = 0; i < u_sceneLightCount; ++i) {
#endif
		vec4 positionRange = u_sceneLightData[i * 3];
		vec3 delta = positionRange.xyz - v_lightspacepos;
		// Reject back-facing local lights before normalization. Keep grazing angles within rounding error.
		if (positionRange.w > 0.0 && (dot(delta, delta) > positionRange.w * positionRange.w ||
									 dot(delta, n) < -1.0e-6 * positionRange.w)) {
#ifndef LIGHTMASKS
			slot += int((u_localShadowMask & (1u << uint(i))) != 0u);
#endif
			continue;
		}
		vec3 lightDir;
		float distanceToLight;
		vec3 incoming = sampleSceneLight(i, v_lightspacepos, lightDir, distanceToLight);
		float lightVisibility = i == u_sceneShadowLight ? visibility : 1.0;
		float cosine = max(dot(n, lightDir), 0.0);
		if ((u_localShadowMask & (1u << uint(i))) != 0u) {
			if (cosine > 0.0 && any(greaterThan(incoming, vec3(0.0)))) {
#ifdef LIGHTMASKS
				// Shadow layers are packed by original light index, including culled lights.
				int slot = bitCount(u_localShadowMask & ((1u << uint(i)) - 1u));
#endif
				lightVisibility = localVisibility(slot, -lightDir * distanceToLight, u_sceneLightData[i * 3].w, n);
			}
#ifndef LIGHTMASKS
			++slot;
#endif
		}
		irradiance += incoming * (lightVisibility * cosine);
	}
	// The path tracer's diffuse BRDF uses linear albedo divided by pi.
	const float invPi = 0.31830988618;
	vec3 linearLight = srgbToLinear(shaded) + srgbToLinear(color) * irradiance * invPi;
	return linearToSrgb(tonemapping(linearLight * ambientOcclusion, u_tonemapping));
}

vec3 shadeLit(in vec3 normal, in vec3 color, float ambientOcclusion) {
	vec3 receiverNormal = cross(dFdx(v_lightspacepos), dFdy(v_lightspacepos));
	return shadeLit(normal, color, ambientOcclusion, receiverNormal);
}

// https://thebookofshaders.com
float checker(in vec2 pos, float strength) {
	vec2 c = floor(pos);
	float checker = mod(c.x + c.y, 2.0);
	return mix(0.95 + strength, 1.0 - strength, checker);
}

vec3 checkerBoardColor(in vec3 normal, in vec3 pos, in vec3 color) {
	if (u_checkerboard != 0) {
		float checkerBoardFactor = 1.0;
		if (abs(normal.y) >= 0.999) {
			checkerBoardFactor = checker(pos.xz, 0.2);
		} else if (abs(normal.x) >= 0.999) {
			checkerBoardFactor = checker(pos.yz, 0.2);
		} else if (abs(normal.z) >= 0.999) {
			checkerBoardFactor = checker(pos.xy, 0.2);
		}
		return color * checkerBoardFactor;
	}
	return color;
}

/**
 * Weighted blended OIT (McGuire / Bavoil). Both MRT targets use additive blending.
 * Color0: accum = sum(rgb * a * w, a * w)
 * Color1.r: sum(log(1 - a)) so revealage = exp(Color1.r) = product(1 - a)
 */
void oitContribution(vec4 color, float z, out vec4 accum, out vec4 reveal) {
	float a = clamp(color.a, 0.0, 1.0);
	if (a < 1.0e-4) {
		discard;
	}
	a = min(a, 0.999);
	float w = clamp(pow(min(1.0, a * 10.0) + 0.01, 3.0) * 1.0e8 * pow(max(1.0 - z, 1.0e-4), 3.0), 1.0e-2, 3.0e3);
	accum = vec4(color.rgb * a, a) * w;
	reveal = vec4(log(1.0 - a), 0.0, 0.0, 0.0);
}

void writeOIT(vec4 color) {
	oitContribution(color, gl_FragCoord.z, o_color, o_glow);
}

vec4 darken(vec4 color) {
	return vec4(color.rgb * 0.3, color.a);
}

vec4 brighten(vec4 color) {
	return clamp(vec4(color.rgb * vec3(1.5, 1.5, 1.5), color.a), 0.0, 1.0);
}

// Object-space voxel grid overlay. Lines stay ~1px via fwidth (https://iquilezles.org/).
// Works on greedy-merged quads because pos is still voxel coordinates.
// pulse: 0.0 = no edges, 1.0 = full edges (selection pulse uses values in between).
vec4 outline(vec3 pos, vec4 color, vec3 normal, float pulse) {
#ifdef RAYCAST
	vec3 faceN = localFace;
	vec3 width = pixelWidth;
#else
	vec3 faceN = abs(cross(dFdx(pos), dFdy(pos)));
	if (dot(faceN, faceN) < 1.0e-12) {
		faceN = abs(normal);
	}
	vec3 width = fwidth(pos);
#endif
	vec2 f = (faceN.x > faceN.y && faceN.x > faceN.z) ? pos.yz : ((faceN.y > faceN.z) ? pos.xz : pos.xy);
	vec2 d = (faceN.x > faceN.y && faceN.x > faceN.z) ? width.yz : ((faceN.y > faceN.z) ? width.xz : width.xy);
	d = max(d, vec2(1.0e-5));
	vec2 g = abs(fract(f - 0.5) - 0.5) / d;
	float line = 1.0 - min(min(g.x, g.y), 1.0);
	float strength = clamp(line * pulse, 0.0, 1.0);
	vec4 edgeColor = (color.r < 0.1 && color.g < 0.1 && color.b < 0.1) ? brighten(color) : darken(color);
	return mix(color, edgeColor, strength);
}
