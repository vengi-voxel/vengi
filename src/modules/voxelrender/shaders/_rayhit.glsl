#define RAYCAST
#include "_rayvolume.glsl"
#include "_shared.glsl"
#include "_palette.glsl"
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
vec3 originDx, originDy, dirDx, dirDy;
#include "_sharedfrag.glsl"
#include "_voxelcolor.glsl"

int vertexAO(bool x, bool y, ivec3 diagonal, uint mask) {
	if (x && y) {
		return 0;
	}
	bool corner = (u_binary == 0 || !(x || y)) && occupied(diagonal, mask);
	return 3 - int(x) - int(y) - int(corner);
}

float faceAO(ivec3 cell, vec3 normal, vec3 pos, uint mask) {
	ivec3 n = ivec3(normal);
	ivec3 p = cell + n;
	ivec3 x = abs(n.yzx);
	ivec3 y = abs(n.zxy);
	bool l = occupied(p - x, mask);
	bool r = occupied(p + x, mask);
	bool b = occupied(p - y, mask);
	bool t = occupied(p + y, mask);
	int lb = vertexAO(l, b, p - x - y, mask);
	int rb = vertexAO(r, b, p + x - y, mask);
	int lt = vertexAO(l, t, p - x + y, mask);
	int rt = vertexAO(r, t, p + x + y, mask);
	vec3 f = clamp(pos - vec3(cell), 0.0, 1.0);
	vec2 uv = vec2(dot(f, vec3(x)), dot(f, vec3(y)));
	// Interpolate over the same diagonal as the cubic face triangles.
	if (lb + rt < lt + rb) {
		uv.x = 1.0 - uv.x;
		int tmp = lb; lb = rb; rb = tmp;
		tmp = lt; lt = rt; rt = tmp;
	}
	return (1.0 - max(uv.x, uv.y)) * aovalues[lb] + min(uv.x, uv.y) * aovalues[rt]
		+ abs(uv.x - uv.y) * aovalues[uv.x > uv.y ? rb : lt];
}

void primaryRay(out vec3 origin, out vec3 dir, out float maxDist) {
	cameraRay(origin, dir, maxDist);
	originDx = dFdx(origin);
	originDy = dFdy(origin);
	dirDx = dFdx(dir);
	dirDy = dFdy(dir);
}

vec4 shadeHit(vec3 pos, vec3 dir, float dist, ivec3 cell, uint index, vec3 face, uint mask, out mat3 nm) {
	v_pos = u_lower + pos * u_step;
	v_lightspacepos = (u_models[v_instance] * vec4(v_pos, 1.0)).xyz;
	nm = transpose(inverse(mat3(u_models[v_instance])));
	// Intersect the neighboring rays with this plane. Screen derivatives inside
	// a divergent traversal would mix different voxels and even different faces.
	localFace = abs(face);
	vec3 dx = originDx + dist * dirDx;
	vec3 dy = originDy + dist * dirDy;
	vec3 slope = dir / dot(face, dir);
	pixelWidth = (abs(dx - slope * dot(face, dx)) + abs(dy - slope * dot(face, dy))) * u_step;
	rayNormal = normalize(nm * face);
	voxelMaterial(index & 255u, (index >> 8u) & 255u, (index >> 16u) & 255u, nm,
				  int(u_options[v_instance].y), int(u_options[v_instance].z), u_options[v_instance].x, v_color, v_glow, v_normal, v_flags);
	v_ambientocclusion = faceAO(cell, face, pos, mask);
	vec4 color = calcColor();
	color.rgb = pow(color.rgb, vec3(1.0 / u_gamma));
	return color;
}
