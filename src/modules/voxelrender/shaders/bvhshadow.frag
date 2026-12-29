#define BVH_SHADOW
#include "_bvh.glsl"

void main() {
	vec3 origin, dir;
	float dist;
	viewRay(origin, dir, dist);
	Hit hit;
	if (!traceScene(origin, dir, dist, hit)) {
		discard;
	}
	gl_FragDepth = hitDepth(origin + dir * dist);
}
