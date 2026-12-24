project(scenegame)

if (EMSCRIPTEN)
	set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/loader.html")
	file(READ "${CMAKE_CURRENT_SOURCE_DIR}/loader.html" SCENE_LOADER)
endif()

engine_add_executable(TARGET ${PROJECT_NAME} SRCS SceneGame.cpp WINDOWED DESCRIPTION "VENGI Scene Player")
engine_target_link_libraries(TARGET ${PROJECT_NAME} DEPENDENCIES sceneui voxelrender voxelformat sound particle-render)
