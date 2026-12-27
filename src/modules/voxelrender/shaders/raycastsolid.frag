#include "_rayhit.glsl"
#include "_rayopaque.glsl"

void main() {
	vec3 origin, dir;
	float maxDist, dist;
	primaryRay(origin, dir, maxDist);
	ivec3 cell;
	uint index;
	if (!traceVoxelsDda(origin, dir, maxDist, false, dist, cell, index)) {
		discard;
	}
	vec3 pos = origin + dir * dist;
	float z = hitDepth(pos);
	if (z > 1.0) {
		discard;
	}
	// Shade once after traversal, even when adjacent rays hit at different distances.
	mat3 nm;
	o_color = shadeHit(pos, dir, dist, cell, index, faceNormal(origin, dir, cell), Opaque, nm);
	o_glow = v_glow;
	gl_FragDepth = z;
}
