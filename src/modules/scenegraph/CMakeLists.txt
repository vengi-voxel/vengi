set(LIB scenegraph)
set(SRCS
	CollisionNode.h CollisionNode.cpp
	CoordinateSystemUtil.h CoordinateSystemUtil.cpp
	FrameTransform.h FrameTransform.cpp
	FrameTransformCache.h FrameTransformCache.cpp
	IKConstraint.h IKConstraint.cpp
	IKSolver.h IKSolver.cpp
	JsonExporter.h JsonExporter.cpp
	Physics.h Physics.cpp
	SceneGraph.h SceneGraph.cpp
	ScenePhysics.h ScenePhysics.cpp
	SceneGraphImage.h SceneGraphImage.cpp
	SceneGraphBodyPart.h SceneGraphBodyPart.cpp
	SceneGraphAnimation.h
	SceneGraphKeyFrame.h
	SceneGraphNode.h SceneGraphNode.cpp
	SceneGraphNodeBlob.h
	SceneGraphNodeCamera.h SceneGraphNodeCamera.cpp
	SceneGraphNodeData.h SceneGraphNodeData.cpp
	SceneGraphNodeLight.h SceneGraphNodeLight.cpp
	SceneGraphNodeParticleEmitter.h SceneGraphNodeParticleEmitter.cpp
	SceneGraphNodeProperties.h
	SceneGraphNodeType.h
	SceneGraphNodeValueCache.h
	SceneGraphTransform.h SceneGraphTransform.cpp
	SceneGraphUtil.h SceneGraphUtil.cpp
	SceneUtil.h SceneUtil.cpp
	SceneGraphListener.h
)
engine_add_module(TARGET ${LIB} SRCS ${SRCS} DEPENDENCIES voxelutil)
target_link_libraries(${LIB} PRIVATE sdl3)

set(TEST_SRCS
	tests/FrameTransformTest.cpp
	tests/IKSolverTest.cpp
	tests/JsonExporterTest.cpp
	tests/PhysicsTest.cpp
	tests/SceneGraphTest.cpp
	tests/SceneGraphImageTest.cpp
	tests/SceneGraphScriptTest.cpp
	tests/SceneGraphNodeDataTest.cpp
	tests/SceneGraphNodeParticleEmitterTest.cpp
	tests/SceneGraphBodyPartTest.cpp
	tests/SceneGraphTransformTest.cpp
	tests/SceneGraphNodeValueCacheTest.cpp
	tests/SceneGraphUtilTest.cpp
	tests/SceneUtilTest.cpp
	tests/TestHelper.h
)

gtest_suite_begin(tests-${LIB} TEMPLATE ${ROOT_DIR}/src/modules/core/tests/main.cpp.in)
gtest_suite_sources(tests-${LIB} ${TEST_SRCS})
gtest_suite_files(tests-${LIB} ${TEST_FILES})
gtest_suite_deps(tests-${LIB} ${LIB} test-app video sceneruntime)
gtest_suite_end(tests-${LIB})

if (USE_BENCHMARKS)
	set(BENCHMARK_SRCS
		benchmarks/PhysicsBenchmark.cpp
		benchmarks/SceneGraphBenchmark.cpp
		benchmarks/SceneGraphLUABenchmark.cpp
	)
	engine_add_executable(TARGET benchmarks-${LIB} SRCS ${BENCHMARK_SRCS} NOINSTALL)
	engine_target_link_libraries(TARGET benchmarks-${LIB} DEPENDENCIES benchmark-app ${LIB} sceneruntime)
endif()
