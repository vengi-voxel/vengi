#include "_rayvolume.glsl"
#include "_rayopaque.glsl"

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
