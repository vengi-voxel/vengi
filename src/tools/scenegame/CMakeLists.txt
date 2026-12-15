project(scenegame)

engine_add_executable(TARGET ${PROJECT_NAME} SRCS SceneGame.cpp WINDOWED DESCRIPTION "VENGI Scene Player")
engine_target_link_libraries(TARGET ${PROJECT_NAME} DEPENDENCIES ui voxelrender voxelformat sceneruntime sound particle-render)
