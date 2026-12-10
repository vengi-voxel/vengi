/**
 * @file
 */

#include "OSMImportPanel.h"
#include "app/Async.h"
#include "app/I18N.h"
#include "color/ColorUtil.h"
#include "core/ConfigVar.h"
#include "core/Var.h"
#include "gis/GlobeProjection.h"
#include "io/FilesystemArchive.h"
#include "math/Scalar.h"
#include "ui/IMGUIApp.h"
#include "ui/IMGUIEx.h"
#include "ui/IconsLucide.h"
#include "ui/ScopedStyle.h"
#include "ui/Style.h"
#include "voxedit-util/Config.h"
#include "voxedit-util/SceneManager.h"
#include "osm_globe_png.h"

namespace voxedit {

OSMImportPanel::OSMImportPanel(ui::IMGUIApp *app, const core::SharedPtr<SceneManager> &sceneMgr)
	: Panel(app, "###osmimport"), _sceneMgr(sceneMgr) {
	// St. Michaelis (Michel), Hamburg.
	_options.lat = 53.548333;
	_options.lon = 9.978889;
	_globeLatitude = (float)_options.lat;
	_globeLongitude = (float)_options.lon;
}

void OSMImportPanel::open() {
	_open = true;
	_focus = true;
}

void OSMImportPanel::shutdown() {
	if (_globeTexture) {
		_globeTexture->shutdown();
		_globeTexture = {};
	}
	_globeDirty = true;
}

void OSMImportPanel::updateGlobeTexture() {
	if (!_globeDirty) {
		return;
	}
	_globeDirty = false;
	if (!_earthMap) {
		// Natural Earth 1:110m land, rasterized in equirectangular coordinates.
		_earthMap = image::loadImageLimited("OSM globe", (const uint8_t *)osm_globe_png_data,
										  osm_globe_png_size, image::MaxEmbeddedImageDimension);
		if (!_earthMap || _earthMap->width() <= 0) {
			return;
		}
	}
	constexpr int size = 192;
	if (!_globeTexture) {
		_globeTexture = core::make_shared<video::Texture>(video::createDefaultTextureConfig(), size, size, "osmglobe");
	}
	const gis::GlobeProjection projection(_globeLatitude, _globeLongitude);
	core::DynamicArray<color::RGBA> pixels;
	pixels.resize(size * size);
	for (int row = 0; row < size; ++row) {
		const float y = 1.0f - (2.0f * row + 1.0f) / size;
		for (int column = 0; column < size; ++column) {
			const float x = (2.0f * column + 1.0f) / size - 1.0f;
			color::RGBA &pixel = pixels[row * size + column];
			if (x * x + y * y > 1.0f) {
				pixel = color::RGBA(0, 0, 0, 0);
				continue;
			}
			const math::Vec2f uv = gis::GlobeProjection::equirectangularUV(projection.unproject(x, y));
			const int u = math::clamp((int)(uv.x * _earthMap->width()), 0, _earthMap->width() - 1);
			const int v = math::clamp((int)(uv.y * _earthMap->height()), 0, _earthMap->height() - 1);
			pixel = _earthMap->colorAt(u, v);
		}
	}
	_globeTexture->upload((const uint8_t *)pixels.data());
}

bool OSMImportPanel::drawGlobe() {
	const float side = math::clamp(ImGui::GetContentRegionAvail().x, 1.0f, ImGui::Size(24.0f));
	const float radius = side * 0.5f;
	const ImVec2 origin = ImGui::GetCursorScreenPos();
	const ImVec2 center(origin.x + radius, origin.y + radius);
	const bool clicked = ImGui::InvisibleButton("##globe", ImVec2(side, side));
	if (ImGui::IsItemActivated()) {
		_globeDragged = false;
	}
	if (ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left)) {
		const ImVec2 delta = ImGui::GetIO().MouseDelta;
		const float degreesPerPixel = 90.0f / radius;
		_globeLongitude = gis::GlobeProjection::wrapLongitude(_globeLongitude - delta.x * degreesPerPixel);
		_globeLatitude = gis::GlobeProjection::clampViewLatitude(_globeLatitude + delta.y * degreesPerPixel);
		_globeDirty = _globeDirty || delta.x != 0.0f || delta.y != 0.0f;
		_globeDragged = true;
	}
	if (ImGui::IsItemHovered()) {
		ImGui::SetTooltip("%s", _("Drag to rotate. Click to set the map center."));
	}
	const gis::GlobeProjection projection(_globeLatitude, _globeLongitude);
	const ImVec2 mouse = ImGui::GetMousePos();
	const float x = (mouse.x - center.x) / radius, y = (center.y - mouse.y) / radius;
	const bool selected = clicked && !_globeDragged && x * x + y * y <= 1.0f;
	if (selected) {
		const math::Vec2f coordinates = projection.unproject(x, y);
		_options.lat = gis::clampOSMLatitude(coordinates.x);
		_options.lon = coordinates.y;
	}
	updateGlobeTexture();
	ImDrawList *draw = ImGui::GetWindowDrawList();
	if (_globeTexture) {
		draw->AddImage(_globeTexture->handle(), origin, ImVec2(origin.x + side, origin.y + side));
	}
	draw->AddCircle(center, radius, ImGui::GetColorU32(ImVec4(style::color(style::ColorOSMGlobeOutline))), 64);
	if (_options.valid()) {
		const math::Vec3f pin = projection.project((float)_options.lat, (float)_options.lon);
		if (pin.z >= 0.0f) {
			const ImVec2 position(center.x + pin.x * radius, center.y - pin.y * radius);
			const float pinRadius = ImGui::Size(0.5f);
			draw->AddCircleFilled(position, pinRadius, ImGui::GetColorU32(ImVec4(style::color(style::ColorOSMCenterPin))));
			draw->AddCircle(position, pinRadius,
							ImGui::GetColorU32(ImVec4(style::color(style::ColorOSMSelectionHighlight))));
		}
	}
	return selected;
}

