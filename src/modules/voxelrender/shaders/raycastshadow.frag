#include "_rayvolume.glsl"

bool acceptVoxel(vec3 origin, vec3 dir, ivec3 cell, uint index, bool insideMedium, inout float dist) {
	return (index & Opaque) != 0u && !clippedFace(origin, cell, faceNormal(origin, dir, cell), Opaque);
}

#include "_traverse.glsl"

void main() {
	vec3 origin, dir;
	float maxDist, dist;
	cameraRay(origin, dir, maxDist);
	ivec3 cell;
	uint index;
	if (!traceVoxelsDda(origin, dir, maxDist, false, dist, cell, index)) {
		discard;
	}
	gl_FragDepth = hitDepth(origin + dir * dist);
}
