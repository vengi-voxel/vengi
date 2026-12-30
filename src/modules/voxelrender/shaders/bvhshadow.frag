#define BVHSHADOW
#include "_bvh.glsl"

void main() {
#ifdef BVHPAGES
	ivec2 page = ivec2(gl_FragCoord.xy) / PAGESIZE;
	if (u_requests[pageIndex(page, u_pages.w)] != uint(u_pages.z)) {
		discard;
	}
#endif
	vec3 origin, dir;
	float dist;
	viewRay(origin, dir, dist);
	Hit hit;
	if (!traceScene(true, origin, dir, dist, hit)) {
		discard;
	}
	gl_FragDepth = hitDepth(origin + dir * dist);
}
