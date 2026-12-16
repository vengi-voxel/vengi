set(SRCS
	MessageChannel.h
	MessageStream.h
	MessageTransport.h
	Network.cpp Network.h
	NetworkError.cpp NetworkError.h
	NetworkAdapters.cpp NetworkAdapters.h
	ProtocolHandlerRegistry.h
	ProtocolHandler.h ProtocolHandler.cpp
	ProtocolMessage.h
	NetworkImpl.h
	SocketId.h
)

if (EMSCRIPTEN)
	list(APPEND SRCS MessageTransportWebSocket.cpp)
else()
	list(APPEND SRCS MessageTransport.cpp)
endif()

set(LIB network)
set(DEPENDENCIES app)
engine_add_module(TARGET ${LIB} SRCS ${SRCS} DEPENDENCIES ${DEPENDENCIES})
if (EMSCRIPTEN)
	target_link_options(${LIB} INTERFACE "-lwebsocket.js")
endif()

set(TEST_SRCS
	tests/NetworkAdaptersTest.cpp
	tests/MessageTransportTest.cpp
)
gtest_suite_begin(tests-${LIB} TEMPLATE ${ROOT_DIR}/src/modules/core/tests/main.cpp.in)
gtest_suite_sources(tests-${LIB} ${TEST_SRCS})
gtest_suite_files(tests-${LIB} ${TEST_FILES})
gtest_suite_deps(tests-${LIB} ${LIB} test-app)
gtest_suite_end(tests-${LIB})
