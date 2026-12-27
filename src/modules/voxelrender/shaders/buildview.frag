in vec4 v_color;
in vec3 v_normal;
in float v_lit;

layout(location = 0) out vec4 o_color;
layout(location = 1) out vec4 o_glow;

void main() {
	float ambient = 0.35;
	float diffuse = 0.65 * v_lit;
	o_color = vec4(v_color.rgb * (ambient + diffuse), v_color.a);
	o_glow = vec4(0.0);
}
