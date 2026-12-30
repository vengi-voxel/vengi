#ifndef BVHRECEIVER
in vec2 v_ndc;
#endif
layout(binding = 9) uniform usampler3D u_atlas;
layout(binding = 7) uniform sampler2D u_nodes;
layout(std140, binding = 10) uniform u_tree {
	mat4 u_unproject;
	mat4 u_project;
	int u_nodeCount;
	int u_binary;
	// View or shadow width, page columns, frame stamp, pass (-1 trace, -2 resolve, -3 request from hits, otherwise cascade).
	ivec4 u_pages;
};

#ifdef BVHPAGES
#define PAGESIZE 4
#pragma constant PageSize PAGESIZE
layout(std430, binding = 3) buffer PageRequests {
	uint u_requests[];
};

int pageIndex(ivec2 page, int layer) {
	int index = (layer * u_pages.y + page.y) * u_pages.y + page.x;
	return index * 2 + (abs(u_pages.z) & 1);
}
#endif

vec4 nodeData(int i) {
	return texelFetch(u_nodes, ivec2(i & 255, i >> 8), 0);
}

uint wordAt(int i) {
	return texelFetch(u_atlas, ivec3(i & 255, (i >> 8) & 255, i >> 16), 0).r;
}

int brickIndex(ivec3 cell, ivec3 size, int base) {
	ivec3 p = cell >> 1;
	return base + p.x + size.x * (p.z + size.z * p.y);
}

int slot(ivec3 cell) {
	return (cell.x & 1) + 2 * (cell.y & 1) + 4 * (cell.z & 1);
}

vec3 reciprocal(vec3 dir) {
	return 1.0 / mix(dir, vec3(1e-20), lessThan(abs(dir), vec3(1e-20)));
}

vec2 interval(vec3 a, vec3 b) {
	vec3 lo = min(a, b);
	vec3 hi = max(a, b);
	return vec2(max(max(lo.x, lo.y), max(lo.z, 0.0)), min(min(hi.x, hi.y), hi.z));
}

struct Hit {
	int leaf;
	ivec3 cell;
	vec3 face;
	int address;
};

// A rounded position alone can put a grazing ray on either side of a face.
// Compare the nearest plane on each axis in the same units as the DDA.
// At a tie, enter all crossed cells together, including on negative axes.
ivec3 cameraCell(vec3 origin, vec3 dir, vec3 inv, float t) {
	vec3 plane = round(origin + dir * t);
	vec3 crossing = (plane - origin) * inv;
	bvec3 before = greaterThan(crossing, vec3(t));
	bvec3 positive = greaterThanEqual(dir, vec3(0.0));
	return ivec3(plane) - ivec3(equal(before, positive));
}