void OSMImportPanel::requestPreview(const core::String &endpoint) {
	_message = nullptr;
	_preview = {};
	const io::ArchivePtr archive = io::openFilesystemArchive(_app->filesystem(), "", false);
	_previewFuture = app::async([archive, endpoint, options = _options]() {
		PreviewResult result;
		result.json = gis::OSMDataLoader::download(archive, options, endpoint);
		if (!result.json.empty()) {
			const voxelformat::OSMFormat format;
			if (!format.preview(result.json, options, result.map) || result.map.triangles.empty()) {
				return PreviewResult{};
			}
		}
		return result;
	});
}

void OSMImportPanel::requestImport() {
	_message = _sceneMgr->startOSMImport(_preview.json, _options) ? nullptr : _("Could not start the OpenStreetMap import.");
}

void OSMImportPanel::drawMap() const {
	const ImVec2 origin = ImGui::GetCursorScreenPos();
	const float side = math::max(1.0f, ImGui::GetContentRegionAvail().x);
	const ImVec2 end(origin.x + side, origin.y + side);
	const ImVec2 center(origin.x + side * 0.5f, origin.y + side * 0.5f);
	const float radius = side * 0.44f;
	ImGui::Dummy(ImVec2(side, side));
	ImDrawList *draw = ImGui::GetWindowDrawList();
	draw->AddRectFilled(origin, end, ImGui::GetColorU32(ImVec4(style::color(style::ColorOSMMapBackground))));
	draw->PushClipRect(origin, end, true);
	const auto project = [&](const math::Vec2f &pos) {
		return ImVec2(center.x + pos.x * radius, center.y - pos.y * radius);
	};
	// Adjacent triangles form one feature. Antialias the selection outline only.
	const ImDrawFlags flags = draw->Flags;
	draw->Flags &= ~ImDrawFlags_AAFill;
	for (const auto &triangle : _preview.map.triangles) {
		const color::RGBA color = triangle.color;
		draw->AddTriangleFilled(project(triangle.a), project(triangle.b), project(triangle.c),
							ImGui::ColorConvertFloat4ToU32(ImVec4(color::fromRGBA(color.r, color.g, color.b))));
	}
	draw->Flags = flags;
	draw->AddCircle(center, radius, ImGui::GetColorU32(ImVec4(style::color(style::ColorOSMSelectionOutline))), 64,
					ImGui::Size(0.5f));
	draw->AddCircle(center, radius, ImGui::GetColorU32(ImVec4(style::color(style::ColorOSMSelectionHighlight))), 64,
					ImGui::Size(0.25f));
	draw->PopClipRect();
}

