layout(binding = 0) uniform sampler2D u_scene;
layout(binding = 1) uniform sampler2D u_depth;
layout(binding = 2) uniform sampler2D u_visibility;
layout(std140, binding = 3) uniform u_frag {
	mat4 u_unproject;
	vec4 u_origin;
	vec4 u_invCell;
};

in vec2 v_ndc;
layout(location = 0) out vec4 o_color;

void main() {
	ivec2 pixel = ivec2(gl_FragCoord.xy);
	vec4 color = texelFetch(u_scene, pixel, 0);
	float depth = texelFetch(u_depth, pixel, 0).r;
	if (depth >= 1.0) {
		o_color = color;
		return;
	}
#ifndef CLIPDEPTHZ0TO1
	depth = depth * 2.0 - 1.0;
#endif
	vec4 world = u_unproject * vec4(v_ndc, depth, 1.0);
	vec3 cell = (world.xyz / world.w - u_origin.xyz) * u_invCell.xyz;
	float layers = u_invCell.w;
	float layer = clamp(floor(cell.y), 0.0, layers - 1.0);
	vec2 size = vec2(textureSize(u_visibility, 0));
	float rows = size.y / layers;
	vec2 uv = vec2(cell.x, layer * rows + clamp(cell.z, 0.5, rows - 0.5)) / size;
	float visibility = texture(u_visibility, uv).r;
	float luma = dot(color.rgb, vec3(0.2126, 0.7152, 0.0722));
	vec3 chart = vec3(0.045, 0.07, 0.10) + luma * vec3(0.09, 0.12, 0.15);
	vec3 fog = mix(color.rgb, chart, mix(0.5, 0.3, smoothstep(0.0, 0.5, visibility)));
	o_color = vec4(mix(fog, color.rgb, smoothstep(0.5, 1.0, visibility)), color.a);
}
