layout(binding = 0) uniform sampler2D u_depth;
layout(binding = 5) uniform sampler2D u_sprite;
layout(std140, binding = 3) uniform u_params {
	mat4 u_inverseprojection;
	int u_lit;
	vec4 u_viewport; // xy = inverse dimensions, z = soft depth enabled
};

in vec2 v_uv;
flat in vec4 v_color;
flat in vec4 v_style;
flat in vec4 v_effect;
#include "_sharedfrag.glsl"

float hash(vec2 p) {
	return fract(sin(dot(p, vec2(127.1, 311.7))) * 43758.5453);
}

float noise(vec2 p) {
	vec2 i = floor(p);
	vec2 f = fract(p);
	f = f * f * (3.0 - 2.0 * f);
	return mix(mix(hash(i), hash(i + vec2(1, 0)), f.x), mix(hash(i + vec2(0, 1)), hash(i + vec2(1, 1)), f.x), f.y);
}

float depthDistance(float depth, vec2 uv) {
	float z = mix(depth * 2.0 - 1.0, depth, u_viewport.w);
	vec4 p = u_inverseprojection * vec4(uv * 2.0 - 1.0, z, 1.0);
	return -p.z / p.w;
}

void main() {
	float r2 = dot(v_uv, v_uv);
	if (v_style.z < 3.5 && r2 >= 1.0) {
		discard;
	}
	float n = 0.0;
	if (v_style.z < 1.5) {
		n = noise(v_uv * 4.0 + v_effect.z * 17.0 + vec2(v_effect.y * 1.7, -v_effect.y * 2.1));
		n = n * 0.65 + noise(v_uv * 9.0 - v_effect.z * 11.0 - v_effect.y) * 0.35;
	}
	float alpha;
	vec3 color = v_color.rgb;
	bool lit = u_lit != 0 && v_effect.x <= 0.0 && int(v_effect.w + 0.5) != 1;
	vec3 normal = vec3(0.0, 1.0, 0.0);
	if (v_style.z < 0.5) {
		float flame = max(0.0, 1.0 - r2);
		alpha = smoothstep(0.05, 0.65, flame * (0.45 + n));
		color += vec3(1.2, 0.65, 0.15) * pow(flame, 4.0) * (1.0 - v_effect.y);
	} else if (v_style.z < 1.5) {
		alpha = (1.0 - smoothstep(0.2, 1.0, sqrt(r2) + n * 0.24)) * mix(0.45, 1.0, n);
		color *= mix(0.65, 1.2, n);
	} else if (v_style.z < 2.5) {
		alpha = (1.0 - r2) * (1.0 - r2);
	} else if (v_style.z < 3.5) {
		float r = sqrt(r2);
		float width = max(fwidth(r), 0.025);
		alpha = 1.0 - smoothstep(0.035, 0.035 + width, abs(r - 0.76));
	} else if (v_style.z > 4.5) {
		normal = normalize(cross(dFdx(v_lightspacepos), dFdy(v_lightspacepos)));
		if (lit) {
			vec3 toCamera = u_cameradir.w != 0.0 ? -u_cameradir.xyz : u_camerapos.xyz - v_lightspacepos;
			if (dot(normal, toCamera) < 0.0) {
				normal = -normal;
			}
		} else {
			color *= dot(abs(normal), vec3(0.68, 1.0, 0.84));
		}
		alpha = 1.0;
	} else {
		vec4 sprite = texture(u_sprite, v_uv * 0.5 + 0.5);
		alpha = sprite.a;
		color *= sprite.rgb;
	}
	if (lit) {
		color = pow(shadeLit(normal, color, 1.0), vec3(1.0 / u_gamma));
	}
	alpha *= clamp(v_color.a, 0.0, 1.0);
	if (u_viewport.z > 0.5 && v_style.w > 0.0) {
		vec2 uv = gl_FragCoord.xy * u_viewport.xy;
		float sceneDepth = texture(u_depth, uv).r;
		float gap = depthDistance(sceneDepth, uv) - depthDistance(gl_FragCoord.z, uv);
		alpha *= clamp(gap / v_style.w, 0.0, 1.0);
	}
	if (alpha < 0.002) {
		discard;
	}
	if (v_effect.w > 1.5 && v_effect.w < 2.5) {
		if (alpha < 0.5) {
			discard;
		}
		alpha = 1.0;
	}
	if (v_effect.w > 2.5 && v_effect.w < 3.5) {
		color *= alpha;
	}
	o_color = vec4(color, alpha);
	o_glow = vec4(color * max(v_effect.x, 0.0), alpha);
}