void OSMImportPanel::update() {
	if (_previewFuture.ready()) {
		_preview = _previewFuture.get();
		_previewFuture = {};
		if (_preview.json.empty()) {
			_message = _("No map data received. Check the coordinates, layers, and Overpass endpoint.");
		}
	}
	if (!_open) {
		return;
	}
	if (_focus) {
		ImGui::SetNextWindowFocus();
		_focus = false;
	}
	ImGui::SetNextWindowSize(ImVec2(ImGui::Size(55.0f), ImGui::Size(86.25f)), ImGuiCond_FirstUseEver);
	const core::String &title = makeTitle(ICON_LC_MAP, _("Import OpenStreetMap"), "###osmimport");
	// Keep the square preview's width independent of vertical overflow.
	if (ImGui::Begin(title.c_str(), &_open, ImGuiWindowFlags_AlwaysVerticalScrollbar)) {
		const bool busy = _previewFuture.valid() || _sceneMgr->isOSMImportRunning();
		ImGui::BeginDisabled(busy);
		bool changed = drawGlobe();
		changed |= ImGui::InputDouble(_("Latitude"), &_options.lat, 0.0, 0.0, "%.6f");
		changed |= ImGui::InputDouble(_("Longitude"), &_options.lon, 0.0, 0.0, "%.6f");
		changed |= ImGui::InputDouble(_("Radius (km)"), &_options.radiusKm, 0.0, 0.0, "%.3f");
		const core::VarPtr &scale = core::getVar(cfg::VoxformatOSMMetersPerVoxel);
		ImGui::InputVarFloat(scale);
		ImGui::CheckboxVar(cfg::VoxformatOSMMergeTerrain);
		changed |= ImGui::Checkbox(_("Buildings"), &_options.includeBuildings);
		ImGui::SameLine();
		changed |= ImGui::Checkbox(_("Roads and railways"), &_options.includeRoads);
		changed |= ImGui::Checkbox(_("Natural features"), &_options.includeNatural);
		ImGui::SameLine();
		changed |= ImGui::Checkbox(_("Water"), &_options.includeWater);
		ImGui::SameLine();
		changed |= ImGui::Checkbox(_("Land use"), &_options.includeLanduse);
		const core::VarPtr &url = core::getVar(cfg::VoxformatOSMURL);
		changed |= ImGui::InputVarString(url);
		if (changed) {
			_preview = {};
			_message = nullptr;
		}
		const bool valid = _options.valid();
		const float metersPerVoxel = scale->floatVal();
		const bool validScale = math::isfinite(metersPerVoxel) && metersPerVoxel > 0.0f;
		const core::String endpoint = url->strVal().trim();
		const bool hasLayer = _options.includeBuildings || _options.includeRoads || _options.includeNatural ||
			_options.includeWater || _options.includeLanduse;
		ImGui::BeginDisabled(!valid || !hasLayer || endpoint.empty());
		if (ImGui::Button(_("Preview"))) {
			requestPreview(endpoint);
		}
		ImGui::EndDisabled();
		ImGui::SameLine();
		ImGui::BeginDisabled(_preview.json.empty() || !validScale || _sceneMgr->isLocked() || _sceneMgr->isLoading());
		if (ImGui::Button(_("Import"))) {
			requestImport();
		}
		ImGui::EndDisabled();
		ImGui::EndDisabled();
		if (_previewFuture.valid()) {
			ImGui::TextUnformatted(_("Loading map data..."));
		} else if (_sceneMgr->isOSMImportRunning()) {
			const core::String progressText = _sceneMgr->sceneJobProgressText();
			ImGui::TextUnformatted(progressText.c_str());
			ImGui::ProgressBar(_sceneMgr->sceneJobProgress(), ImVec2(-1.0f, 0.0f));
			if (ImGui::Button(_("Cancel"))) {
				_sceneMgr->cancelSceneJob();
			}
		} else if (!valid) {
			ImGui::TextWrapped("%s", _("Enter valid coordinates and a positive radius."));
		} else if (endpoint.empty()) {
			ImGui::TextWrapped("%s", _("Enter an Overpass API URL."));
		} else if (!validScale) {
			ImGui::TextWrapped("%s", _("Enter a positive number of meters per voxel."));
		} else if (_message) {
			ImGui::TextWrapped("%s", _message);
		}
		if (valid && validScale) {
			const double width = 2.0 * math::ceil(_options.radiusKm * 1000.0 / metersPerVoxel) + 1.0;
			if (_sceneMgr->exceedsMaxSuggestedVolumeSize(2.0 * width * width)) {
				const int suggestedSize = core::getVar(cfg::VoxEditMaxSuggestedVolumeSize)->intVal();
				ui::ScopedStyle warning;
				warning.setColor(ImGuiCol_Text, style::color(style::ColorWarningText));
				ImGui::TextWrapped(_("Estimated ground size: %.0f x 2 x %.0f voxels. This exceeds the suggested volume size of %d cubed."),
								   width, width, suggestedSize);
			}
		}
		if (!_preview.json.empty()) {
			drawMap();
			ImGui::TextLinkOpenURL(_("OpenStreetMap contributors"), "https://www.openstreetmap.org/copyright");
		}
	}
	ImGui::End();
}

} // namespace voxedit
