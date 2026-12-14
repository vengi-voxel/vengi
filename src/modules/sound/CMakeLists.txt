set(SRCS
	SoundConfig.h
	SoundManager.h SoundManager.cpp
	external/stb_vorbis.c
)

set(LIB sound)
engine_add_module(TARGET ${LIB} SRCS ${SRCS} DEPENDENCIES core app)

# stb_vorbis 1.22, upstream commit 1ee679ca2ef753a528db5ba6801e1067b40481b8.
set_source_files_properties(external/stb_vorbis.c PROPERTIES COMPILE_DEFINITIONS STB_VORBIS_NO_STDIO)
engine_source_optimize(external/stb_vorbis.c)

gtest_suite_begin(tests-${LIB} TEMPLATE ${ROOT_DIR}/src/modules/core/tests/main.cpp.in)
gtest_suite_sources(tests-${LIB} tests/SoundManagerTest.cpp)
gtest_suite_files(tests-${LIB} tests/sound-tone.ogg voxedit/chat-ping.wav)
gtest_suite_deps(tests-${LIB} ${LIB} test-app)
gtest_suite_end(tests-${LIB})
