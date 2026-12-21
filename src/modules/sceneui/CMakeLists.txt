set(LIB sceneui)
engine_add_module(TARGET ${LIB} SRCS SceneUI.h SceneUI.cpp SceneTouch.h SceneTouch.cpp SceneThumbnails.h SceneThumbnails.cpp
	SceneNetworkMenu.h SceneNetworkMenu.cpp
	Leaderboard.h Leaderboard.cpp
	DEPENDENCIES http json network sceneruntime ui voxelrender)
