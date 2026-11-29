project(testparticle)
engine_add_executable(TARGET ${PROJECT_NAME} SRCS TestParticle.cpp WINDOWED NOINSTALL)
engine_target_link_libraries(TARGET ${PROJECT_NAME} DEPENDENCIES testcore voxelrender particle-render)
