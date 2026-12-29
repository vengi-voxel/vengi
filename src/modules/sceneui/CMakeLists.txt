set(LIB sceneui)
engine_add_module(TARGET ${LIB} SRCS SceneUI.h SceneUI.cpp SceneTouch.h SceneTouch.cpp SceneUIAssets.h SceneUIAssets.cpp
	SceneAIView.h SceneAIView.cpp SceneQuality.h SceneQuality.cpp
	SceneFog.h SceneFog.cpp shaders/scenefog.vert shaders/scenefog.frag
	SceneNetworkMenu.h SceneNetworkMenu.cpp
	Leaderboard.h Leaderboard.cpp
	DEPENDENCIES http json network sceneruntime ui voxelrender)
engine_generate_shaders(${LIB} scenefog)

gtest_suite_begin(tests-${LIB} TEMPLATE ${ROOT_DIR}/src/modules/core/tests/main.cpp.in)
gtest_suite_sources(tests-${LIB} tests/LeaderboardTest.cpp tests/GameCameraTest.cpp tests/SceneQualityTest.cpp)
gtest_suite_files(tests-${LIB} shared/font.ttf)
gtest_suite_deps(tests-${LIB} ${LIB} test-app)
gtest_suite_end(tests-${LIB})
