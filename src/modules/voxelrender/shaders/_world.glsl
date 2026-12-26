layout(binding = 9) uniform usampler3D u_world;

// The grid is a toroidal window. Reject coordinates outside it before wrapping.
uint traceWorld(vec3 start, vec3 ray, int limit, out vec3 hit, out vec3 normal) {
	ivec3 size = textureSize(u_world, 0);
	ivec3 cell = ivec3(floor(start));
	ivec3 stepAxis = ivec3(sign(ray));
	vec3 stride = 1.0 / max(abs(ray), vec3(1e-6));
	vec3 edge = mix(fract(start), 1.0 - fract(start), greaterThan(ray, vec3(0.0))) * stride;
	hit = start;
	normal = -ray;
	for (int i = 0; i < limit; ++i) {
		ivec3 relative = cell - u_worldlower;
		if (any(lessThan(relative, ivec3(0))) || any(greaterThanEqual(relative, size))) {
			break;
		}
		uint voxel = texelFetch(u_world, cell & (size - 1), 0).r;
		if (voxel != 0u) {
			return voxel;
		}
		float dist = min(edge.x, min(edge.y, edge.z));
		bvec3 axis = lessThanEqual(edge, vec3(dist));
		normal = -vec3(ivec3(axis) * stepAxis);
		hit = start + ray * dist;
		cell += ivec3(axis) * stepAxis;
		edge += vec3(axis) * stride;
	}
	return 0u;
}

vec3 secondaryRadiance(uint voxel, vec3 hit, vec3 normal) {
	vec3 color = vec3(uvec3(voxel, voxel >> 8u, voxel >> 16u) & 255u) / 255.0;
	float emission = (float(voxel >> 24u) - 1.0) / 32.0;
	vec3 light = u_ambientcolor * u_ambientcolor + emission;
	for (int i = 0; i < u_sceneLightCount; ++i) {
		vec3 toward;
		float distanceToLight;
		vec3 incoming = sampleSceneLight(i, hit, toward, distanceToLight);
		float cosine = max(0.0, dot(normal, toward));
		if (cosine > 0.0 && u_shadowmap != 0 && i == u_sceneShadowLight) {
			int layer = shadowCascade(hit);
			vec3 uv = calculateShadowUVZ(vec4(hit + normal * 0.08, 1.0), layer);
			cosine *= textureGrad(u_shadowmaptex, vec4(uv.xy, layer, uv.z), vec2(0.0), vec2(0.0));
		}
		light += cosine * incoming * 0.31831;
	}
	return color * color * light;
}
