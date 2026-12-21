set(LIB voxelgenerator)

set(LUA_SRCS
	scripts/modules/perlin.lua
	scripts/modules/volume.lua
	scripts/modules/JSON.lua
	scripts/modules/stb_aos.lua
	scripts/modules/tree_utils.lua
	scripts/modules/url.lua
	scripts/modules/util.lua
	scripts/align.lua
	scripts/anim_export.lua
	scripts/anim_import.lua
	scripts/animate.lua
	scripts/animate_quadruped.lua
	scripts/aos_caves.lua
	scripts/aos_forest-river.lua
	scripts/aos_incomplete-fortress.lua
	scripts/aos_rainbow-towers.lua
	scripts/aos_sinc.lua
	scripts/aos_slope.lua
	scripts/clouds.lua
	scripts/colosseum.lua
	scripts/compaction.lua
	scripts/cover.lua
	scripts/delete-rgb.lua
	scripts/dnahelix.lua
	scripts/erode.lua
	scripts/fillhollow.lua
	scripts/fillz.lua
	scripts/flatten.lua
	scripts/gameoflife.lua
	scripts/genland.lua
	scripts/desertrocks.lua
	scripts/gradient.lua
	scripts/grass.lua
	scripts/grid.lua
	scripts/house.lua
	scripts/imageasvolume.lua
	scripts/lego_studs.lua
	scripts/mandelbulb.lua
	scripts/maze.lua
	scripts/meshy.lua
	scripts/move.lua
	scripts/mushroom.lua
	scripts/newelstair.lua
	scripts/noise.lua
	scripts/noise-builtin.lua
	scripts/palette-brighten.lua
	scripts/planet.lua
	scripts/potplant.lua
	scripts/pyramid.lua
	scripts/remapcolors.lua
	scripts/replacecolor.lua
	scripts/replacepalette.lua
	scripts/rope.lua
	scripts/resize.lua
	scripts/shadow.lua
	scripts/similarcolor.lua
	scripts/slice.lua
	scripts/smooth.lua
	scripts/splitcolor.lua
	scripts/splitobjects.lua
	scripts/terrain-coloring.lua
	scripts/thicken.lua
	scripts/tree_americanbeech.lua
	scripts/tree_americanelm.lua
	scripts/tree_araucaria.lua
	scripts/tree_balsamfir.lua
	scripts/tree_baobab.lua
	scripts/tree_birch.lua
	scripts/tree_bonsai.lua
	scripts/tree_blackwillow.lua
	scripts/tree_branchellipsis.lua
	scripts/tree_butternut.lua
	scripts/tree_cherry.lua
	scripts/tree_cone.lua
	scripts/tree_cube.lua
	scripts/tree_cubesidecubes.lua
	scripts/tree_dome.lua
	scripts/tree_domehanging.lua
	scripts/tree_ellipsis.lua
	scripts/tree_fir.lua
	scripts/tree_hawthorn.lua
	scripts/tree_palm.lua
	scripts/tree_pine.lua
	scripts/tree_redmaple.lua
	scripts/tree_tulip.lua
)
engine_add_module(TARGET ${LIB}-lua LUA_SRCS ${LUA_SRCS})

set(SRCS
	Genland.h Genland.cpp
	ShapeGenerator.h
	LSystem.h LSystem.cpp
	LUAApi.h LUAApi.cpp
)
engine_add_module(TARGET ${LIB} SRCS ${SRCS} DEPENDENCIES voxelutil voxelfont voxelformat noise commonlua sceneruntime json)

set(TEST_SRCS
	tests/GenlandTest.cpp
	tests/LSystemTest.cpp
	tests/LUAApiTest.cpp
	tests/ShapeGeneratorTest.cpp
)

set(TEST_FILES
	minigolf/checkpoints.lua
	minigolf/courses.lua
	minigolf/hazards.lua
	minigolf/scenery.lua
	minigolf/powerups.lua
	minigolf/putt.lua
	minigolf/windmill.lua
	shared/font.ttf
	testvoxelgenerator/cone.qb
	testvoxelgenerator/cube.qb
	testvoxelgenerator/cylinder.qb
	testvoxelgenerator/dome.qb
	testvoxelgenerator/ellipse.qb
	tests/test-heightmap-dm.png
	tests/test-heightmap.png
)

gtest_suite_begin(tests-${LIB} TEMPLATE ${ROOT_DIR}/src/modules/core/tests/main.cpp.in)
gtest_suite_sources(tests-${LIB} ${TEST_SRCS})
gtest_suite_files(tests-${LIB} ${TEST_FILES})
gtest_suite_lua_sources(tests-${LIB} ${LUA_SRCS})
gtest_suite_deps(tests-${LIB} ${LIB} voxelformat ${LIB}-lua test-app)
gtest_suite_end(tests-${LIB})

if (USE_BENCHMARKS)
	set(BENCHMARK_SRCS
		benchmarks/ShapeGeneratorBenchmark.cpp
	)
	engine_add_executable(TARGET benchmarks-${LIB} SRCS ${BENCHMARK_SRCS} NOINSTALL)
	engine_target_link_libraries(TARGET benchmarks-${LIB} DEPENDENCIES benchmark-app ${LIB})
endif()
