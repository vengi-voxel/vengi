// PaletteMaxColors
#define MATERIALCOLORS 256
// NormalPaletteMaxNormals + NORMAL_PALETTE_OFFSET
#define NORMALS 256
layout(std140, binding = 0) uniform u_vert {
	vec4 u_materialcolor[MATERIALCOLORS];
	vec4 u_normals[NORMALS];
	vec4 u_glowcolor[MATERIALCOLORS];
	mat4 u_viewprojection;
	mat4 u_model;
	int u_gray;
	int u_locked;
	int u_vertrenderoutline;
	int u_shownormals;
	float u_opacity;
	// 1 = read per-draw model/flags from the draw-instance SSBO (multi-draw batches).
	// 0 = use u_model/u_gray/... (unique meshes; avoids a useless SSBO update per draw).
	int u_usedrawinstances;
};
