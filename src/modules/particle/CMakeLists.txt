set(LIB particle)

engine_add_module(TARGET ${LIB} SRCS ParticleData.cpp Particle.h ParticleSystem.h ParticleSystem.cpp DEPENDENCIES image scenegraph)

engine_add_module(TARGET particle-render SRCS Particle.cpp ParticleRenderer.h ParticleRenderer.cpp shaders/particle.vert shaders/particle.frag DEPENDENCIES particle voxelrender)

engine_generate_shaders(particle-render particle particlebvh)

gtest_suite_begin(tests-${LIB} TEMPLATE ${ROOT_DIR}/src/modules/core/tests/main.cpp.in)
gtest_suite_sources(tests-${LIB} tests/ParticleTest.cpp tests/ParticleSystemTest.cpp)
gtest_suite_deps(tests-${LIB} particle-render test-app)
gtest_suite_files(tests-${LIB} tests/particle-interlaced.png)
gtest_suite_end(tests-${LIB})

if (USE_BENCHMARKS)
	engine_add_executable(TARGET benchmarks-particle-render SRCS benchmarks/ParticleRendererBenchmark.cpp NOINSTALL)
	engine_target_link_libraries(TARGET benchmarks-particle-render DEPENDENCIES benchmark-app particle-render)
endif()
