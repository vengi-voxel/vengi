set(LIB sceneui)
engine_add_module(TARGET ${LIB} SRCS SceneUI.h SceneUI.cpp SceneThumbnails.h SceneThumbnails.cpp
	DEPENDENCIES sceneruntime ui voxelrender)
