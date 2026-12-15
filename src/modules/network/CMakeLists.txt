set(SRCS
	MessageChannel.h
	MessageStream.h
	NetworkError.cpp NetworkError.h
	NetworkAdapters.cpp NetworkAdapters.h
	ProtocolHandlerRegistry.h
	ProtocolHandler.h ProtocolHandler.cpp
	ProtocolMessage.h
	NetworkImpl.h
	SocketId.h
)

if (NOT EMSCRIPTEN)
	list(APPEND SRCS MessageTransport.cpp MessageTransport.h)
endif()

set(LIB network)
set(DEPENDENCIES app)
engine_add_module(TARGET ${LIB} SRCS ${SRCS} DEPENDENCIES ${DEPENDENCIES})

set(TEST_SRCS
	tests/NetworkAdaptersTest.cpp
)
if (NOT EMSCRIPTEN)
	list(APPEND TEST_SRCS tests/MessageTransportTest.cpp)
endif()
gtest_suite_begin(tests-${LIB} TEMPLATE ${ROOT_DIR}/src/modules/core/tests/main.cpp.in)
gtest_suite_sources(tests-${LIB} ${TEST_SRCS})
gtest_suite_files(tests-${LIB} ${TEST_FILES})
gtest_suite_deps(tests-${LIB} ${LIB} test-app)
gtest_suite_end(tests-${LIB})
