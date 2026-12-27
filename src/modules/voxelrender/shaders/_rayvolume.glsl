in vec2 v_ndc;
flat in int v_instance;
layout(binding = 5) uniform usampler3D u_bricks;
layout(binding = 10) uniform usampler3D u_indirection;
layout(std140, binding = 4) uniform u_ray {
	mat4 u_project[8];
	mat4 u_unproject[8];
	mat4 u_models[8];
	vec4 u_options[8]; // opacity, gray, locked, reflections
	ivec3 u_volumesize;
	int u_bricksperrow;
	int u_brickspercol;
	int u_pass;
	int u_binary;
	float u_step;
	vec3 u_lower;
	ivec3 u_worldlower;
	ivec3 u_glassmin;
	ivec3 u_glassmax;
};

const int u_volumeactive = 1;
const ivec3 u_volumemin = ivec3(0);
#define MaxSteps (u_volumesize.x + u_volumesize.y + u_volumesize.z)
#include "_brick.glsl"

const uint Opaque = 1u << 24u;
const uint Transparent = 1u << 25u;

bool occupied(ivec3 cell, uint mask) {
	return !isOutside(cell) && (fetchVoxelIndex(cell) & mask) != 0u;
}

// A near plane cutting through a solid must not create a cap or expose internal faces.
bool clippedFace(vec3 origin, ivec3 cell, vec3 face, uint mask) {
	if (isOutside(ivec3(floor(origin)))) {
		return false;
	}
	return dot(origin - vec3(cell) - max(face, vec3(0.0)), face) < 0.0 ||
		   occupied(cell + ivec3(face), mask);
}

float hitDepth(vec3 pos) {
	vec4 clip = u_project[v_instance] * vec4(pos, 1.0);
#ifdef CLIPDEPTHZ0TO1
	return clip.z / clip.w;
#else
	return clip.z / clip.w * 0.5 + 0.5;
#endif
}

void cameraRay(out vec3 origin, out vec3 dir, out float maxDist) {
#ifdef CLIPDEPTHZ0TO1
	const float z = 0.0;
#else
	const float z = -1.0;
#endif
#if __VERSION__ >= 400
	vec2 ndc = interpolateAtSample(v_ndc, gl_SampleID);
#else
	vec2 ndc = v_ndc;
#endif
	vec4 a = u_unproject[v_instance] * vec4(ndc, z, 1.0);
	vec4 b = u_unproject[v_instance] * vec4(ndc, 1.0, 1.0);
	origin = a.xyz / a.w;
	vec3 delta = b.xyz / max(b.w, 1e-8) - origin;
	maxDist = length(delta);
	dir = avoidZero(delta / maxDist);
}
