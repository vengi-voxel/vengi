set(SRCS
	AABB.h
	AlignedVec4f.h
	AlignedVec4i.h
	Axes.h
	Axis.h Axis.cpp
	Bezier.h
	BVec2.h
	BVec3.h
	BVec4.h
	Constants.h
	Conversions.h
	CoordinateSystem.h
	CoordinateSystemUtil.h CoordinateSystemUtil.cpp
	Easing.h
	Frustum.h Frustum.cpp
	Functions.h Functions.cpp
	Mat2f.h
	Mat3d.h
	Mat3f.h
	Mat3x4f.h
	Mat4f.h
	Mat4Ops.h
	Mat4x3f.h
	Math.cpp
	OBB.h
	Octree.h Octree.cpp
	Plane.h Plane.cpp
	Polar.h
	Print.h
	QuadTree.h
	Quatf.h Quatf.cpp
	QuatOps.h
	Random.h Random.cpp
	Ray.h
	Rect.h
	Scalar.h
	SDF.h SDF.cpp
	Tri.h Tri.cpp
	TriangleAABB.h TriangleAABB.cpp
	U8Vec3.h
	U8Vec4.h
	U16Vec3.h
	Vec2d.h
	Vec2f.h
	Vec2i.h
	Vec2u.h
	Vec3d.h
	Vec3f.h
	Vec3i.h
	Vec3u.h
	Vec4d.h
	Vec4f.h
	Vec4i.h
	Vec4u.h
	VecOf.h
)
engine_source_optimize(TriangleAABB.cpp)
set(LIB math)
engine_add_module(TARGET ${LIB} SRCS ${SRCS} DEPENDENCIES core color)

set(TEST_SRCS
	tests/AABBTest.cpp
	tests/AxisTest.cpp
	tests/BezierTest.cpp
	tests/CoordinateSystemTest.cpp
	tests/EasingTest.cpp
	tests/FrustumTest.cpp
	tests/MathTest.cpp
	tests/OBBTest.cpp
	tests/OctreeTest.cpp
	tests/PlaneTest.cpp
	tests/QuadTreeTest.cpp
	tests/RandomTest.cpp
	tests/RayTest.cpp
	tests/TriangleAABBTest.cpp
	tests/RectTest.cpp
	tests/TriTest.cpp
)

gtest_suite_begin(tests-${LIB} TEMPLATE ${ROOT_DIR}/src/modules/core/tests/main.cpp.in)
gtest_suite_sources(tests-${LIB} ${TEST_SRCS})
gtest_suite_deps(tests-${LIB} ${LIB} test-app)
gtest_suite_end(tests-${LIB})

if (USE_BENCHMARKS)
	set(BENCHMARK_SRCS
		benchmarks/OBBBenchmark.cpp
		benchmarks/OctreeBenchmark.cpp
		benchmarks/TriBenchmark.cpp
		benchmarks/TriangleAABBBenchmark.cpp
	)
	engine_add_executable(TARGET benchmarks-${LIB} SRCS ${BENCHMARK_SRCS} NOINSTALL)
	engine_target_link_libraries(TARGET benchmarks-${LIB} DEPENDENCIES benchmark-app ${LIB})
endif()
