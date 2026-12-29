layout (location = 0) in vec3 a_pos;
#include "_voxeltransform.glsl"

void main(void) {
	vec4 pos = getModelMatrix() * vec4(a_pos, 1.0);
	gl_Position = u_viewprojection * pos;
}
