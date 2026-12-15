set(LIB sceneruntime)
set(SRCS
	SceneGraphLUA.h SceneGraphLUA.cpp
	SceneRuntime.h SceneRuntime.cpp
	SceneScriptHud.h SceneScriptInput.h SceneScriptUI.h
)
engine_add_module(TARGET ${LIB} SRCS ${SRCS} DEPENDENCIES scenegraph commonlua network)
target_link_libraries(${LIB} PRIVATE sdl3)
