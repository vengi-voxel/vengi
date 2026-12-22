#--preload-file embed.vengi
#-sSAFE_HEAP=1
#-closure=1
set(VENGI_PTHREAD_POOL_SIZE 4 CACHE STRING "Browser worker count (0 for single-threaded WebAssembly)")
if (VENGI_PTHREAD_POOL_SIZE GREATER 0)
	find_package(Threads)
	set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -pthread")
	set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -pthread")
	set(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} -pthread -sPTHREAD_POOL_SIZE=${VENGI_PTHREAD_POOL_SIZE}")
endif()
set(EMSCRIPTEN_EXPORTED_FUNCTIONS "_main,_malloc,_free")
# Ensure HEAPU8 is exported so code that references Module['HEAPU8'] can access the runtime memory
set(EMSCRIPTEN_RUNTIME_METHODS "ccall,FS,callMain,HEAPU8")
set(CMAKE_EXE_LINKER_FLAGS_DEBUG "${CMAKE_EXE_LINKER_FLAGS_DEBUG} -g -sASSERTIONS=1 -sSAFE_HEAP=1 -sSAFE_HEAP_LOG=1")
set(CMAKE_EXE_LINKER_FLAGS_RELEASE "${CMAKE_EXE_LINKER_FLAGS_RELEASE} -sASSERTIONS=0")
set(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} -sSTACK_SIZE=1048576 -sFETCH=1 -sFULL_ES3=1 -sWASM=1 -sUSE_SDL=3 -sINITIAL_MEMORY=384mb -sMAXIMUM_MEMORY=4gb -sALLOW_MEMORY_GROWTH=1 -sEXPORTED_RUNTIME_METHODS=[${EMSCRIPTEN_RUNTIME_METHODS}] -sENVIRONMENT=web,worker -lidbfs.js")
# Emscripten 6.0.2 defaults this on. The wasm heap then becomes a resizable
# ArrayBuffer, and Firefox WebGL rejects those views in bufferData (issue 907).
# 6.0.3 turned the default back off; keep forcing it off where the setting exists.
if (EMSCRIPTEN_VERSION VERSION_GREATER_EQUAL "6.0.2")
	set(CMAKE_EXE_LINKER_FLAGS "${CMAKE_EXE_LINKER_FLAGS} -sGROWABLE_ARRAYBUFFERS=0")
endif()
set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -Os -sUSE_SDL=3")
set(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -Os -sUSE_SDL=3")
