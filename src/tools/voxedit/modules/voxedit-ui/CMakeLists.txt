set(LIB voxedit-ui)

set(SRCS
	BrushHandleUI.h BrushHandleUI.cpp
	AnimationTimeline.h AnimationTimeline.cpp
	AnimationPanel.h AnimationPanel.cpp
	ModelAssetPanel.h ModelAssetPanel.cpp
	CameraPanel.h CameraPanel.cpp
	SlicePanel.h SlicePanel.cpp
	DragAndDropPayload.h
	GameModePanel.cpp GameModePanel.h
	ParticlePanel.cpp ParticlePanel.h
	Gizmo.h
	HelpPanel.h HelpPanel.cpp
	ViewMode.h
	NodeInspectorPanel.h NodeInspectorPanel.cpp
	AudioNodeEditor.h AudioNodeEditor.cpp
	NodePropertiesPanel.h NodePropertiesPanel.cpp
	LSystemPanel.h LSystemPanel.cpp
	MainWindow.h MainWindow.cpp
	MenuBar.h MenuBar.cpp
	OptionsPanel.h OptionsPanel.cpp
	OSMImportPanel.h OSMImportPanel.cpp
	OpenFilamentDialog.h OpenFilamentDialog.cpp
	MementoPanel.h MementoPanel.cpp
	NetworkPanel.cpp NetworkPanel.h
	NormalPalettePanel.h NormalPalettePanel.cpp
	PalettePanel.h PalettePanel.cpp
	PixelArtPanel.h PixelArtPanel.cpp
	RenderPanel.h RenderPanel.cpp
	BuildPanel.h BuildPanel.cpp
	SceneDebugPanel.h SceneDebugPanel.cpp
	SceneGraphPanel.h SceneGraphPanel.cpp
	SceneGraphUtil.h
	SceneSettingsPanel.h SceneSettingsPanel.cpp SunAngleSettings.h
	ScriptPanel.h ScriptPanel.cpp
	BrushPanel.h BrushPanel.cpp
	BrushPanelCommon.h
	brush/BrushPanelContext.h
	brush/BrushPanelWidgets.h brush/BrushPanelWidgets.cpp
	brush/BrushPanelShape.h brush/BrushPanelShape.cpp
	brush/BrushPanelStamp.h brush/BrushPanelStamp.cpp
	brush/BrushPanelPlane.h brush/BrushPanelPlane.cpp
	brush/BrushPanelLine.h brush/BrushPanelLine.cpp
	brush/BrushPanelScript.h brush/BrushPanelScript.cpp
	brush/BrushPanelRuler.h brush/BrushPanelRuler.cpp
	brush/BrushPanelSelect.h brush/BrushPanelSelect.cpp
	brush/BrushPanelNormal.h brush/BrushPanelNormal.cpp
	brush/BrushPanelTexture.h brush/BrushPanelTexture.cpp
	brush/BrushPanelPaint.h brush/BrushPanelPaint.cpp
	brush/BrushPanelText.h brush/BrushPanelText.cpp
	brush/BrushPanelExtrude.h brush/BrushPanelExtrude.cpp
	brush/BrushPanelTransform.h brush/BrushPanelTransform.cpp
	brush/BrushPanelSculpt.h brush/BrushPanelSculpt.cpp
	ViewportHud.h ViewportHud.cpp
	StatusBar.h StatusBar.cpp
	TipOfTheDay.h
	ToolsPanel.h ToolsPanel.cpp
	ViewMode.h ViewMode.cpp
	Viewport.h Viewport.cpp ViewportIK.cpp
	VoxBoxBrowserPanel.h VoxBoxBrowserPanel.cpp
	QuitDisallowReason.h
	WindowTitles.h
)

if (USE_IMGUITESTENGINE)
	list(APPEND SRCS
		tests/AnimationPanelTest.cpp
		tests/AnimationTimelineTest.cpp
		tests/ImageAssetPanelTest.cpp
		tests/ModelAssetPanelTest.cpp
		tests/CameraPanelTest.cpp
		tests/SlicePanelTest.cpp
		tests/GameModePanelTest.cpp
		tests/ParticlePanelTest.cpp
		tests/HelpPanelTest.cpp
		tests/NodeInspectorPanelTest.cpp
		tests/NodePropertiesPanelTest.cpp
		tests/LSystemPanelTest.cpp
		tests/MainWindowTest.cpp
		tests/MementoPanelTest.cpp
		tests/NetworkPanelTest.cpp
		tests/NormalPalettePanelTest.cpp
		tests/OptionsPanelTest.cpp
		tests/PalettePanelTest.cpp
		tests/PixelArtPanelTest.cpp
		tests/RenderPanelTest.cpp
		tests/BuildPanelTest.cpp
		tests/SceneDebugPanelTest.cpp
		tests/SceneGraphPanelTest.cpp
		tests/SceneSettingsPanelTest.cpp
		tests/ScriptPanelTest.cpp
		tests/BrushPanelTest.cpp
		tests/StatusBarTest.cpp
		tests/ToolsPanelTest.cpp
		tests/ViewportTest.cpp
		tests/VoxBoxBrowserPanelTest.cpp

		tests/TestUtil.h tests/TestUtil.cpp
	)
endif()

engine_add_module(TARGET ${LIB} SRCS ${SRCS} FILES ${FILES} DEPENDENCIES voxedit-util voxelpathtracer voxelcollection voxelui sceneui)
target_include_directories(${LIB} PRIVATE ${GENERATE_DIR})

# vengi model files in data/voxedit
set(VENGI_MODELS
	aquarium
	bigbang
	chr_blacksmith
	chr_dwarf
	chr_female
	chr_knight
	chr_knight2
	chr_man
	chr_oldman
	chess
	head
	hawk
	locomotive
	river
	robo
	skeleton
	twinsen
	undead
)
engine_generated_library(vengi-models)
engine_file_to_header(vengi-models osm_globe_png ${DATA_DIR}/voxedit/osm-globe.png ${GENERATE_DIR}/osm_globe_png.h)
foreach (vengi_model ${VENGI_MODELS})
	engine_file_to_header(vengi-models ${vengi_model} ${DATA_DIR}/voxedit/${vengi_model}.vengi ${GENERATE_DIR}/${vengi_model}.h)
	engine_file_to_header(vengi-models ${vengi_model}_png ${DATA_DIR}/voxedit/${vengi_model}.png ${GENERATE_DIR}/${vengi_model}_png.h)
endforeach()
target_link_libraries(${LIB} PRIVATE vengi-models)
