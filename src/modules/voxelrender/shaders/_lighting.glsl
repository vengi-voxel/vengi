#pragma constant MaxDepthBuffers 4
layout(std140, binding = 1) uniform u_frag {
	mediump vec3 u_lightdir;
	lowp vec3 u_diffusecolor;
	lowp vec3 u_ambientcolor;
	vec2 u_depthsize;
	vec4 u_distances;
	mat4 u_cascades[4];
	vec4 u_selectiontint;
	uint u_timemillis;
	float u_gamma;
	int u_checkerboard;
	int u_debugshadow;
	int u_debugcascade;
	int u_tonemapping;
	int u_renderoutline;
	int u_shadowmap;
	vec4 u_camerapos;
	vec4 u_cameradir; // xyz = forward, w = orthographic projection
	vec4 u_sceneLightData[96];
	int u_sceneLightCount;
	int u_sceneShadowLight;
	uint u_localShadowMask;
	vec4 u_lightOrigin;
	vec4 u_lightScale;
	uvec4 u_lightMasks[96];
};

vec3 calculateShadowUVZ(in vec4 lightspacepos, in int cascade) {
	vec4 lightp = u_cascades[cascade] * lightspacepos;
	/* we manually have to do the perspective divide as there is no
	 * version of textureProj that can take a sampler2DArrayShadow
	 * Also bring the ndc into the range [0-1] because the depth map
	 * is in that range */
	vec3 ndc = lightp.xyz / lightp.w;
#ifdef CLIPDEPTHZ0TO1
	vec3 uv = vec3(ndc.xy * 0.5 + 0.5, ndc.z);
#else
	vec3 uv = ndc * 0.5 + 0.5;
#endif
#ifdef CLIPORIGINUPPERLEFT
	// Upper-left clip origin stores NDC +Y at texel row 0; flip so UV matches the map.
	uv.y = 1.0 - uv.y;
#endif
	return uv;
}

int shadowCascade(vec3 position) {
	float viewz = dot(position - u_camerapos.xyz, u_cameradir.xyz);
	int cascade = int(dot(vec4(greaterThan(vec4(viewz), u_distances)), vec4(1)));
	return clamp(cascade, 0, MaxDepthBuffers - 1);
}
