bool acceptVoxel(vec3 origin, vec3 dir, ivec3 cell, uint index, bool insideMedium, inout float dist) {
	return (index & Opaque) != 0u && !clippedFace(origin, cell, faceNormal(origin, dir, cell), Opaque);
}

#include "_traverse.glsl"
