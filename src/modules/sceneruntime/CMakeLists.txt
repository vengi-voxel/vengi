set(LIB sceneruntime)
set(SRCS
	SceneGraphLUA.h SceneGraphLUA.cpp
	SceneRuntime.h SceneRuntime.cpp
	AmbientSounds.h AmbientSounds.cpp
	SceneScriptHud.h SceneScriptInput.h SceneScriptUI.h
)
engine_add_module(TARGET ${LIB} SRCS ${SRCS} DEPENDENCIES scenegraph commonlua network sound json)

# Only embed trusted modules. The debugger is private to ai.tree.
engine_generated_library(scene-ai-modules)
set(AI_INCLUDES "")
set(AI_MODULES "")
foreach(module tree scene aggro zone condition filter movement loader debug)
	engine_file_to_header(scene-ai-modules ai_${module} ${CMAKE_CURRENT_SOURCE_DIR}/lua/ai/${module}.lua
		${GENERATE_DIR}/sceneruntime/ai_${module}.h)
	if(NOT module STREQUAL "debug")
		string(APPEND AI_INCLUDES "#include \"ai_${module}.h\"\n")
		string(APPEND AI_MODULES "\t\t{\"ai.${module}\", ai_${module}_data, ai_${module}_size},\n")
	endif()
endforeach()
configure_file(SceneAI.cpp.in SceneAI.cpp @ONLY)
target_sources(${LIB} PRIVATE SceneAI.h ${CMAKE_CURRENT_BINARY_DIR}/SceneAI.cpp)
target_link_libraries(${LIB} PRIVATE sdl3 scene-ai-modules)
