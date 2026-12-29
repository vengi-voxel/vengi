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
flat out vec4 v_color;
flat out vec4 v_style;
flat out vec4 v_effect;

const int ShapeSpark = 2;
const int ShapeRing = 3;
const int ShapeVoxel = 5;

void main() {
	int shape = int(a_style.z + 0.5);
	vec2 axis;
	if (shape == ShapeSpark) {
		vec2 velocity = vec2(a_style.x, a_effect.z);
		axis = dot(velocity, velocity) > 0.0 ? normalize(velocity) : vec2(1.0, 0.0);
	} else {
		axis = vec2(cos(a_style.x), sin(a_style.x));
	}
	mat2 rotation = mat2(axis, vec2(-axis.y, axis.x));
	vec3 world;
	if (shape == ShapeVoxel) {
		vec3 offset = a_corner * vec3(a_style.y, 1.0, a_style.y);
		offset.xz = rotation * offset.xz;
		world = a_centersize.xyz + offset * a_centersize.w;
	} else {
		vec2 rotated = rotation * (a_corner.xy * vec2(a_style.y, 1.0));
		vec3 right = shape == ShapeRing ? vec3(1, 0, 0) : u_right.xyz;
		vec3 up = shape == ShapeRing ? vec3(0, 0, 1) : u_up.xyz;
		world = a_centersize.xyz + (right * rotated.x + up * rotated.y) * a_centersize.w;
	}
	gl_Position = u_viewprojection * vec4(world, 1.0);
	v_lightspacepos = world;
	v_uv = a_corner.xy;
	v_color = a_color;
	v_style = a_style;
	v_effect = a_effect;
}
