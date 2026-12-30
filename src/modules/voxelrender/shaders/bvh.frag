#define BVHPALETTE
#define RAYCAST
#include "_bvh.glsl"
#include "_shared.glsl"
#include "_palette.glsl"
layout(binding = 8) uniform sampler2D u_palettes;
int paletteRow;
#include "_voxelmaterial.glsl"

vec3 v_pos;
vec3 v_normal;
vec4 v_color;
vec4 v_glow;
float v_ambientocclusion;
uint v_flags;
vec3 rayNormal;
vec3 localFace;
vec3 pixelWidth;
#include "_sharedfrag.glsl"
#include "_voxelcolor.glsl"

ivec3 gridSize;
int gridBase;

bool occupied(ivec3 cell, uint mask) {
	if (any(lessThan(cell, ivec3(0))) || any(greaterThanEqual(cell, gridSize * 2))) {
		return false;
	}
	uint entry = wordAt(brickIndex(cell, gridSize, gridBase));
	return entry >= 256u && (entry & (1u << slot(cell))) != 0u;
}

#include "_rayao.glsl"

#define TILEWIDTH 64
#define TILEHEIGHT 36
#pragma constant TileWidth TILEWIDTH
#pragma constant TileHeight TILEHEIGHT
#define TILESTRIDE 8
#pragma constant TileStride TILESTRIDE
layout(binding = 4) uniform sampler2D u_tiles;

bool traceView(vec3 origin, vec3 dir, inout float closest, out Hit hit) {
	ivec2 size = ivec2(TILEWIDTH, TILEHEIGHT);
	ivec2 tile = clamp(ivec2((v_ndc * 0.5 + 0.5) * vec2(size)), ivec2(0), size - 1);
	tile.x *= TILESTRIDE;
	ivec4 indices = ivec4(texelFetch(u_tiles, tile, 0));
	int count = indices.x;
	if (count >= TILESTRIDE * 4) {
		return traceScene(false, origin, dir, closest, hit);
	}
	vec3 inv = reciprocal(dir);
	bool found = false;
	for (int i = 1; i <= count; ++i) {
		// Consume all four entries before fetching another texel.
		if (i % 4 == 0) {
			indices = ivec4(texelFetch(u_tiles, tile + ivec2(i / 4, 0), 0));
		} else {
			indices = indices.yzwx;
		}
		int index = indices.x;
		vec4 lo = nodeData(index);
		vec4 hi = nodeData(index + 1);
		vec2 bounds = interval((lo.xyz - origin) * inv, (hi.xyz - origin) * inv);
		if (bounds.x >= min(bounds.y, closest)) {
			continue;
		}
		Hit candidate;
		if (traceModel(false, int(hi.w), origin, dir, closest, candidate)) {
			hit = candidate;
			found = true;
		}
	}
	return found;
}

#ifdef BVHPAGES
layout(std430, binding = 5) buffer PrimaryHits {
	ivec4 u_hits[];
};

// Mark all pages intersected by the four shadow filter taps.
void requestPages(vec3 world) {
	int layer = shadowCascade(world);
	vec2 uv = calculateShadowUVZ(vec4(world, 1.0), layer).xy;
	ivec2 base = ivec2(floor(uv * u_depthsize - 0.5));
	ivec2 lo = max(base, ivec2(0)) / PAGESIZE;
	ivec2 hi = min(base + 1, ivec2(u_depthsize) - 1) / PAGESIZE;
	for (int y = lo.y; y <= hi.y; ++y) {
		for (int x = lo.x; x <= hi.x; ++x) {
			atomicExchange(u_requests[pageIndex(ivec2(x, y), layer)], uint(u_pages.z));
		}
	}
}
#endif

void main() {
	vec3 origin, dir;
	float dist;
	viewRay(origin, dir, dist);
	vec3 ox = dFdx(origin), oy = dFdy(origin);
	vec3 dx = dFdx(dir), dy = dFdy(dir);
	Hit hit;
#ifdef BVHPAGES
	int pixel = 2 * (int(gl_FragCoord.y) * u_pages.x + int(gl_FragCoord.x));
	if (pixel < 0 || pixel + 1 >= u_hits.length()) {
		discard;
	}
	if (u_pages.w == -1) {
		if (!traceView(origin, dir, dist, hit)) {
			u_hits[pixel] = ivec4(-1);
			discard;
		}
		u_hits[pixel] = ivec4(hit.leaf, hit.address, floatBitsToInt(dist), 0);
		u_hits[pixel + 1] = ivec4(hit.cell, int(dot(hit.face, vec3(1, 2, 3))));
		requestPages(origin + dir * dist);
		discard;
	}
	ivec4 sampleHit = u_hits[pixel];
	if (sampleHit.x < 0) {
		discard;
	}
	if (u_pages.w == -3) {
		requestPages(origin + dir * intBitsToFloat(sampleHit.z));
		discard;
	}
	ivec4 cell = u_hits[pixel + 1];
	hit.leaf = sampleHit.x;
	hit.address = sampleHit.y;
	dist = intBitsToFloat(sampleHit.z);
	hit.cell = cell.xyz;
	hit.face = vec3(equal(abs(cell.www), ivec3(1, 2, 3))) * sign(float(cell.w));
#else
	if (!traceView(origin, dir, dist, hit)) {
		discard;
	}
#endif
	v_lightspacepos = origin + dir * dist;
	vec4 x = nodeData(hit.leaf);
	vec4 y = nodeData(hit.leaf + 1);
	vec4 z = nodeData(hit.leaf + 2);
	vec4 grid = nodeData(hit.leaf + 3);
	vec4 lower = nodeData(hit.leaf + 4);
	vec4 options = nodeData(hit.leaf + 5);
	mat3 nm = mat3(x.xyz, y.xyz, z.xyz);
	vec3 pos = v_lightspacepos * nm + vec3(x.w, y.w, z.w);
	v_pos = pos + lower.xyz;
	gridSize = ivec3(grid.xyz);
	gridBase = int(grid.w) * 256;
	paletteRow = int(lower.w);
	localFace = abs(hit.face);
	vec3 d = dir * nm;
	vec3 slope = d / dot(hit.face, d);
	dx = (ox + dist * dx) * nm;
	dy = (oy + dist * dy) * nm;
	pixelWidth = abs(dx - slope * dot(hit.face, dx)) + abs(dy - slope * dot(hit.face, dy));
	rayNormal = normalize(nm * hit.face);
	uint packedVoxel = wordAt(hit.address);
	voxelMaterial(packedVoxel & 255u, (packedVoxel >> 8u) & 255u, packedVoxel >> 16u, nm,
				  int(options.y), int(options.z), options.x, v_color, v_glow, v_normal, v_flags);
	v_ambientocclusion = faceAO(hit.cell, hit.face, pos, 1u);
	vec4 color = calcColor();
	o_color = vec4(pow(color.rgb, vec3(1.0 / u_gamma)), color.a);
	o_glow = v_glow;
	gl_FragDepth = hitDepth(v_lightspacepos);
}
