/**
 * @file
 */
#pragma once

#include "core/String.h"
#include "math/Vec4f.h"

namespace scenegraph {

// Keep the runtime independent of ImGui. SceneUI checks these tables against the renderer.
inline constexpr const char *SceneStyleColors[] = {
	"Text",
	"TextDisabled",
	"WindowBg",
	"ChildBg",
	"PopupBg",
	"Border",
	"BorderShadow",
	"FrameBg",
	"FrameBgHovered",
	"FrameBgActive",
	"TitleBg",
	"TitleBgActive",
	"TitleBgCollapsed",
	"MenuBarBg",
	"ScrollbarBg",
	"ScrollbarGrab",
	"ScrollbarGrabHovered",
	"ScrollbarGrabActive",
	"CheckMark",
	"CheckboxSelectedBg",
	"SliderGrab",
	"SliderGrabActive",
	"Button",
	"ButtonHovered",
	"ButtonActive",
	"Header",
	"HeaderHovered",
	"HeaderActive",
	"Separator",
	"SeparatorHovered",
	"SeparatorActive",
	"ResizeGrip",
	"ResizeGripHovered",
	"ResizeGripActive",
	"InputTextCursor",
	"TabHovered",
	"Tab",
	"TabSelected",
	"TabSelectedOverline",
	"TabDimmed",
	"TabDimmedSelected",
	"TabDimmedSelectedOverline",
	"DockingPreview",
	"DockingEmptyBg",
	"PlotLines",
	"PlotLinesHovered",
	"PlotHistogram",
	"PlotHistogramHovered",
	"TableHeaderBg",
	"TableBorderStrong",
	"TableBorderLight",
	"TableRowBg",
	"TableRowBgAlt",
	"TextLink",
	"TextSelectedBg",
	"TreeLines",
	"DragDropTarget",
	"DragDropTargetBg",
	"UnsavedMarker",
	"NavCursor",
	"NavWindowingHighlight",
	"NavWindowingDimBg",
	"ModalWindowDimBg",
	nullptr,
};
struct SceneStyleVar {
	const char *name;
	int components;
	float min = 0.0f;
	float max = 1024.0f;
};

inline constexpr SceneStyleVar SceneStyleVars[] = {
	{"Alpha", 1, 0.0f, 1.0f},
	{"DisabledAlpha", 1, 0.0f, 1.0f},
	{"WindowPadding", 2},
	{"WindowRounding", 1},
	{"WindowBorderSize", 1},
	{"WindowMinSize", 2},
	{"WindowTitleAlign", 2, 0.0f, 1.0f},
	{"ChildRounding", 1},
	{"ChildBorderSize", 1},
	{"PopupRounding", 1},
	{"PopupBorderSize", 1},
	{"FramePadding", 2},
	{"FrameRounding", 1},
	{"FrameBorderSize", 1},
	{"ItemSpacing", 2},
	{"ItemInnerSpacing", 2},
	{"IndentSpacing", 1},
	{"CellPadding", 2},
	{"ScrollbarSize", 1},
	{"ScrollbarRounding", 1},
	{"ScrollbarPadding", 1},
	{"GrabMinSize", 1},
	{"GrabRounding", 1},
	{"ImageRounding", 1},
	{"ImageBorderSize", 1},
	{"TabRounding", 1},
	{"TabBorderSize", 1},
	{"TabMinWidthBase", 1},
	{"TabMinWidthShrink", 1},
	{"TabBarBorderSize", 1},
	{"TabBarOverlineSize", 1},
	{"TableAngledHeadersAngle", 1, -0.872665f, 0.872665f},
	{"TableAngledHeadersTextAlign", 2, 0.0f, 1.0f},
	{"TreeLinesSize", 1},
	{"TreeLinesRounding", 1},
	{"MenuItemRounding", 1},
	{"SelectableRounding", 1},
	{"DragDropTargetRounding", 1},
	{"ButtonTextAlign", 2, 0.0f, 1.0f},
	{"SelectableTextAlign", 2, 0.0f, 1.0f},
	{"SeparatorSize", 1},
	{"SeparatorTextBorderSize", 1},
	{"SeparatorTextAlign", 2, 0.0f, 1.0f},
	{"SeparatorTextPadding", 2},
	{"DockingSeparatorSize", 1},
};

struct SceneUICommand {
	enum class Type {
		BeginWindow,
		EndWindow,
		Text,
		Thumbnail,
		Button,
		Checkbox,
		Slider,
		ProgressBar,
		NetworkSetup,
		MetricsSettings,
		Leaderboard,
		SameLine,
		Separator,
		Image,
		PublishScore,
		PushStyleVar,
		PopStyleVar,
		PushStyleColor,
		PopStyleColor
	};
	Type type;
	core::String id;
	core::String label;
	math::Vec4f args{0.0f};
	int style = 0;
	int nodeId = -1;
	int value = 0;
};

} // namespace scenegraph
