set(LIB sceneui)
engine_add_module(TARGET ${LIB} SRCS SceneUI.h SceneUI.cpp SceneTouch.h SceneTouch.cpp SceneThumbnails.h SceneThumbnails.cpp
	SceneNetworkMenu.h SceneNetworkMenu.cpp
	DEPENDENCIES network sceneruntime ui voxelrender)
