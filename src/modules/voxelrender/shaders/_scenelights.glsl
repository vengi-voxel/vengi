// Three vec4s per light: position and range, forward and outer cone cosine,
// linear radiance and inner cone cosine (angular radius cosine for a directional light).
// Negative range denotes directional light.
vec3 sampleSceneLight(int index, vec3 position, out vec3 towardLight, out float distanceToLight) {
	vec4 positionRange = u_sceneLightData[index * 3];
	vec4 directionCone = u_sceneLightData[index * 3 + 1];
	vec4 radiance = u_sceneLightData[index * 3 + 2];
	if (positionRange.w < 0.0) {
		towardLight = -directionCone.xyz;
		distanceToLight = 1e30;
		return radiance.rgb;
	}

	vec3 delta = positionRange.xyz - position;
	float distanceSquared = dot(delta, delta);
	distanceToLight = sqrt(distanceSquared);
	towardLight = delta / max(distanceToLight, 1e-4);
	float attenuation = 1.0 / max(distanceSquared, 1.0);
	if (positionRange.w > 0.0) {
		float normalizedDistance = distanceToLight / positionRange.w;
		float falloff = max(1.0 - normalizedDistance * normalizedDistance, 0.0);
		attenuation *= falloff * falloff;
	}
	if (directionCone.w >= 0.0) {
		float cosine = dot(-towardLight, directionCone.xyz);
		attenuation *= radiance.w > directionCone.w ? smoothstep(directionCone.w, radiance.w, cosine)
													  : step(directionCone.w, cosine);
	}
	return radiance.rgb * attenuation;
}
