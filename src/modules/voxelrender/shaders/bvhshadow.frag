#define BVHSHADOW
#include "_bvh.glsl"

void main() {
#ifdef BVHPAGES
	ivec2 page = ivec2(gl_FragCoord.xy) / PAGESIZE;
	int index = pageIndex(page, u_pages.w);
	uint stamp = uint(abs(u_pages.z));
	if (u_requests[index] != stamp || (u_pages.z < 0 && u_requests[index ^ 1] == stamp - 1u)) {
		discard;
	}
#endif
	vec3 origin, dir;
	float dist;
	viewRay(origin, dir, dist);
	Hit hit;
	if (!traceScene(true, origin, dir, dist, hit)) {
#ifdef BVHPAGES
		// A new request must also overwrite old depths when the ray misses.
		gl_FragDepth = 1.0;
		return;
#else
		discard;
#endif
	}
	gl_FragDepth = hitDepth(origin + dir * dist);
}
