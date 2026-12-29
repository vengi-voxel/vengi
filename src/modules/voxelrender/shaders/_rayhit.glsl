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

#include "_rayao.glsl"

void primaryRay(out vec3 origin, out vec3 dir, out float maxDist) {
	cameraRay(origin, dir, maxDist);
	originDx = dFdx(origin);
	originDy = dFdy(origin);
	dirDx = dFdx(dir);
	dirDy = dFdy(dir);
}

vec4 shadeHit(vec3 pos, vec3 dir, float dist, ivec3 cell, uint index, vec3 face, uint mask) {
	v_pos = u_lower + pos * u_step;
	v_lightspacepos = (u_models[v_instance] * vec4(v_pos, 1.0)).xyz;
	mat3 nm = transpose(inverse(mat3(u_models[v_instance])));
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
