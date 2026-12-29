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
