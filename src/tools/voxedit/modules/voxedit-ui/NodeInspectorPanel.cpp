/**
 * @file
 */

#include "scenegraph/IKSolver.h"
#include "NodeInspectorPanel.h"
#include "scenegraph/SceneUtil.h"
#include "SunAngleSettings.h"
#include "math/Mat4Ops.h"
#include "core/TraceScoped.h"
#include "voxedit-util/modifier/Modifier.h"
#include "core/ArrayLength.h"
#include "core/Common.h"
#include "core/String.h"
#include "core/StringUtil.h"
#include "core/collection/DynamicArray.h"
#include "palette/Palette.h"
#include "palette/PaletteColorUtil.h"
#include "scenegraph/SceneGraph.h"
#include "scenegraph/SceneGraphNode.h"
#include "scenegraph/SceneGraphNodeCamera.h"
#include "scenegraph/SceneGraphNodeData.h"
#include "scenegraph/SceneGraphNodeLight.h"
#include "scenegraph/SceneGraphUtil.h"
#include "ui/IMGUIEx.h"
#include "ui/IconsLucide.h"
#include "ui/ScopedPanel.h"
#include "ui/ScopedStyle.h"
#include "ui/Toolbar.h"
#include "ui/dearimgui/implot.h"
#include "voxedit-util/Config.h"
#include "voxedit-util/ModelNodeSettings.h"
#include "voxedit-util/SceneManager.h"
#include "voxel/Region.h"
#include "voxel/Voxel.h"
#include "math/Quatf.h"
#include "math/Vec4f.h"
#include "math/Vec3i.h"
#include "math/Vec3f.h"
#include "math/Vec2f.h"
#include "math/QuatOps.h"
#include "math/Scalar.h"
#include <float.h>


