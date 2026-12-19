layout(location = 0) in vec3 a_corner;
layout(location = 1) in vec4 a_centersize;
layout(location = 2) in vec4 a_color;
layout(location = 3) in vec4 a_style;
layout(location = 4) in vec4 a_effect;

layout(std140, binding = 4) uniform u_vert {
	mat4 u_viewprojection;
	vec4 u_right;
	vec4 u_up;
};

out vec2 v_uv;
out vec3 v_lightspacepos;
out vec4 v_color;
out vec4 v_style;
out vec4 v_effect;

const int ShapeRing = 3;
const int ShapeVoxel = 5;

void main() {
	vec2 corner = a_corner.xy * vec2(a_style.y, 1.0);
	float c = cos(a_style.x);
	float s = sin(a_style.x);
	vec2 rotated = mat2(c, s, -s, c) * corner;
	vec3 right = (int(a_style.z + 0.5) == ShapeRing) ? vec3(1, 0, 0) : u_right.xyz;
	vec3 up = (int(a_style.z + 0.5) == ShapeRing) ? vec3(0, 0, 1) : u_up.xyz;
	vec3 world = a_centersize.xyz + (right * rotated.x + up * rotated.y) * a_centersize.w;
	if (int(a_style.z + 0.5) == ShapeVoxel) {
		vec3 offset = a_corner * vec3(a_style.y, 1.0, a_style.y);
		offset.xz = mat2(c, s, -s, c) * offset.xz;
		world = a_centersize.xyz + offset * a_centersize.w;
	}
	gl_Position = u_viewprojection * vec4(world, 1.0);
	v_lightspacepos = world;
	v_uv = a_corner.xy;
	v_color = a_color;
	v_style = a_style;
	v_effect = a_effect;
}
