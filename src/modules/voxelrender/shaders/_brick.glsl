#pragma constant BrickSize 8
// Voxel traversal with sparse brick pool + empty-block skipping.
// u_indirection: values < 4 are log2 empty-skip levels; values >= 4 are brickId + 4.
// u_bricks: 3D atlas of 8^3 bricks packed X then Y then Z (u_bricksperrow x u_brickspercol x layers).

ivec3 atlasOrigin(uint entry) {
	int index = int(entry - 4u);
#ifdef SHIFT_ATLAS
	if (u_atlasshift >= 0) {
		int mask = (1 << u_atlasshift) - 1;
		int row = index >> u_atlasshift;
		return ivec3(index & mask, row & mask, row >> u_atlasshift) * BrickSize;
	}
#endif
	int row = index / u_bricksperrow;
	return ivec3(index % u_bricksperrow, row % u_brickspercol, row / u_brickspercol) * BrickSize;
}

uint fetchVoxelIndex(ivec3 cell) {
	ivec3 brick = cell / BrickSize;
	uint entry = texelFetch(u_indirection, brick, 0).r;
	if (entry < 4u) {
		return 0u;
	}
	return texelFetch(u_bricks, atlasOrigin(entry) + (cell - brick * BrickSize), 0).r;
}

bool isOutside(ivec3 cell) {
	return any(lessThan(cell, ivec3(0))) || any(greaterThanEqual(cell, u_volumesize));
}

vec3 avoidZero(vec3 dir) {
	return vec3(abs(dir.x) < 1e-6 ? 1e-6 : dir.x, abs(dir.y) < 1e-6 ? 1e-6 : dir.y, abs(dir.z) < 1e-6 ? 1e-6 : dir.z);
}

vec3 faceNormal(vec3 rayOrigin, vec3 rayDir, ivec3 cell) {
	vec3 localOrigin = rayOrigin - vec3(u_volumemin);
	vec3 cellMin = vec3(cell);
	vec3 entry = cellMin + vec3(lessThan(rayDir, vec3(0.0)));
	vec3 faceDist = (entry - localOrigin) / rayDir;
	if (faceDist.x > faceDist.y && faceDist.x > faceDist.z) {
		return vec3(-sign(rayDir.x), 0.0, 0.0);
	}
	if (faceDist.y > faceDist.z) {
		return vec3(0.0, -sign(rayDir.y), 0.0);
	}
	return vec3(0.0, 0.0, -sign(rayDir.z));
}
