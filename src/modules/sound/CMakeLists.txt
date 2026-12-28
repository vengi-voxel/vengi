set(SRCS
	SoundConfig.h
	SoundManager.h SoundManager.cpp
	external/stb_vorbis.c
)

set(LIB sound)
engine_add_module(TARGET ${LIB} SRCS ${SRCS} DEPENDENCIES core app)

# Update stb_vorbis with tools/update-dependencies.py --filter stb.
set_source_files_properties(external/stb_vorbis.c PROPERTIES COMPILE_DEFINITIONS STB_VORBIS_NO_STDIO)
check_c_compiler_flag("-Wno-shadow" C_NO_SHADOW)
if (C_NO_SHADOW)
	set_property(SOURCE external/stb_vorbis.c APPEND_STRING PROPERTY COMPILE_FLAGS " -Wno-shadow")
endif()
check_c_compiler_flag("-Wmaybe-uninitialized" C_MAYBE_UNINITIALIZED)
if (C_MAYBE_UNINITIALIZED)
	set_property(SOURCE external/stb_vorbis.c APPEND_STRING PROPERTY COMPILE_FLAGS " -Wno-maybe-uninitialized")
endif()
engine_source_optimize(external/stb_vorbis.c)

gtest_suite_begin(tests-${LIB} TEMPLATE ${ROOT_DIR}/src/modules/core/tests/main.cpp.in)
gtest_suite_sources(tests-${LIB} tests/SoundManagerTest.cpp)
gtest_suite_files(tests-${LIB} tests/sound-tone.ogg voxedit/chat-ping.wav)
gtest_suite_deps(tests-${LIB} ${LIB} test-app)
gtest_suite_end(tests-${LIB})