bool traceModel(bool shadowRay, int leaf, vec3 origin, vec3 dir, inout float closest, out Hit hit) {
	vec4 x = nodeData(leaf);
	vec4 y = nodeData(leaf + 1);
	vec4 z = nodeData(leaf + 2);
	vec4 grid = nodeData(leaf + 3);
	mat3 rows = mat3(x.xyz, y.xyz, z.xyz);
	// Keep the ray parameter in world units, including for nonuniform scales.
	vec3 o = origin * rows + vec3(x.w, y.w, z.w);
	vec3 d = dir * rows;
	vec3 inv = reciprocal(d);
	vec3 size = grid.xyz * 2.0;
	vec2 bounds = interval(-o * inv, (size - o) * inv);
	float t = bounds.x;
	float end = min(bounds.y, closest);
	if (t >= end) {
		return false;
	}
	vec3 modelOrigin = o;
#if __VERSION__ >= 400 || (defined(GL_ES) && __VERSION__ >= 320)
	if (!shadowRay) {
		// Start at most one voxel before entry to keep plane times small.
		// A fused multiply-add preserves the low bits for distant models.
		vec3 stepTime = abs(inv);
		float offset = max(0.0, t - min(min(stepTime.x, stepTime.y), stepTime.z));
		o = fma(d, vec3(offset), o);
		bounds = interval(-o * inv, (size - o) * inv);
		t = bounds.x;
		end = min(bounds.y, closest - offset);
	}
#endif
	int base = int(grid.w) * 256;
	vec3 forward = step(vec3(0.0), d);
	ivec3 cell = shadowRay ? ivec3(floor(o + d * t)) : cameraCell(o, d, inv, t);
	cell = clamp(cell, ivec3(0), ivec3(size) - 1);
	bool inside = t == 0.0;
	for (int i = 0; i < int(size.x + size.y + size.z) && t < end; ++i) {
		uint entry = wordAt(brickIndex(cell, ivec3(grid.xyz), base));
		bool emptyBrick = (entry & 255u) == 0u;
		bool solid = (entry & (1u << slot(cell))) != 0u;
		if (solid && !inside) {
			vec3 nearPlane = (vec3(cell) + 1.0 - forward - o) * inv;
			vec3 axis = nearPlane.x >= max(nearPlane.y, nearPlane.z) ? vec3(1, 0, 0) :
						(nearPlane.y >= nearPlane.z ? vec3(0, 1, 0) : vec3(0, 0, 1));
			hit.face = (1.0 - 2.0 * forward) * axis;
			hit.cell = cell;
			hit.address = base + int(entry >> 8u) * 8 + slot(cell);
			hit.leaf = leaf;
#if defined(BVHPAGES) && defined(BVHSHADOW)
			// Compare corrected depths per model, including overlapping sloped casters.
			vec3 normal = rows * hit.face;
			float slope = max(abs(dot(u_unproject[0].xyz, normal)), abs(dot(u_unproject[1].xyz, normal)));
			t += slope * (2.0 / float(u_pages.x)) / max(abs(dot(dir, normal)), 1e-20);
			if (t >= closest) {
				return false;
			}
#endif
			if (!shadowRay) {
				// Compare hits from different models in the original ray parameter.
				vec3 worldEntry = (vec3(cell) + 1.0 - forward - modelOrigin) * inv;
				t = max(max(worldEntry.x, worldEntry.y), worldEntry.z);
				if (t >= closest) {
					return false;
				}
			}
			closest = t;
			return true;
		}
		inside = solid;
		vec3 plane = vec3(cell) + forward;
		if (emptyBrick) {
			// Each level spans eight cells per axis, starting at two voxels.
			int width = 2 << (3 * (int(entry >> 30u) - 1));
			// Box limits are packed in atlas order (X, Z, Y).
			uvec3 shifts = uvec3(8, 20, 14) + 3u * uvec3(forward);
			vec3 edge = vec3((uvec3(entry) >> shifts) & 7u);
			plane = vec3(cell & -(8 * width)) + float(width) * (edge + forward);
		}
		vec3 dist = (plane - o) * inv;
		t = min(min(dist.x, dist.y), dist.z);
		if (shadowRay) {
			vec3 next = floor(o + d * t);
			cell = ivec3(mix(next, plane + forward - 1.0, lessThanEqual(dist, vec3(t))));
		} else {
			cell = cameraCell(o, d, inv, t);
		}
		if (any(greaterThanEqual(uvec3(cell), uvec3(size)))) {
			break;
		}
	}
	return false;
}

#ifndef BVHRECEIVER
bool traceScene(bool shadowRay, vec3 origin, vec3 dir, inout float closest, out Hit hit) {
	vec3 inv = reciprocal(dir);
	bool found = false;
	int index = 0;
	while (index < u_nodeCount) {
		vec4 lo = nodeData(index * 2);
		vec4 hi = nodeData(index * 2 + 1);
		vec2 bounds = interval((lo.xyz - origin) * inv, (hi.xyz - origin) * inv);
		if (bounds.x >= min(bounds.y, closest)) {
			index = int(lo.w);
			continue;
		}
		++index;
		if (hi.w != 0.0) {
#ifndef BVHSHADOW
			if (hi.w < 0.0) {
				continue;
			}
#endif
			Hit candidate;
			if (traceModel(shadowRay, int(abs(hi.w)), origin, dir, closest, candidate)) {
				found = true;
				hit = candidate;
			}
		}
	}
	return found;
}

void viewRay(out vec3 origin, out vec3 dir, out float distance) {
#ifdef CLIPDEPTHZ0TO1
	const float z = 0.0;
#else
	const float z = -1.0;
#endif
	vec4 a = u_unproject * vec4(v_ndc, z, 1.0);
	vec4 b = u_unproject * vec4(v_ndc, 1.0, 1.0);
	origin = a.xyz / a.w;
	vec3 delta = b.xyz / b.w - origin;
	distance = length(delta);
	dir = delta / distance;
}

float hitDepth(vec3 world) {
	vec4 clip = u_project * vec4(world, 1.0);
#ifdef CLIPDEPTHZ0TO1
	return clip.z / clip.w;
#else
	return clip.z / clip.w * 0.5 + 0.5;
#endif
}
#endif
