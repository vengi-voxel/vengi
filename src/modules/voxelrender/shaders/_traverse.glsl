// Amanatides-Woo 3D DDA, extended with hierarchical empty-block skipping over the
// sparse indirection grid.
// "A Fast Voxel Traversal Algorithm for Ray Tracing", Eurographics 1987:
// https://doi.org/10.2312/egtp.19871000
bool traceVoxelsDda(vec3 rayOrigin, vec3 rayDir, float maxDist, bool insideMedium, out float hitDist, out ivec3 hitCell,
					out uint hitIndex) {
	hitDist = 0.0;
	hitCell = ivec3(0);
	hitIndex = 0u;
	if (u_volumeactive == 0) {
		return false;
	}

	vec3 localOrigin = rayOrigin - vec3(u_volumemin);
	vec3 invDir = 1.0 / rayDir;
	vec3 distToMinPlanes = -localOrigin * invDir;
	vec3 distToMaxPlanes = (vec3(u_volumesize) - localOrigin) * invDir;
	vec3 axisEnterDist = min(distToMinPlanes, distToMaxPlanes);
	vec3 axisExitDist = max(distToMinPlanes, distToMaxPlanes);
	float enterDist = max(max(max(axisEnterDist.x, axisEnterDist.y), axisEnterDist.z), 0.0);
	float exitDist = min(min(min(axisExitDist.x, axisExitDist.y), axisExitDist.z), maxDist);
	if (enterDist > exitDist) {
		return false;
	}

	float dist = enterDist;
	// Relative epsilon: a fixed 1e-4 undershoots at large dist and can leave the
	// start cell on the entry face of an empty brick.
	float startDist = enterDist + 1e-5 * (1.0 + abs(enterDist));
	ivec3 cell = clamp(ivec3(floor(localOrigin + rayDir * startDist)), ivec3(0), u_volumesize - 1);
	ivec3 cellStep = ivec3(sign(rayDir));
	vec3 deltaDist = abs(invDir);
	vec3 nextDist = (vec3(cell) + max(vec3(cellStep), vec3(0.0)) - localOrigin) * invDir;

	ivec3 cachedBrick = ivec3(-1);
	uint cachedEntry = 0u;
	ivec3 atlasOffset = ivec3(0);
	for (int i = 0; i < MaxSteps; i++) {
		ivec3 brick = cell / BrickSize;
		if (any(notEqual(brick, cachedBrick))) {
			cachedBrick = brick;
			cachedEntry = texelFetch(u_indirection, brick, 0).r;
			if (cachedEntry >= 4u) {
				atlasOffset = atlasOrigin(cachedEntry) - brick * BrickSize;
			}
		}
		if (!insideMedium && cachedEntry < 4u) {
			// Snap only the crossing axis to the next block. Adding an epsilon here
			// can skip thin voxels; the other axes must follow the ray intersection.
			int shift = int(log2(float(BrickSize))) + int(cachedEntry);
			int emptyBlockSize = 1 << shift;
			vec3 brickMin = vec3((cell >> shift) << shift);
			vec3 exitPlane = brickMin + vec3(greaterThanEqual(rayDir, vec3(0.0))) * float(emptyBlockSize);
			vec3 brickExit = (exitPlane - localOrigin) * invDir;
			float brickExitDist = min(min(brickExit.x, brickExit.y), brickExit.z);
			if (brickExitDist > dist) {
				ivec3 nextCell = ivec3(floor(localOrigin + rayDir * brickExitDist));
				if (brickExit.x <= brickExit.y && brickExit.x <= brickExit.z) {
					nextCell.x = int(exitPlane.x) - (rayDir.x < 0.0 ? 1 : 0);
				} else if (brickExit.y <= brickExit.z) {
					nextCell.y = int(exitPlane.y) - (rayDir.y < 0.0 ? 1 : 0);
				} else {
					nextCell.z = int(exitPlane.z) - (rayDir.z < 0.0 ? 1 : 0);
				}
				dist = brickExitDist;
				if (dist > exitDist || isOutside(nextCell)) {
					return false;
				}
				if (any(notEqual(nextCell, cell))) {
					cell = nextCell;
					nextDist = (vec3(cell) + max(vec3(cellStep), vec3(0.0)) - localOrigin) * invDir;
					continue;
				}
			}
		}

		uint voxelIndex = cachedEntry < 4u ? 0u : texelFetch(u_bricks, cell + atlasOffset, 0).r;
		if (acceptVoxel(localOrigin, rayDir, cell, voxelIndex, insideMedium, dist)) {
			hitDist = dist;
			hitCell = cell;
			hitIndex = voxelIndex;
			return true;
		}

		// Advance exactly one axis, with z, y, x priority for ties.
		bool stepX = nextDist.x < nextDist.y && nextDist.x < nextDist.z;
		bool stepY = !stepX && nextDist.y < nextDist.z;
		bvec3 stepAxis = bvec3(stepX, stepY, !stepX && !stepY);
		dist = min(nextDist.x, min(nextDist.y, nextDist.z));
		nextDist += vec3(stepAxis) * deltaDist;
		cell += ivec3(stepAxis) * cellStep;

		if (dist > exitDist || isOutside(cell)) {
			if (insideMedium) {
				hitDist = dist;
				hitCell = cell;
				hitIndex = 0u;
				return true;
			}
			return false;
		}
	}

	return false;
}
