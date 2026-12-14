vec4 lineQuad(vec4 clip0, vec4 clip1, float corner, vec3 viewport, out float edge, out float halfWidth) {
	float w0 = clip0.w;
	float w1 = clip1.w;
	if (abs(w0) < 1.0e-5) {
		w0 = 1.0e-5;
	}
	if (abs(w1) < 1.0e-5) {
		w1 = 1.0e-5;
	}

	vec2 screen = max(viewport.xy, vec2(1.0));
	vec2 ndc0 = clip0.xy / w0;
	vec2 ndc1 = clip1.xy / w1;
	vec2 dirPx = (ndc1 - ndc0) * screen * 0.5;
	float len = length(dirPx);
	vec2 n = (len > 1.0e-3) ? vec2(-dirPx.y, dirPx.x) / len : vec2(0.0, 1.0);

	float along = step(1.5, corner);
	float side = (corner < 0.5 || corner > 2.5) ? -1.0 : 1.0;
	float halfPixels = max(viewport.z, 1.0) * 0.5;
	float expand = halfPixels + 0.75;

	vec4 clip = mix(clip0, clip1, along);
	vec2 offsetNdc = n * side * expand * 2.0 / screen;
	clip.xy += offsetNdc * clip.w;

	edge = side * expand;
	halfWidth = halfPixels;
	return clip;
}