namespace voxedit {

bool NodeInspectorPanel::init() {
	_regionSizes = core::getVar(cfg::VoxEditRegionSizes);
	_localSpace = core::getVar(cfg::VoxEditLocalSpace);
	_gridSize = core::getVar(cfg::VoxEditGridsize);
	return true;
}

void NodeInspectorPanel::shutdown() {
}

void NodeInspectorPanel::modelRegions(command::CommandExecutionListener &listener, scenegraph::SceneGraphNode &node) {
	if (ImGui::IconCollapsingHeader(ICON_LC_RULER, _("Region"), ImGuiTreeNodeFlags_DefaultOpen)) {
		static const char *max = "888x888x888";
		const ImVec2 buttonSize(ImGui::CalcTextSize(max).x, ImGui::GetFrameHeight());
		ui::Toolbar toolbar("toolbar", buttonSize, &listener);

		for (math::Vec3i maxs : _validRegionSizes) {
			const core::String &title = core::String::format("%ix%ix%i##regionsize", maxs.x, maxs.y, maxs.z);
			toolbar.button([&](const ImVec2 &) {
				if (ImGui::Button(title.c_str())) {
					voxel::Region newRegion(math::Vec3i(0), maxs - 1);
					_sceneMgr->nodeResize(node.uuid(), newRegion);
				}
			}, false);
		}
	}
}

void NodeInspectorPanel::modelProperties(scenegraph::SceneGraphNode &node) {
	const voxel::Region &region = node.region();
	if (!region.isValid()) {
		return;
	}
	static const uint32_t tableFlags =
		ImGuiTableFlags_BordersInner | ImGuiTableFlags_RowBg | ImGuiTableFlags_NoSavedSettings;
	ui::ScopedStyle style;
	style.setIndentSpacing(0.0f);
	if (ImGui::BeginTable("##volume_props", 2, tableFlags)) {
		const uint32_t colFlags = ImGuiTableColumnFlags_WidthFixed | ImGuiTableColumnFlags_NoResize |
								  ImGuiTableColumnFlags_NoReorder | ImGuiTableColumnFlags_NoHide;

		ImGui::TableSetupScrollFreeze(0, 1);
		ImGui::TableSetupColumn(_("Value"), ImGuiTableColumnFlags_WidthStretch);
		ImGui::TableSetupColumn(_("Name"), colFlags);
		ImGui::TableHeadersRow();

		math::Vec3i position = region.getLowerCorner();
		const math::Vec3i gridRes = parseGridResolution(_gridSize->strVal());
		const int minStep = core_min(gridRes.x, core_min(gridRes.y, gridRes.z));
		const int maxStep = 10;
		const bool posChange = ImGui::InputXYZ(_("Position"), position, nullptr, ImGuiInputTextFlags_None, minStep, maxStep);
		if (posChange || ImGui::IsItemDeactivatedAfterEdit()) {
			const math::Vec3i &f = position - region.getLowerCorner();
			_sceneMgr->nodeShift(node.uuid(), f);
		}

		math::Vec3i dimensions = region.getDimensionsInVoxels();
		const bool sizeChange = ImGui::InputXYZ(_("Size"), dimensions, nullptr, ImGuiInputTextFlags_None, minStep, maxStep);
		if (sizeChange || ImGui::IsItemDeactivatedAfterEdit()) {
			voxel::Region newRegion(region.getLowerCorner(), region.getLowerCorner() + dimensions - 1);
			_sceneMgr->nodeResize(node.uuid(), newRegion);
		}
		ImGui::EndTable();
	}

	if (node.isAnyModelNode()) {
		float opacityPct = node.opacity() * 100.0f;
		if (ImGui::SliderFloat(_("Opacity"), &opacityPct, 0.0f, 100.0f, "%.0f %%")) {
			_sceneMgr->nodeSetOpacity(node.uuid(), opacityPct / 100.0f);
		}
		ImGui::TooltipTextUnformatted(_("Fade the whole node without changing voxels"));
	}

	if (ImGui::IconCollapsingHeader(ICON_LC_CHART_BAR, _("Color Histogram"))) {
		if (_cachedHistogramNodeId != node.id()) {
			_cachedHistogram.clear();
			_cachedHistogramNodeId = -1;
		}

		if (ImGui::Button(_cachedHistogram.empty() ? _("Analyze") : _("Refresh"))) {
			_cachedHistogram = node.colorHistogram();
			_cachedHistogramNodeId = node.id();
		}

		if (!_cachedHistogram.empty()) {
			const palette::Palette &palette = node.palette();

			struct ColorBar {
				int index;
				int count;
				float percentage;
			};
			core::DynamicArray<ColorBar> bars;
			for (int i = 0; i < (int)_cachedHistogram.size(); i++) {
				const scenegraph::ColorHistogramEntry &entry = _cachedHistogram[i];
				if (entry.count > 0) {
					bars.push_back({i, entry.count, entry.percentage});
				}
			}

			core::DynamicArray<ColorBar> chartBars = bars;
			chartBars.sort([](const ColorBar &a, const ColorBar &b) {
				return a.count > b.count;
			});

			ImGui::Text(_("%i colors used"), (int)bars.size());

			const int n = (int)bars.size();
			const ImPlotFlags flags = ImPlotFlags_NoTitle | ImPlotFlags_NoLegend;
			if (n > 0 && ImPlot::BeginPlot("##colorhistogram", ImVec2(-1, ImGui::GetTextLineHeight() * 12), flags)) {
				ImPlot::SetupAxis(ImAxis_X1, nullptr, ImPlotAxisFlags_NoLabel | ImPlotAxisFlags_NoTickLabels);
				ImPlot::SetupAxis(ImAxis_Y1, _("Voxels"), ImPlotAxisFlags_AutoFit);
				ImPlot::SetupAxisLimits(ImAxis_X1, -0.5, n - 0.5, ImGuiCond_Always);
				for (int i = 0; i < n; i++) {
					const ColorBar &bar = chartBars[i];
					const math::Vec4f &c = palette::color4(palette, bar.index);
					const core::String label = core::String::format("Color %d##c%d", bar.index, bar.index);
					const float x = (float)i;
					const float y = (float)bar.count;
					ImPlotSpec spec;
					spec.FillColor = ImVec4(c.r, c.g, c.b, 1.0f);
					spec.LineColor = ImVec4(c.r, c.g, c.b, 1.0f);
					ImPlot::PlotBars(label.c_str(), &x, &y, 1, 0.7, spec);
				}
				ImPlot::EndPlot();
			}

			static const uint32_t histTableFlags =
				ImGuiTableFlags_BordersInner | ImGuiTableFlags_RowBg | ImGuiTableFlags_NoSavedSettings |
				ImGuiTableFlags_ScrollY | ImGuiTableFlags_Sortable;
			const float tableHeight = ImGui::GetTextLineHeightWithSpacing() * 8;
			if (ImGui::BeginTable("##histdetails", 4, histTableFlags, ImVec2(0, tableHeight))) {
				ImGui::TableSetupScrollFreeze(0, 1);
				ImGui::TableSetupColumn(_("Color"), ImGuiTableColumnFlags_WidthFixed | ImGuiTableColumnFlags_NoSort);
				ImGui::TableSetupColumn(_("Index"), ImGuiTableColumnFlags_WidthFixed);
				ImGui::TableSetupColumn(_("Count"), ImGuiTableColumnFlags_WidthStretch | ImGuiTableColumnFlags_PreferSortDescending | ImGuiTableColumnFlags_DefaultSort);
				ImGui::TableSetupColumn("%", ImGuiTableColumnFlags_WidthFixed);
				ImGui::TableHeadersRow();

				if (ImGuiTableSortSpecs *sortSpecs = ImGui::TableGetSortSpecs()) {
					if (sortSpecs->SpecsCount > 0) {
						const ImGuiTableColumnSortSpecs &sortSpec = sortSpecs->Specs[0];
						const bool asc = sortSpec.SortDirection == ImGuiSortDirection_Ascending;
						switch (sortSpec.ColumnIndex) {
						case 1:
							bars.sort([asc](const ColorBar &a, const ColorBar &b) {
								return asc ? a.index < b.index : a.index > b.index;
							});
							break;
						case 2:
							bars.sort([asc](const ColorBar &a, const ColorBar &b) {
								return asc ? a.count < b.count : a.count > b.count;
							});
							break;
						case 3:
							bars.sort([asc](const ColorBar &a, const ColorBar &b) {
								return asc ? a.percentage < b.percentage : a.percentage > b.percentage;
							});
							break;
						default:
							break;
						}
					}
					if (sortSpecs->SpecsDirty) {
						sortSpecs->SpecsDirty = false;
					}
				}

				const uint8_t hoveredColorIdx = _sceneMgr->hitCursorVoxel().getColor();
				ImGuiListClipper clipper;
				clipper.Begin(n);
				while (clipper.Step()) {
					for (int row = clipper.DisplayStart; row < clipper.DisplayEnd; ++row) {
						const ColorBar &bar = bars[row];
						const math::Vec4f &c = palette::color4(palette, bar.index);
						const ImVec4 col(c.r, c.g, c.b, 1.0f);
						ImGui::TableNextRow();
						if (bar.index == (int)hoveredColorIdx) {
							ImGui::TableSetBgColor(ImGuiTableBgTarget_RowBg1, IM_COL32(255, 255, 255, 50));
						}
						ImGui::TableNextColumn();
						ImGui::PushID(bar.index);
						if (ImGui::ColorButton("##col", col, ImGuiColorEditFlags_NoTooltip | ImGuiColorEditFlags_NoPicker,
							ImVec2(ImGui::GetTextLineHeight(), ImGui::GetTextLineHeight()))) {
							_sceneMgr->modifier().setCursorVoxel(voxel::createVoxel(palette, bar.index));
						}
						ImGui::PopID();
						ImGui::TableNextColumn();
						ImGui::Text("%d", bar.index);
						ImGui::TableNextColumn();
						ImGui::Text("%d", bar.count);
						ImGui::TableNextColumn();
						ImGui::Text("%.1f%%", bar.percentage);
					}
				}
				ImGui::EndTable();
			}
		} else {
			ImGui::TextUnformatted(_("Press Analyze to compute"));
		}
	}
}

void NodeInspectorPanel::saveRegionSizes(const core::Buffer<math::Vec3i> &sizes) {
	core::Set<math::Vec3i, 11, math::Vec3iHash> uniqueSizes;
	for (const math::Vec3i &maxs : sizes) {
		uniqueSizes.insert(maxs);
	}

	core::String valStr;
	for (const auto &e : uniqueSizes) {
		const math::Vec3i &maxs = e->key;
		if (!valStr.empty()) {
			valStr += ",";
		}
		const voxel::Region region(math::Vec3i(0), maxs);
		if (_sceneMgr->exceedsMaxSuggestedVolumeSize(region)) {
			Log::warn("Invalid region size %ix%ix%i", maxs.x, maxs.y, maxs.z);
			continue;
		}
		valStr += core::String::format("%i %i %i", maxs.x, maxs.y, maxs.z);
	}
	_regionSizes->setVal(valStr);
	_validRegionSizes.clear();
}

void NodeInspectorPanel::modelViewMenuBar(scenegraph::SceneGraphNode &node) {
	if (ImGui::BeginMenuBar()) {
		if (ImGui::BeginIconMenu(ICON_LC_MENU, _("Tools"))) {
			const voxel::Region &region = node.region();
			const math::Vec3i &mins = region.getLowerCorner();
			ImGui::BeginDisabled(!region.isValid() || (mins.x == 0 && mins.y == 0 && mins.z == 0));
			if (ImGui::IconButton(ICON_LC_MOVE_3D, _("To transform"))) {
				_sceneMgr->nodeShiftAllKeyframes(node.uuid(), mins);
				_sceneMgr->nodeShift(node.uuid(), -mins);
			}
			ImGui::TooltipTextUnformatted(_("Convert the region offset into the keyframe transforms"));
			ImGui::EndDisabled();
			ImGui::EndMenu();
		}
		if (ImGui::BeginIconMenu(ICON_LC_CAMERA, _("Options"))) {
			if (ImGui::BeginIconMenu(ICON_LC_SIGMA, _("Region sizes"))) {
				int removeIdx = -1;
				for (size_t i = 0; i < _validRegionSizes.size(); ++i) {
					const math::Vec3i &maxs = _validRegionSizes[i];
					const core::String &title = core::String::format("%ix%ix%i##regionsize", maxs.x, maxs.y, maxs.z);
					if (ImGui::Selectable(title.c_str())) {
						removeIdx = (int)i;
					}
				}
				if (removeIdx != -1) {
					_validRegionSizes.erase(removeIdx);
					saveRegionSizes(_validRegionSizes);
				}
				ImGui::InputXYZ("##newregion", _newRegionSize);
				if (ImGui::MenuItem(_("Add"))) {
					_validRegionSizes.push_back(_newRegionSize);
					saveRegionSizes(_validRegionSizes);
				}
				ImGui::EndMenu();
			}
			if (!_validRegionSizes.empty()) {
				char cmdBuffer[64];
				core::String::formatBuf(cmdBuffer, sizeof(cmdBuffer), "clear %s", cfg::VoxEditRegionSizes);
				ImGui::CommandIconMenuItem(ICON_LC_X, _("Reset region sizes"), cmdBuffer);
			}
			ImGui::EndMenu();
		}
		ImGui::EndMenuBar();
	}
}

void NodeInspectorPanel::modelView(command::CommandExecutionListener &listener) {
	core_trace_scoped(ModelView);
	updateModelRegionSizes();
	const int nodeId = _sceneMgr->sceneGraph().activeNode();
	if (scenegraph::SceneGraphNode *node = _sceneMgr->sceneGraphNode(nodeId)) {
		modelViewMenuBar(*node);
		if (!_validRegionSizes.empty()) {
			modelRegions(listener, *node);
		} else {
			modelProperties(*node);
		}
	}
}

void NodeInspectorPanel::keyFrameInterpolationSettings(scenegraph::SceneGraphNode &node,
													   scenegraph::KeyFrameIndex keyFrameIdx) {
	ImGui::BeginDisabled(node.type() == scenegraph::SceneGraphNodeType::Camera);
	const scenegraph::SceneGraphKeyFrame &keyFrame = node.keyFrame(keyFrameIdx);
	const int currentInterpolation = (int)keyFrame.interpolation;
	if (ImGui::BeginCombo(_("Interpolation"), _(scenegraph::InterpolationTypeStr[currentInterpolation]))) {
		for (int n = 0; n < lengthof(scenegraph::InterpolationTypeStr); n++) {
			const bool isSelected = (currentInterpolation == n);
			if (ImGui::Selectable(_(scenegraph::InterpolationTypeStr[n]), isSelected)) {
				_sceneMgr->nodeUpdateKeyFrameInterpolation(node.uuid(), keyFrameIdx, (scenegraph::InterpolationType)n);
			}
			if (isSelected) {
				ImGui::SetItemDefaultFocus();
			}
		}
		ImGui::EndCombo();
	}
	bool longRotation = keyFrame.longRotation;
	if (ImGui::Checkbox(_("Long rotation"), &longRotation)) {
		_sceneMgr->nodeUpdateKeyFrameLongRotation(node.uuid(), keyFrameIdx, longRotation);
	}
	ImGui::TooltipTextUnformatted(_("Take the longer rotation path to the next keyframe. For a full turn, add an intermediate keyframe."));
	if (scenegraph::SceneGraph::supportsAnimationEvents(node)) {
		bool triggerEvent = keyFrame.triggerEvent;
		ImGui::BeginDisabled(keyFrame.frameIdx != _sceneMgr->currentFrame());
		if (ImGui::Checkbox(node.isParticleEmitterNode() ? _("Emit particles") : _("Play sound"), &triggerEvent)) {
			_sceneMgr->nodeUpdateKeyFrameEvent(node.uuid(), keyFrameIdx, triggerEvent);
		}
		ImGui::EndDisabled();
		ImGui::TooltipTextUnformatted(_("Trigger the event once when this keyframe is reached."));
	}
	if (ImGui::IconCollapsingHeader(ICON_LC_CHART_LINE, _("Interpolation details"))) {
		double p0 = 0.0;
		double p1 = 0.0;
		double p2 = 1.0;
		double p3 = 1.0;
		const scenegraph::SceneGraphKeyFrames *keys = node.keyFrames();
		if (keys != nullptr && keyFrame.interpolation == scenegraph::InterpolationType::CatmullRom &&
			keyFrameIdx + 1 < (scenegraph::KeyFrameIndex)keys->size()) {
			const size_t i = (size_t)keyFrameIdx;
			p1 = (*keys)[i].transform().localTranslation().x;
			p2 = (*keys)[i + 1].transform().localTranslation().x;
			p0 = i > 0 ? (*keys)[i - 1].transform().localTranslation().x : p1;
			p3 = i + 2 < keys->size() ? (*keys)[i + 2].transform().localTranslation().x : p2;
		}
		core::Array<math::Vec2f, 20> data;
		float ymin = 0.0f;
		float ymax = 1.0f;
		for (size_t i = 0; i < data.size(); ++i) {
			const double t = (double)i / (double)data.size();
			const double v = scenegraph::interpolate(keyFrame.interpolation, t, 0.0, 1.0, p0, p1, p2, p3);
			data[i] = math::Vec2f((float)t, (float)v);
			ymin = math::min(ymin, (float)v);
			ymax = math::max(ymax, (float)v);
		}
		if (ymax - ymin < 0.001f) {
			ymin -= 0.5f;
			ymax += 0.5f;
		}
		ImPlotFlags flags = ImPlotFlags_NoTitle | ImPlotFlags_NoLegend | ImPlotFlags_NoInputs;
		if (ImPlot::BeginPlot("##plotintertype", ImVec2(-1, 0), flags)) {
			ImPlot::SetupAxis(ImAxis_X1, nullptr, ImPlotAxisFlags_NoLabel | ImPlotAxisFlags_NoTickLabels);
			ImPlot::SetupAxis(ImAxis_Y1, nullptr, ImPlotAxisFlags_NoLabel | ImPlotAxisFlags_NoTickLabels);
			ImPlot::SetupAxisLimits(ImAxis_X1, 0.0f, 1.0f, ImGuiCond_Once);
			ImPlot::SetupAxisLimits(ImAxis_Y1, ymin, ymax, ImGuiCond_Always);
			const char *lineTitle = scenegraph::InterpolationTypeStr[currentInterpolation];
			ImPlotSpec spec;
			spec.Flags = ImPlotLineFlags_None;
			spec.Offset = 0;
			spec.Stride = sizeof(math::Vec2f);
			ImPlot::PlotLine(lineTitle, &data[0].x, &data[0].y, (int)data.size(), spec);
			ImPlot::EndPlot();
		}
	}
	ImGui::EndDisabled();
}

void NodeInspectorPanel::sceneViewMenuBar(scenegraph::SceneGraphNode &node) {
	if (ImGui::BeginMenuBar()) {
		if (ImGui::BeginIconMenu(ICON_LC_CAMERA, _("Tools"))) {
			ImGui::CommandIconMenuItem(ICON_LC_X, _("Reset transforms"), "transformreset");
			char cmdBuffer[64];
			core::String::formatBuf(cmdBuffer, sizeof(cmdBuffer), "transformmirror x %i", node.id());
			ImGui::CommandIconMenuItem(ICON_LC_FLIP_HORIZONTAL_2, _("Mirror X"), cmdBuffer);

			core::String::formatBuf(cmdBuffer, sizeof(cmdBuffer), "transformmirror y %i", node.id());
			ImGui::CommandIconMenuItem(ICON_LC_FLIP_VERTICAL_2, _("Mirror Y"), cmdBuffer);

			core::String::formatBuf(cmdBuffer, sizeof(cmdBuffer), "transformmirror xz %i", node.id());
			ImGui::CommandIconMenuItem(_("XZ"), _("Mirror XZ"), cmdBuffer);

			core::String::formatBuf(cmdBuffer, sizeof(cmdBuffer), "transformmirror xyz %i", node.id());
			ImGui::CommandIconMenuItem(_("XYZ"), _("Mirror XYZ"), cmdBuffer);
			ImGui::EndMenu();
		}
		if (ImGui::BeginIconMenu(ICON_LC_MENU, _("Options"))) {
			ImGui::CheckboxVar(_localSpace);
			ImGui::CheckboxVar(cfg::VoxEditTransformUpdateChildren);
			ImGui::CheckboxVar(cfg::VoxEditAutoKeyFrame);
			ImGui::EndMenu();
		}
		ImGui::EndMenuBar();
	}
}

void NodeInspectorPanel::sceneView(command::CommandExecutionListener &listener, scenegraph::SceneGraphNode &node) {
	core_trace_scoped(SceneView);

	sceneViewMenuBar(node);

	if (const scenegraph::SceneGraphNodeData *clip = scenegraph::toDataNode(&node); clip && clip->audioDataFormat()) {
		if (ImGui::IconCollapsingHeader(ICON_LC_FILE_AUDIO, _("Sound"), ImGuiTreeNodeFlags_DefaultOpen)) {
			_audioEditor.draw(*_sceneMgr.get(), *clip);
		}
	} else if (node.isAnyModelNode()) {
		float opacityPct = node.opacity() * 100.0f;
		if (ImGui::SliderFloat(_("Opacity"), &opacityPct, 0.0f, 100.0f, "%.0f %%")) {
			_sceneMgr->nodeSetOpacity(node.uuid(), opacityPct / 100.0f);
		}
		ImGui::TooltipTextUnformatted(_("Fade the whole node without changing voxels"));
	} else if (node.isLightNode()) {
		using scenegraph::LightType;
		using scenegraph::SceneGraphNodeLight;
		const auto &light = scenegraph::toLightNode(node);
		auto set = [&](const char *key, const core::String &value) { _sceneMgr->nodeSetProperty(node.uuid(), key, value); };
		const char *labels[] = {_("Point"), _("Spot"), _("Directional")};
		int type = (int)light.lightType();
		if (ImGui::Combo(_("Light type"), &type, labels, lengthof(labels))) {
			set(SceneGraphNodeLight::TypeProperty, SceneGraphNodeLight::TypeNames[type]);
		}
		ImGui::SetItemTooltipUnformatted(_("Point lights emit in all directions. Spot and directional lights follow rotation."));
		math::Vec4f rgb = color::fromRGBA(light.lightColor());
		if (ImGui::ColorEdit3(_("Light color"), &rgb.x)) {
			set(SceneGraphNodeLight::ColorProperty, core::string::toString(color::getRGBA(rgb).rgba));
		}
		float intensity = light.intensity();
		if (ImGui::DragFloat(_("Intensity"), &intensity, 0.1f, 0.0f, 1000000.0f)) {
			set(SceneGraphNodeLight::IntensityProperty, core::string::toString(intensity));
		}
		if (type == (int)LightType::Directional) {
			float radius = light.angularRadius();
			if (ImGui::DragFloat(_("Angular radius"), &radius, 0.05f, 0.0f, SceneGraphNodeLight::MaxAngularRadius, _("%.2f deg"))) {
				set(scenegraph::PropSunArea, core::string::toString(radius));
			}
			ImGui::SetItemTooltipUnformatted(_("The first visible directional light with a radius defines the path tracer sun disk."));
		}
		float range = light.range();
		if (type != (int)LightType::Directional) {
			if (ImGui::DragFloat(_("Range"), &range, 0.1f, 0.0f, 1000000.0f)) {
				set(SceneGraphNodeLight::RangeProperty, core::string::toString(range));
			}
			ImGui::SetItemTooltipUnformatted(_("Set range to zero for no distance cutoff."));
		}
		if (type == (int)LightType::Spot) {
			float angle = light.coneAngle();
			if (ImGui::DragFloat(_("Cone angle"), &angle, 0.5f, 0.01f, 180.0f, _("%.1f deg"))) {
				set(SceneGraphNodeLight::ConeAngleProperty, core::string::toString(angle));
			}
			float innerAngle = light.innerConeAngle();
			if (ImGui::DragFloat(_("Inner cone angle"), &innerAngle, 0.5f, 0.0f, angle, _("%.1f deg"))) {
				set(SceneGraphNodeLight::InnerConeAngleProperty, core::string::toString(innerAngle));
			}
		}
	}

	bool change = false;
	bool changeMultiple = false;
	bool pivotChanged = false;

	const scenegraph::FrameIndex frameIdx = _sceneMgr->currentFrame();
	scenegraph::KeyFrameIndex keyFrameIdx = node.keyFrameForFrame(frameIdx);
	math::Vec2f lightAngles;
	bool lightAimChanged = false;
	if (node.isLightNode() && scenegraph::toLightNode(node).lightType() == scenegraph::LightType::Directional) {
		const math::Mat4f world = _sceneMgr->sceneGraph().worldMatrix(node, frameIdx);
		lightAngles = scenegraph::SceneGraphNodeLight::anglesForDirection(math::Vec3f(world[2]));
		lightAimChanged = sunAngleSettings(lightAngles);
	}
	scenegraph::SceneGraphTransform &transform = node.keyFrame(keyFrameIdx).transform();
	math::Vec3f matrixTranslation = _localSpace->boolVal() ? transform.localTranslation() : transform.worldTranslation();
	math::Vec3f matrixScale = _localSpace->boolVal() ? transform.localScale() : transform.worldScale();
	math::Quatf matrixOrientation = _localSpace->boolVal() ? transform.localOrientation() : transform.worldOrientation();
	math::Vec3f matrixRotation = math::degrees(math::eulerAngles(matrixOrientation));
	math::Vec3f pivot = node.pivot();
	static const uint32_t tableFlags =
		ImGuiTableFlags_BordersInner | ImGuiTableFlags_RowBg | ImGuiTableFlags_NoSavedSettings;
	ui::ScopedStyle style;
	style.setIndentSpacing(0.0f);
	if (ImGui::BeginTable("##node_props", 4, tableFlags)) {
		const uint32_t colFlags = ImGuiTableColumnFlags_WidthFixed | ImGuiTableColumnFlags_NoResize |
								  ImGuiTableColumnFlags_NoReorder | ImGuiTableColumnFlags_NoHide;

		ImGui::TableSetupScrollFreeze(0, 1);
		ImGui::TableSetupColumn(ICON_LC_X "##reset", colFlags);
		ImGui::TableSetupColumn(ICON_LC_LOCK "##lock", colFlags);
		ImGui::TableSetupColumn(_("Value"), ImGuiTableColumnFlags_WidthStretch);
		ImGui::TableSetupColumn(_("Name"), colFlags);
		ImGui::TableHeadersRow();
		const char *reset = _("Reset");
		const char *updateTooltip = _("Update all locked nodes with this value");

		if (_localSpace->boolVal()) {
			ImGui::TableNextColumn();
			if (ImGui::Button(ICON_LC_X "##resettr")) {
				matrixTranslation[0] = matrixTranslation[1] = matrixTranslation[2] = 0.0f;
				change = true;
			}
			ImGui::TooltipTextUnformatted(reset);

			ImGui::TableNextColumn();
			if (ImGui::Button(ICON_LC_LOCK "##multipletr")) {
				changeMultiple = true;
			}
			ImGui::TooltipTextUnformatted(updateTooltip);
		} else {
			ImGui::TableNextColumn();
			ImGui::TableNextColumn();
		}
		const math::Vec3i gridRes = parseGridResolution(_gridSize->strVal());
		const float minStep = (float)core_min(gridRes.x, core_min(gridRes.y, gridRes.z));
		const float maxStep = 10.0f;
		change |= ImGui::InputXYZ(_("Translation"), matrixTranslation, nullptr, ImGuiInputTextFlags_EnterReturnsTrue, minStep, maxStep);
		change |= ImGui::IsItemDeactivatedAfterEdit();

		// ------------------

		if (_localSpace->boolVal()) {
			ImGui::TableNextColumn();
			if (ImGui::Button(ICON_LC_X "##resetrt")) {
				matrixRotation[0] = matrixRotation[1] = matrixRotation[2] = 0.0f;
				change = true;
			}
			ImGui::TooltipTextUnformatted(reset);

			ImGui::TableNextColumn();
			if (ImGui::Button(ICON_LC_LOCK "##multiplert")) {
				changeMultiple = true;
			}
			ImGui::TooltipTextUnformatted(updateTooltip);
		} else {
			ImGui::TableNextColumn();
			ImGui::TableNextColumn();
		}
		change |= ImGui::InputXYZ(_("Rotation"), matrixRotation, nullptr, ImGuiInputTextFlags_EnterReturnsTrue, 0.1f, 1.0f);
		change |= ImGui::IsItemDeactivatedAfterEdit();

		// ------------------

		if (_localSpace->boolVal()) {
			ImGui::TableNextColumn();
			if (ImGui::Button(ICON_LC_X "##resetsc")) {
				matrixScale[0] = matrixScale[1] = matrixScale[2] = 1.0f;
				change = true;
			}
			ImGui::TooltipTextUnformatted(reset);

			ImGui::TableNextColumn();
			if (ImGui::Button(ICON_LC_LOCK "##multiplesc")) {
				changeMultiple = true;
			}
			ImGui::TooltipTextUnformatted(updateTooltip);
		} else {
			ImGui::TableNextColumn();
			ImGui::TableNextColumn();
		}
		change |= ImGui::InputXYZ(_("Scale"), matrixScale, nullptr, ImGuiInputTextFlags_EnterReturnsTrue, 0.1f, 1.0f);
		change |= ImGui::IsItemDeactivatedAfterEdit();

		// ------------------

		ImGui::TableNextColumn();
		if (ImGui::Button(ICON_LC_X "##resetpv")) {
			pivot[0] = pivot[1] = pivot[2] = 0.0f;
			pivotChanged = change = true;
		}
		ImGui::TooltipTextUnformatted(reset);
		if (ImGui::Button(ICON_LC_CIRCLE_DOT "##centerpv")) {
			pivot[0] = pivot[1] = pivot[2] = 0.5f;
			pivotChanged = change = true;
		}
		ImGui::TooltipTextUnformatted(_("Center pivot"));
		ImGui::TableNextColumn();
		if (ImGui::Button(ICON_LC_LOCK "##multiplepv")) {
			_sceneMgr->nodeGroupUpdatePivot(pivot);
		}
		ImGui::TooltipTextUnformatted(updateTooltip);
		pivotChanged |= ImGui::InputXYZ(_("Pivot"), pivot, nullptr, ImGuiInputTextFlags_EnterReturnsTrue, 0.1f, 0.1f);
		pivotChanged |= ImGui::IsItemDeactivatedAfterEdit();
		change |= pivotChanged;

		ImGui::EndTable();
	}

	keyFrameInterpolationSettings(node, keyFrameIdx);

	if (node.isAnyModelNode() || (node.isGroupNode() && node.physicsBodyType() == scenegraph::PhysicsBodyType::Static)) {
		physicsSettings(node);
	}
	if (core::getVar(cfg::VoxEditShowAnimationSettings)->boolVal()) {
		ikConstraintSettings(node);
	}

	if (change || lightAimChanged) {
		const bool autoKeyFrame = core::getVar(cfg::VoxEditAutoKeyFrame)->boolVal();
		// check if a new keyframe should get generated automatically
		if (autoKeyFrame && node.keyFrame(keyFrameIdx).frameIdx != frameIdx) {
			if (_sceneMgr->nodeAddKeyFrame(node.uuid(), frameIdx)) {
				const scenegraph::KeyFrameIndex newKeyFrameIdx = node.keyFrameForFrame(frameIdx);
				core_assert(newKeyFrameIdx != keyFrameIdx);
				core_assert(newKeyFrameIdx != InvalidKeyFrame);
				keyFrameIdx = newKeyFrameIdx;
			}
		}
		if (lightAimChanged) {
			const auto &current = node.keyFrame(keyFrameIdx).transform();
			const math::Vec3f scale = current.worldScale();
			if (scale.z < 0.0f) {
				lightAngles = {-lightAngles.x, lightAngles.y + 180.0f};
			}
			const math::Quatf aim = scenegraph::SceneGraphNodeLight::orientationForAngles(lightAngles);
			math::Mat4f world = math::scale(math::mat4_cast(aim), scale);
			world[3] = math::Vec4f(current.worldTranslation(), 1.0f);
			_sceneMgr->nodeUpdateTransform(node.uuid(), world, keyFrameIdx, false);
		} else if (pivotChanged) {
			_sceneMgr->nodeUpdatePivot(node.uuid(), pivot);
		} else {
			_sceneMgr->nodeUpdateTransform(node.uuid(), matrixRotation, matrixScale, matrixTranslation, keyFrameIdx,
										   _localSpace->boolVal());
		}
	} else if (changeMultiple) {
		_sceneMgr->nodeGroupUpdateTransform(matrixRotation, matrixScale, matrixTranslation, frameIdx,
											_localSpace->boolVal());
	}
}

void NodeInspectorPanel::physicsSettings(scenegraph::SceneGraphNode &node) {
	if (!ImGui::IconCollapsingHeader(ICON_LC_WEIGHT, _("Physics"))) {
		return;
	}

	const char *bodyTypes[] = {_("None"), _("Static"), _("Kinematic"), _("Trigger")};
	int bodyType = (int)node.physicsBodyType();
	if (!node.isGroupNode() && ImGui::Combo(_("Physics body type"), &bodyType, bodyTypes, lengthof(bodyTypes))) {
		_sceneMgr->nodeSetProperty(node.uuid(), scenegraph::PropPhysicsBodyType, scenegraph::PhysicsBodyTypeNames[bodyType]);
	}
	ImGui::TooltipTextUnformatted(_("Trigger volumes detect overlaps without blocking bodies, even when hidden."));
	if (bodyType != (int)scenegraph::PhysicsBodyType::None) {
		int group = node.physicsCollisionGroup();
		if (ImGui::DragInt(_("Collision group"), &group, 1.0f, 0, UINT16_MAX, "%d", ImGuiSliderFlags_AlwaysClamp)) {
			_sceneMgr->nodeSetProperty(node.uuid(), scenegraph::PropPhysicsCollisionGroup, core::string::toString(group));
		}
		ImGui::TooltipTextUnformatted(_("Bodies in the same nonzero group pass through each other."));
		int layers = node.physicsCollisionLayers();
		if (ImGui::DragInt(_("Collision layers"), &layers, 1.0f, 0, UINT16_MAX, "%d", ImGuiSliderFlags_AlwaysClamp)) {
			_sceneMgr->nodeSetProperty(node.uuid(), scenegraph::PropPhysicsCollisionLayers, core::string::toString(layers));
		}
		ImGui::TooltipTextUnformatted(_("Bit mask of the layers this body belongs to."));
		int mask = node.physicsCollisionMask();
		if (ImGui::DragInt(_("Collision mask"), &mask, 1.0f, 0, UINT16_MAX, "%d", ImGuiSliderFlags_AlwaysClamp)) {
			_sceneMgr->nodeSetProperty(node.uuid(), scenegraph::PropPhysicsCollisionMask, core::string::toString(mask));
		}
		ImGui::TooltipTextUnformatted(_("Bit mask of the layers this body accepts. Both bodies must accept each other."));
	}
	if (bodyType == (int)scenegraph::PhysicsBodyType::Kinematic) {
		const char *shapes[] = {_("Box"), _("Sphere"), _("Capsule")};
		int shape = (int)node.physicsColliderShape();
		if (ImGui::Combo(_("Collider shape"), &shape, shapes, lengthof(shapes))) {
			_sceneMgr->nodeSetProperty(node.uuid(), scenegraph::PropPhysicsColliderShape,
									   scenegraph::PhysicsColliderShapeNames[shape]);
		}
	}
	if (bodyType != (int)scenegraph::PhysicsBodyType::None) {
		math::AABB<float> bounds;
		bool custom = node.physicsColliderBounds(bounds);
		const bool changed = ImGui::Checkbox(_("Custom collider"), &custom);
		if (changed && !custom) {
			_sceneMgr->nodeRemoveProperty(node.uuid(), scenegraph::PropPhysicsColliderBounds);
		}
		if (custom) {
			if (changed) {
				bounds = scenegraph::toAABB(node.isGroupNode() ? voxel::Region(0, 0) : _sceneMgr->sceneGraph().resolveRegion(node));
			}
			const auto shape = bodyType == (int)scenegraph::PhysicsBodyType::Kinematic
				? node.physicsColliderShape() : scenegraph::PhysicsColliderShape::Box;
			math::Vec3f center = bounds.getCenter();
			math::Vec3f size = bounds.getWidth();
			bool edited = ImGui::DragFloat3(_("Collider center"), &center.x, 0.05f);
			if (shape == scenegraph::PhysicsColliderShape::Box) {
				edited |= ImGui::DragFloat3(_("Collider size"), &size.x, 0.05f, 0.001f, 1048576.0f, "%.3f", ImGuiSliderFlags_AlwaysClamp);
			} else {
				const bool capsule = shape == scenegraph::PhysicsColliderShape::Capsule;
				float radius = 0.5f * core_max(size.x, size.z);
				if (!capsule) {
					radius = core_max(radius, size.y * 0.5f);
				}
				float length = core_max(0.0f, size.y - radius * 2.0f);
				edited |= ImGui::DragFloat(_("Collider radius"), &radius, 0.05f, 0.001f, 524288.0f, "%.3f", ImGuiSliderFlags_AlwaysClamp);
				size = math::Vec3f(radius * 2.0f);
				if (capsule) {
					edited |= ImGui::DragFloat(_("Capsule length"), &length, 0.05f, 0.0f, 1048576.0f, "%.3f", ImGuiSliderFlags_AlwaysClamp);
					ImGui::TooltipTextUnformatted(_("Length of the straight section along local Y, excluding both rounded ends."));
					size.y += length;
				}
			}
			if (changed || edited) {
				const core::String value = scenegraph::SceneGraphNode::encodeColliderBounds({center - size * 0.5f, center + size * 0.5f});
				if (!value.empty()) {
					_sceneMgr->nodeSetProperty(node.uuid(), scenegraph::PropPhysicsColliderBounds, value);
				}
			}
		}
	}
	if (bodyType == (int)scenegraph::PhysicsBodyType::Kinematic) {
		float mass = node.physicsMass();
		if (ImGui::DragFloat(_("Mass"), &mass, 0.1f, scenegraph::KinematicBody::MinMass, scenegraph::KinematicBody::MaxMass,
							 "%.2f", ImGuiSliderFlags_AlwaysClamp)) {
			_sceneMgr->nodeSetProperty(node.uuid(), scenegraph::PropPhysicsMass, core::string::toString(mass));
		}
		ImGui::TooltipTextUnformatted(_("Heavier bodies gain less speed from the same impulse"));
		float bounciness = node.physicsBounciness();
		if (ImGui::SliderFloat(_("Bounciness"), &bounciness, 0.0f, 1.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp)) {
			_sceneMgr->nodeSetProperty(node.uuid(), scenegraph::PropPhysicsBounciness, core::string::toString(bounciness));
		}
		ImGui::TooltipTextUnformatted(_("Fraction of impact speed reflected along the blocked axis"));
		float friction = node.physicsFriction();
		if (ImGui::SliderFloat(_("Ground friction"), &friction, 0.0f, 1.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp)) {
			_sceneMgr->nodeSetProperty(node.uuid(), scenegraph::PropPhysicsFriction, core::string::toString(friction));
		}
		ImGui::TooltipTextUnformatted(_("Control how quickly this body slows down on the ground"));
		bool stepUp = node.physicsStepUp();
		if (ImGui::Checkbox(_("Step up"), &stepUp)) {
			_sceneMgr->nodeSetProperty(node.uuid(), scenegraph::PropPhysicsStepUp, stepUp ? "true" : "false");
		}
		ImGui::TooltipTextUnformatted(_("Allow this body to step over low obstacles while grounded"));
	}
}

void NodeInspectorPanel::ikConstraintSettings(scenegraph::SceneGraphNode &node) {
	if (!ImGui::IconCollapsingHeader(ICON_LC_BONE, _("IK Constraints"))) {
		return;
	}

	const scenegraph::SceneGraph &sceneGraph = _sceneMgr->sceneGraph();
	const bool hasConstraint = node.hasIKConstraint();
	scenegraph::IKConstraint constraint;
	if (hasConstraint) {
		constraint = *node.ikConstraint();
	}

	bool changed = false;

	const scenegraph::SceneGraphNode *first = sceneGraph.parentNode(node);
	if (!constraint.hasEffector() && first && !first->isRootNode() && ImGui::BeginMenu(_("Create IK chain"))) {
		ImGui::TextDisabled("%s", _("Choose the anchor"));
		core::UUID anchor;
		for (const scenegraph::SceneGraphNode *parent = first; parent && !parent->isRootNode();
			 parent = sceneGraph.parentNode(*parent)) {
			ImGui::PushID(parent->id());
			if (ImGui::MenuItem(parent->name().c_str())) {
				anchor = parent->uuid();
			}
			ImGui::PopID();
			if (parent->isIKAnchor()) {
				break;
			}
		}
		ImGui::EndMenu();
		if (anchor.isValid()) {
			_sceneMgr->createIKChain(node.uuid(), anchor);
			return;
		}
	}

	// Enable/disable IK constraint
	bool enabled = hasConstraint;
	if (ImGui::Checkbox(_("Enable IK"), &enabled)) {
		if (enabled && !hasConstraint) {
			_sceneMgr->nodeSetIKConstraint(node.uuid(), constraint);
		} else if (!enabled && hasConstraint) {
			_sceneMgr->nodeRemoveIKConstraint(node.uuid());
		}
		return;
	}

	if (!enabled) {
		return;
	}

	// Anchor toggle
	if (ImGui::Checkbox(_("Anchor"), &constraint.anchor)) {
		changed = true;
	}
	ImGui::TooltipTextUnformatted(_("Mark this node as a fixed point in the IK chain"));

	// Visibility toggle
	if (ImGui::Checkbox(_("Visible"), &constraint.visible)) {
		changed = true;
	}

	// Effector node selection
	const char *effectorName = _("None");
	const scenegraph::SceneGraphNode *effectorNode = nullptr;
	if (constraint.hasEffector()) {
		effectorNode = sceneGraph.findNodeByUUID(constraint.effectorUUID);
		if (effectorNode != nullptr) {
			effectorName = effectorNode->name().c_str();
		}
	}
	if (ImGui::BeginCombo(_("Target"), effectorName)) {
		// Option to clear the effector
		if (ImGui::Selectable(_("None"), !constraint.hasEffector())) {
			constraint.effectorUUID = core::UUID();
			changed = true;
		}
		// List all nodes that could be effectors
		for (auto iter = sceneGraph.beginAll(); iter != sceneGraph.end(); ++iter) {
			const scenegraph::SceneGraphNode &candidate = *iter;
			if (candidate.uuid() == node.uuid()) {
				continue;
			}
			ImGui::PushID(candidate.id());
			const bool isSelected = (constraint.effectorUUID == candidate.uuid());
			if (ImGui::Selectable(candidate.name().c_str(), isSelected)) {
				constraint.effectorUUID = candidate.uuid();
				changed = true;
			}
			if (isSelected) {
				ImGui::SetItemDefaultFocus();
			}
			ImGui::PopID();
		}
		ImGui::EndCombo();
	}
	ImGui::TooltipTextUnformatted(_("The target node the IK chain tries to reach"));

	if (effectorNode) {
		const int frame = _sceneMgr->currentFrame();
		float weight = scenegraph::IKSolver::influence(node, frame);
		if (ImGui::SliderFloat(_("IK influence"), &weight, 0, 1, "%.2f", ImGuiSliderFlags_AlwaysClamp)) {
			_sceneMgr->setIKInfluence(node.uuid(), frame, weight);
		}
		ImGui::TooltipTextUnformatted(_("Keys the influence at this frame. Zero uses the authored pose."));
		if (ImGui::Button(_("Bake IK"))) {
			_bakeRange[0] = 0;
			_bakeRange[1] = sceneGraph.maxFrames();
			ImGui::OpenPopup("##bakeIK");
		}
		if (ImGui::BeginPopup("##bakeIK")) {
			ImGui::InputInt2(_("Frame range"), _bakeRange);
			ImGui::BeginDisabled(_bakeRange[0] < 0 || _bakeRange[1] < _bakeRange[0] || _bakeRange[1] > sceneGraph.maxFrames());
			if (ImGui::Button(_("Bake selected frames")) && _sceneMgr->bakeIK(node.uuid(), _bakeRange[0], _bakeRange[1])) {
				ImGui::CloseCurrentPopup();
			}
			ImGui::EndDisabled();
			ImGui::EndPopup();
		}
		const scenegraph::IKSolveResult result = scenegraph::IKSolver::solve(sceneGraph, node, _sceneMgr->currentFrame());
		const char *status = _("Invalid chain");
		switch (result.status) {
		case scenegraph::IKSolveStatus::Muted: status = _("FK"); break;
		case scenegraph::IKSolveStatus::Blended: status = _("Blended"); break;
		case scenegraph::IKSolveStatus::InvalidTarget: status = _("Target inside chain"); break;
		case scenegraph::IKSolveStatus::Reached: status = _("Reached"); break;
		case scenegraph::IKSolveStatus::Unreachable: status = _("Out of reach"); break;
		case scenegraph::IKSolveStatus::Stalled: status = _("Stalled"); break;
		case scenegraph::IKSolveStatus::IterationLimit: status = _("Iteration limit"); break;
		case scenegraph::IKSolveStatus::InvalidChain: break;
		}
		ImGui::Text(_("%s | %.3f voxels | %d iterations"), status, result.finalDistance, result.iterations);
	}
	if (effectorNode && ImGui::Button(_("Select target"))) {
		_sceneMgr->nodeActivate(effectorNode->uuid());
		return;
	}

	if (constraint.hasEffector()) {
		const scenegraph::SceneGraphNode *pole = sceneGraph.findNodeByUUID(constraint.poleUUID);
		if (ImGui::BeginCombo(_("Pole target"), pole ? pole->name().c_str() : _("None"))) {
			if (ImGui::Selectable(_("None"), !pole)) {
				constraint.poleUUID = core::UUID();
				changed = true;
			}
			for (auto it = sceneGraph.beginAll(); it != sceneGraph.end(); ++it) {
				const scenegraph::SceneGraphNode &candidate = *it;
				if (&candidate == &node || &candidate == effectorNode || candidate.isRootNode()) {
					continue;
				}
				ImGui::PushID(candidate.id());
				if (ImGui::Selectable(candidate.name().c_str(), &candidate == pole)) {
					constraint.poleUUID = candidate.uuid();
					changed = true;
				}
				ImGui::PopID();
			}
			ImGui::EndCombo();
		}
		ImGui::TooltipTextUnformatted(_("Sets the bend direction of a two-segment limb"));
		if (pole) {
			changed |= ImGui::SliderAngle(_("Pole angle"), &constraint.poleAngle, -180, 180);
			if (ImGui::Button(_("Select pole"))) {
				_sceneMgr->nodeActivate(pole->uuid());
				return;
			}
		}
	}
	static const char *axes[] = {"X", "Y", "Z"};
	changed |= ImGui::Combo(_("Twist axis"), &constraint.axis, axes, 3);
	changed |= ImGui::Checkbox(_("Hinge"), &constraint.hinge);
	if (ImGui::Button(_("Set rest pose"))) {
		constraint.rest = scenegraph::sampleLocalTransform(*node.keyFrames(), _sceneMgr->currentFrame()).localOrientation();
		changed = true;
	}
	ImGui::SameLine();
	if (ImGui::Button(_("Reset rest pose"))) {
		constraint.rest = math::Quatf::identity();
		changed = true;
	}

	// Roll limits
	float rollMinDeg = math::degrees(constraint.rollMin);
	float rollMaxDeg = math::degrees(constraint.rollMax);
	if (constraint.rollMax - constraint.rollMin >= math::twoPi) {
		rollMinDeg = -180.0f;
		rollMaxDeg = 180.0f;
	}
	if (ImGui::DragFloat(_("Roll min"), &rollMinDeg, 1.0f, -180.0f, rollMaxDeg, "%.1f deg")) {
		constraint.rollMin = math::radians(math::min(rollMinDeg, rollMaxDeg));
		constraint.rollMax = math::radians(rollMaxDeg);
		changed = true;
	}
	if (ImGui::DragFloat(_("Roll max"), &rollMaxDeg, 1.0f, rollMinDeg, 180.0f, "%.1f deg")) {
		constraint.rollMin = math::radians(rollMinDeg);
		constraint.rollMax = math::radians(math::max(rollMinDeg, rollMaxDeg));
		changed = true;
	}

	// Swing limits
	if (!constraint.hinge && ImGui::IconCollapsingHeader(ICON_LC_CIRCLE, _("Swing Limits"))) {
		int removeIdx = -1;
		static const uint32_t swingTableFlags =
			ImGuiTableFlags_BordersInner | ImGuiTableFlags_RowBg | ImGuiTableFlags_NoSavedSettings;
		if (constraint.swingLimits.size() > 0 && ImGui::BeginTable("##swinglimits", 4, swingTableFlags)) {
			const uint32_t colFlags = ImGuiTableColumnFlags_WidthFixed | ImGuiTableColumnFlags_NoResize |
									  ImGuiTableColumnFlags_NoReorder | ImGuiTableColumnFlags_NoHide;
			ImGui::TableSetupColumn(_("Yaw"), ImGuiTableColumnFlags_WidthStretch);
			ImGui::TableSetupColumn(_("Pitch"), ImGuiTableColumnFlags_WidthStretch);
			ImGui::TableSetupColumn(_("Radius"), ImGuiTableColumnFlags_WidthStretch);
			ImGui::TableSetupColumn("##delete", colFlags);
			ImGui::TableHeadersRow();

			for (size_t i = 0; i < constraint.swingLimits.size(); ++i) {
				ImGui::PushID((int)i);
				auto &limit = constraint.swingLimits[i];
				ImGui::TableNextRow();

				ImGui::TableNextColumn();
				float yaw = math::degrees(limit.center.x);
				ImGui::SetNextItemWidth(-FLT_MIN);
				if (ImGui::DragFloat("##yaw", &yaw, 1.0f, -180.0f, 180.0f, "%.1f deg")) {
					limit.center.x = math::radians(yaw);
					changed = true;
				}

				ImGui::TableNextColumn();
				float pitch = math::degrees(limit.center.y);
				ImGui::SetNextItemWidth(-FLT_MIN);
				if (ImGui::DragFloat("##pitch", &pitch, 1.0f, -180.0f, 180.0f, "%.1f deg")) {
					limit.center.y = math::radians(pitch);
					changed = true;
				}

				ImGui::TableNextColumn();
				float radiusDeg = math::degrees(limit.radius);
				ImGui::SetNextItemWidth(-FLT_MIN);
				if (ImGui::DragFloat("##radius", &radiusDeg, 1.0f, 0.0f, 180.0f, "%.1f deg")) {
					limit.radius = math::radians(radiusDeg);
					changed = true;
				}

				ImGui::TableNextColumn();
				if (ImGui::Button(ICON_LC_TRASH)) {
					removeIdx = (int)i;
				}
				ImGui::PopID();
			}
			ImGui::EndTable();
		}
		if (removeIdx >= 0) {
			constraint.swingLimits.erase(removeIdx);
			changed = true;
		}
		if (ImGui::IconButton(ICON_LC_PLUS, _("Add swing limit"))) {
			scenegraph::IKConstraint::RadiusConstraint rc;
			rc.radius = math::halfPi;
			constraint.swingLimits.push_back(rc);
			changed = true;
		}
	}

	if (changed) {
		_sceneMgr->nodeSetIKConstraint(node.uuid(), constraint);
	}
}

void NodeInspectorPanel::detailView(scenegraph::SceneGraphNode &node) {
	const core::String &uuidStr = node.uuid().str();
	ImGui::Text(_("UUID: %s"), uuidStr.c_str());

	core::String deleteKey;
	static const uint32_t tableFlags =
		ImGuiTableFlags_Reorderable | ImGuiTableFlags_Resizable | ImGuiTableFlags_ScrollX | ImGuiTableFlags_ScrollY |
		ImGuiTableFlags_BordersInner | ImGuiTableFlags_RowBg | ImGuiTableFlags_NoSavedSettings;
	ui::ScopedStyle style;
	style.setIndentSpacing(0.0f);
	if (ImGui::BeginTable("##nodelist", 3, tableFlags)) {
		const uint32_t colFlags = ImGuiTableColumnFlags_WidthFixed | ImGuiTableColumnFlags_NoResize |
								  ImGuiTableColumnFlags_NoReorder | ImGuiTableColumnFlags_NoHide;

		ImGui::TableSetupColumn(_("Name"), ImGuiTableColumnFlags_WidthStretch);
		ImGui::TableSetupColumn(_("Value"), ImGuiTableColumnFlags_WidthStretch);
		ImGui::TableSetupColumn("##nodepropertydelete", colFlags);
		ImGui::TableHeadersRow();

		ImGuiListClipper clipper;
		clipper.Begin(node.properties().size());
		while (clipper.Step()) {
			auto entry = core::next(node.properties().begin(), clipper.DisplayStart);
			for (int row = clipper.DisplayStart; row < clipper.DisplayEnd; ++row, ++entry) {
				ImGui::TableNextRow();
				ImGui::TableNextColumn();
				ImGui::TextUnformatted(entry->key.c_str());
				ImGui::TableNextColumn();
				bool propertyAlreadyHandled = false;

				if (node.type() == scenegraph::SceneGraphNodeType::Camera) {
					propertyAlreadyHandled =
						handleCameraProperty(scenegraph::toCameraNode(node), entry->key, entry->value);
				}

				if (!propertyAlreadyHandled) {
					const core::String &id = core::String::format("##%s-%s", node.uuid().str().c_str(), entry->key.c_str());
					if (entry->value == "true" || entry->value == "false") {
						bool value = core::string::toBool(entry->value);
						if (ImGui::Checkbox(id.c_str(), &value)) {
							_sceneMgr->nodeSetProperty(node.uuid(), entry->key, value ? "true" : "false");
						}
					} else {
						core::String value = entry->value;
						if (ImGui::InputText(id.c_str(), &value,
											 ImGuiInputTextFlags_EnterReturnsTrue |
												 ImGuiInputTextFlags_AutoSelectAll)) {
							_sceneMgr->nodeSetProperty(node.uuid(), entry->key, value);
						}
					}
				}
				ImGui::TableNextColumn();
				const core::String &deleteId =
					core::String::format(ICON_LC_TRASH "##%s-%s-delete", node.uuid().str().c_str(), entry->key.c_str());
				if (ImGui::Button(deleteId.c_str())) {
					deleteKey = entry->key;
				}
				ImGui::TooltipTextUnformatted(_("Delete this node property"));
			}
		}

		ImGui::TableNextRow();
		ImGui::TableNextColumn();
		ImGui::InputText("##newpropertykey", &_propertyKey);
		ImGui::TableNextColumn();
		ImGui::InputText("##newpropertyvalue", &_propertyValue);
		ImGui::TableNextColumn();
		if (ImGui::Button(ICON_LC_PLUS "###nodepropertyadd")) {
			_sceneMgr->nodeSetProperty(node.uuid(), _propertyKey, _propertyValue);
			_propertyKey = _propertyValue = "";
		}
		ImGui::TooltipTextUnformatted(_("Add a new node property"));

		ImGui::EndTable();
	}

	if (!deleteKey.empty()) {
		_sceneMgr->nodeRemoveProperty(node.uuid(), deleteKey);
	}
}

bool NodeInspectorPanel::handleCameraProperty(scenegraph::SceneGraphNodeCamera &node, const core::String &key,
											  const core::String &value) {
	const core::String &id = core::String::format("##%s-%s", node.uuid().str().c_str(), key.c_str());
	if (key == scenegraph::PropCamMode) {
		int currentMode = value == scenegraph::SceneGraphNodeCamera::Modes[0] ? 0 : 1;

		if (ImGui::BeginCombo(id.c_str(), scenegraph::SceneGraphNodeCamera::Modes[currentMode])) {
			for (int n = 0; n < lengthof(scenegraph::SceneGraphNodeCamera::Modes); n++) {
				const bool isSelected = (currentMode == n);
				if (ImGui::Selectable(scenegraph::SceneGraphNodeCamera::Modes[n], isSelected)) {
					_sceneMgr->nodeSetProperty(node.uuid(), key, scenegraph::SceneGraphNodeCamera::Modes[n]);
				}
				if (isSelected) {
					ImGui::SetItemDefaultFocus();
				}
			}
			ImGui::EndCombo();
		}
	} else if (scenegraph::SceneGraphNodeCamera::isFloatProperty(key)) {
		float fvalue = core::string::toFloat(value);
		if (ImGui::InputFloat(id.c_str(), &fvalue, ImGuiInputTextFlags_EnterReturnsTrue)) {
			_sceneMgr->nodeSetProperty(node.uuid(), key, core::string::toString(fvalue));
		}
	} else if (scenegraph::SceneGraphNodeCamera::isIntProperty(key)) {
		int ivalue = core::string::toInt(value);
		if (ImGui::InputIntWithButtons(id.c_str(), &ivalue, 1, 100, ImGuiInputTextFlags_EnterReturnsTrue)) {
			_sceneMgr->nodeSetProperty(node.uuid(), key, core::string::toString(ivalue));
		}
	} else {
		return false;
	}
	return true;
}

void NodeInspectorPanel::updateModelRegionSizes() {
	if (_regionSizes->isDirty()) {
		_validRegionSizes.clear();
		core::DynamicArray<core::String> strs;
		core::string::splitString(_regionSizes->strVal(), strs, ",");
		_validRegionSizes.reserve(strs.size());
		for (const core::String &s : strs) {
			math::Vec3i maxs(0);
			core::string::parseIVec3(s, &maxs[0]);
			const voxel::Region region(math::Vec3i(0), maxs);
			if (_sceneMgr->exceedsMaxSuggestedVolumeSize(region)) {
				continue;
			}
			_validRegionSizes.push_back(maxs);
		}
		_regionSizes->markClean();
	}
}

void NodeInspectorPanel::update(const char *id, bool sceneMode, command::CommandExecutionListener &listener) {
	core_trace_scoped(NodeInspectorPanel);
	static ui::ScopedPanel panel(cfg::VoxEditShowNodeInspector);
	if (!panel.isOpen()) {
		return;
	}
	const core::String &title = makeTitle(ICON_LC_LOCATE, sceneMode ? _("Node Inspector") : _("Volume Inspector"), id);

	if (ui::ScopedPanel::Scope scope =
			panel.begin(title.c_str(), ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_MenuBar)) {
		if (sceneMode) {
			const scenegraph::SceneGraph &sceneGraph = _sceneMgr->sceneGraph();
			if (sceneGraph.hasNode(sceneGraph.activeNodeUUID())) {
				sceneView(listener, sceneGraph.node(sceneGraph.activeNodeUUID()));
			}
		} else {
			modelView(listener);
		}
	}
}

} // namespace voxedit
