/**
 * @file
 */

#pragma once

#include "core/SharedPtr.h"
#include "core/String.h"
#include "core/collection/DynamicArray.h"
#include "core/concurrent/Lock.h"
#include "io/Archive.h"
#include "palette/OpenFilamentDB.h"
#include "palette/Palette.h"

namespace scenegraph {
class SceneGraphNode;
}

namespace ui {
class IMGUIApp;
}

namespace voxedit {

class SceneManager;
typedef core::SharedPtr<SceneManager> SceneManagerPtr;

class OpenFilamentDialog {
public:
	struct SelectedEntry {
		core::String key;
		palette::OFDVariant variant;
	};

private:
	struct AsyncState {
		core_trace_mutex(core::Lock, lock, "OpenFilamentDialog");
		uint32_t brandsGen = 0;
		uint32_t materialsGen = 0;
		uint32_t variantsGen = 0;

		bool brandsLoading = false;
		bool materialsLoading = false;
		bool variantsLoading = false;
		bool brandsLoaded = false;

		core::String error;
		core::String loadedBrandSlug;
		core::String loadedMaterialSlug;

		core::DynamicArray<palette::OFDBrand> brands;
		core::DynamicArray<palette::OFDMaterial> materials;
		core::DynamicArray<palette::OFDVariant> variants;
	};

	ui::IMGUIApp *_app;
	SceneManagerPtr _sceneMgr;
	io::ArchivePtr _archive;
	core::SharedPtr<AsyncState> _state;

	bool _openPopup = false;
	bool _open = false;
	bool _searchFittingColors = false;
	bool _pendingAutoSelectMaterial = false;

	core::String _brandFilter;
	core::String _selectedBrandSlug;
	core::String _selectedBrandName;
	core::String _selectedMaterialSlug;
	core::String _variantFilter;

	core::DynamicArray<SelectedEntry> _selected;

	static core::String variantKey(const palette::OFDVariant &v);
	int findSelectedIndex(const core::String &key) const;
	void startFetchBrands(bool force);
	void startFetchMaterials(const core::String &brandSlug, bool force);
	void startFetchVariants(const core::String &brandSlug, const core::String &materialSlug, bool force);
	palette::Palette buildPalette() const;
	bool multipleBrandsSelected() const;

public:
	OpenFilamentDialog(ui::IMGUIApp *app, const SceneManagerPtr &sceneMgr);
	void open();
	void update(scenegraph::SceneGraphNode &node);
};

} // namespace voxedit
