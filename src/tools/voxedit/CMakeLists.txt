include_directories(modules)
add_subdirectory(modules)

project(voxedit)
set(SRCS
	VoxEdit.h VoxEdit.cpp VoxEditInput.cpp
	VoxEditMain.cpp
)

set(FILES
	voxedit/scripts/test-layers.cfg
	voxedit/scripts/test-animate.cfg
	shared/font.ttf
)

set(DOCS
	voxedit/Screenshots.md
	voxedit/Features.md
	voxedit/Configuration.md
	voxedit/Controls.md
	voxedit/usage/Console.md
	voxedit/usage/Modifiers.md
	voxedit/usage/SceneView.md
	voxedit/usage/Network.md
	voxedit/usage/SessionRecording.md
	voxedit/usage/Camera.md
	voxedit/usage/Viewport.md
	voxedit/usage/2DViews.md
	voxedit/usage/Assets.md
	voxedit/usage/Tools.md
	voxedit/usage/Renderer.md
	voxedit/usage/ViewModes.md
	voxedit/usage/SceneAndEditMode.md
	voxedit/usage/Memento.md
	voxedit/usage/ReferencePosition.md
	voxedit/usage/NodeInspector.md
	voxedit/usage/GameMode.md
	voxedit/usage/LSystem.md
	voxedit/usage/Animations.md
	voxedit/usage/Scripts.md
	voxedit/usage/Brushes.md
	voxedit/usage/Palette.md
	voxedit/Index.md
	voxedit/Animation.md
	voxedit/MCP.md
	Configuration.md
	FAQ.md
	Formats.md
	3DPrinting.md
	LUAScript.md
	lua/algorithm.md
	lua/brushcontext.md
	lua/cmd.md
	lua/font.md
	lua/http.md
	lua/httprequest.md
	lua/image.md
	lua/import.md
	lua/io.md
	lua/keyframe.md
	lua/log.md
	lua/lsystem.md
	lua/noise.md
	lua/normalpalette.md
	lua/palette.md
	lua/quat.md
	lua/region.md
	lua/scene-script-hud.md
	lua/scene-script-i18n.md
	lua/scene-script-ui.md
	lua/scene-script-input.md
	lua/scene-script-network.md
	lua/scene-script-node.md
	lua/scene-script-palette.md
	lua/scene-script-volume.md
	lua/scenegraph.md
	lua/scenegraphnode.md
	lua/sculpt.md
	lua/selectioncontext.md
	lua/shape.md
	lua/sparsevolume.md
	lua/stream.md
	lua/sys.md
	lua/var.md
	lua/vector.md
	lua/volume.md
	Material.md
	Palette.md
	Translation.md
	img/voxedit-animation.png
	img/voxedit-asset.png
	img/voxedit-brushes.png
	img/voxedit-camera.png
	img/voxedit-console.png
	img/voxedit-cvars.png
	img/voxedit-filedialog.png
	img/voxedit-keybindings.png
	img/voxedit-lsystem.png
	img/voxedit-memento.png
	img/voxedit-nodeinspector-edit.png
	img/voxedit-nodeinspector-scene.png
	img/voxedit-options.png
	img/voxedit-palette.png
	img/voxedit-rendersettings.png
	img/voxedit-scene.png
	img/voxedit-scripts.png
	img/voxedit-timeline.png
	img/voxedit-tools-scene.png
	img/voxedit-viewport.png
)
foreach(DOC ${DOCS})
	list(APPEND FILES "../docs/${DOC}")
endforeach()

engine_add_executable(TARGET ${PROJECT_NAME} SRCS ${SRCS} FILES ${FILES} WINDOWED DESCRIPTION "Voxel Editor")
engine_target_link_libraries(TARGET ${PROJECT_NAME} DEPENDENCIES voxedit-ui voxedit-util voxelgenerator-lua)
engine_emscripten_export_functions(${PROJECT_NAME})
if (EMSCRIPTEN)
	engine_install(${PROJECT_NAME} "${ROOT_DIR}/contrib/installer/emscripten/favicon.png" "" TRUE)
endif()

# headless ui tests
if (USE_IMGUITESTENGINE)
	set(TEST_SRCS
		VoxEdit.h VoxEdit.cpp VoxEditInput.cpp
		VoxEditTest.cpp
	)
	engine_add_executable(TARGET tests-voxedit SRCS ${TEST_SRCS} FILES ${FILES} tests/test.kvx NOINSTALL DESCRIPTION "Voxel Editor Tests")
	engine_target_link_libraries(TARGET tests-voxedit DEPENDENCIES voxedit-ui voxedit-util)
	add_test(NAME tests-voxedit COMMAND $<TARGET_FILE:tests-voxedit> WORKING_DIRECTORY "$<TARGET_FILE_DIR:tests-voxedit>")
	if (USE_SANITIZERS AND LINUX)
		if (EXISTS ${LSAN_SUPPRESSIONS_FILE})
			set_property(TEST tests-voxedit APPEND PROPERTY ENVIRONMENT "LSAN_OPTIONS=suppressions=${LSAN_SUPPRESSIONS_FILE}:print_suppressions=0")
		endif()
	endif()
endif()

set(SERVER_SRCS
	VoxEditServer.h VoxEditServer.cpp
)

engine_add_executable(TARGET ${PROJECT_NAME}server SRCS ${SERVER_SRCS} DESCRIPTION "VoxEdit server")
engine_target_link_libraries(TARGET ${PROJECT_NAME}server DEPENDENCIES app voxedit-util)

set(MCP_SRCS
	McpServer.h McpServer.cpp
)
engine_add_executable(TARGET ${PROJECT_NAME}mcp SRCS ${MCP_SRCS} DESCRIPTION "MCP server for VoxEdit")
engine_target_link_libraries(TARGET ${PROJECT_NAME}mcp DEPENDENCIES app voxedit-mcp)

if (UNIX)
	enable_testing()
	configure_file(tests/tests.sh.in ${PROJECT_NAME}-tests.sh @ONLY)
	add_test(NAME shelltests-${PROJECT_NAME} COMMAND ${PROJECT_NAME}-tests.sh $<TARGET_FILE:${PROJECT_NAME}mcp>)
	set_tests_properties(shelltests-${PROJECT_NAME} PROPERTIES DEPENDS ${PROJECT_NAME})
endif()
