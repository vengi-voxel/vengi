layout(binding = 0) uniform sampler2D u_depth;
layout(binding = 1) uniform sampler2D u_decal;
layout(std140, binding = 3) uniform u_frag {
	mat4 u_unproject;
	float u_opacity;
};

in vec2 v_ndc;
layout(location = 0) out vec4 o_color;

void main() {
	float depth = texelFetch(u_depth, ivec2(gl_FragCoord.xy), 0).r;
#ifndef CLIPDEPTHZ0TO1
	depth = 2.0 * depth - 1.0;
#endif
	vec4 local = u_unproject * vec4(v_ndc, depth, 1.0);
	vec3 p = local.xyz / local.w;
	if (depth >= 1.0 || any(greaterThan(abs(p), vec3(0.5)))) {
		discard;
	}
	vec4 color = texture(u_decal, vec2(0.5 + p.x, 0.5 - p.y));
	o_color = vec4(color.rgb, color.a * u_opacity);
}
