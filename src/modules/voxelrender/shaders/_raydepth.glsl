vec3 unproject(ivec2 pixel, float depth, vec2 scale) {
	vec2 ndc = (vec2(pixel) + 0.5) * scale - 1.0;
#ifdef CLIPORIGINUPPERLEFT
	ndc.y = -ndc.y;
#endif
#ifndef CLIPDEPTHZ0TO1
	depth = depth * 2.0 - 1.0;
#endif
	vec4 p = u_unproject * vec4(ndc, depth, 1.0);
	return p.xyz / max(p.w, 1e-8);
}

// Use the closer neighbor at silhouettes to avoid normals that span two objects.
vec3 tangentAt(ivec2 pixel, ivec2 axis, ivec2 last, vec2 scale, vec3 point) {
	ivec2 a = max(pixel - axis, ivec2(0));
	ivec2 b = min(pixel + axis, last);
	vec3 left = point - unproject(a, texelFetch(u_depth, a, 0).r, scale);
	vec3 right = unproject(b, texelFetch(u_depth, b, 0).r, scale) - point;
	return dot(left, left) < dot(right, right) ? left : right;
}
