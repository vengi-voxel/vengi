set(LIB voxelrender)
set(SRCS
	BrickGrid.h BrickGrid.cpp
	VoxelBVH.h VoxelBVH.cpp
	WorldGrid.h WorldGrid.cpp
	BuildView.h BuildView.cpp
	BuildViewRenderer.h BuildViewRenderer.cpp
	CameraMovement.h CameraMovement.cpp
	DecalRenderer.h DecalRenderer.cpp
	SceneGraphRenderer.cpp SceneGraphRenderer.h
	Shadow.h Shadow.cpp
	RawVolumeRenderer.cpp RawVolumeRenderer.h
	RaycastRenderer.cpp RaycastRenderer.h
	RenderContext.cpp RenderContext.h
	RenderFrame.h
	RenderState.cpp RenderState.h
	RenderUtil.cpp RenderUtil.h
	ShaderAttribute.h
	ImageGenerator.h ImageGenerator.cpp
)
set(SHADERS
	bvh
	bvhshadow
	bvhpages
	bvhpageshadow
	bvhoit
	raycast
	raycastdirect
	raycastshadow
	raycastsolid
	raylight
	raybounce
	decal
	buildview
	voxel
	voxeldepth
	voxelnorm
	voxeloit
	voxelnormoit
	oit
	shadowmap
)
set(SRCS_SHADERS
	shaders/_bvh.glsl
	shaders/_bvhvertex.glsl
	shaders/_rayao.glsl
	shaders/_lighting.glsl
	shaders/_raydepth.glsl
	shaders/_world.glsl
	shaders/_brick.glsl
	shaders/_traverse.glsl
	shaders/_raybounds.glsl
	shaders/_rayhit.glsl
	shaders/_rayopaque.glsl
	shaders/_rayvolume.glsl
	shaders/_voxelcolor.glsl
	shaders/_voxelmaterial.glsl
	shaders/_palette.glsl
	shaders/_shared.glsl
	shaders/_sharedvert.glsl
	shaders/_voxeltransform.glsl
	shaders/_sharedfrag.glsl
	shaders/_scenelights.glsl
	shaders/_tonemapping.glsl
	shaders/_random.glsl
	shaders/_sampling.glsl
	shaders/_brdf.glsl
	shaders/_sobol.glsl
)
foreach (SHADER ${SHADERS})
	list(APPEND SRCS_SHADERS "shaders/${SHADER}.vert")
	list(APPEND SRCS_SHADERS "shaders/${SHADER}.frag")
endforeach()

engine_add_module(TARGET ${LIB} SRCS ${SRCS} ${SRCS_SHADERS} DEPENDENCIES render scenegraph)
engine_generate_shaders(${LIB} ${SHADERS})

set(TEST_SRCS
	tests/BuildViewTest.cpp
	tests/BuildVideoTest.cpp
	tests/CameraMovementTest.cpp
	tests/VoxelRenderShaderTest.cpp
	tests/RenderUtilTest.cpp
	tests/SceneGraphRendererTest.cpp
)

gtest_suite_begin(tests-${LIB} TEMPLATE ${ROOT_DIR}/src/modules/core/tests/main.cpp.in)
gtest_suite_sources(tests-${LIB} ${TEST_SRCS})
gtest_suite_files(tests-${LIB} ${TEST_FILES})
gtest_suite_deps(tests-${LIB} ${LIB} test-app)
gtest_suite_end(tests-${LIB})

if (USE_BENCHMARKS)
	set(BENCHMARK_SRCS
		benchmarks/SceneGraphRendererBenchmark.cpp
	)
	engine_add_executable(TARGET benchmarks-${LIB} SRCS ${BENCHMARK_SRCS} NOINSTALL)
	engine_target_link_libraries(TARGET benchmarks-${LIB} DEPENDENCIES benchmark-app ${LIB})
endif()
