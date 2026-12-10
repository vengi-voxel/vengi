set(LIB gis)
set(SRCS
	GMLParser.h GMLParser.cpp
	GlobeProjection.h
	OSMParser.h OSMParser.cpp
	OSMDataLoader.h OSMDataLoader.cpp
	OSMSelection.h OSMSelection.cpp
)
engine_add_module(TARGET ${LIB} SRCS ${SRCS} DEPENDENCIES http io json math tinyxml2)

set(TEST_SRCS
	tests/OSMTest.cpp
)
gtest_suite_begin(tests-${LIB} TEMPLATE ${ROOT_DIR}/src/modules/core/tests/main.cpp.in)
gtest_suite_sources(tests-${LIB} ${TEST_SRCS})
gtest_suite_deps(tests-${LIB} ${LIB} test-app)
gtest_suite_end(tests-${LIB})
