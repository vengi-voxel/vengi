/**
 * @file
 */

#pragma once

#include "color/RGBA.h"
#include "core/String.h"
#include "core/collection/DynamicArray.h"
#include "io/Archive.h"
#include "palette/ColorPalette.h"

namespace palette {

struct OFDBrand {
	core::String name;
	core::String slug;
	core::String origin;
	core::String path;
	int materialCount = 0;
};

struct OFDMaterial {
	core::String material;
	core::String slug;
	core::String path;
	int filamentCount = 0;
};

struct OFDFilament {
	core::String name;
	core::String slug;
	core::String path;
	int variantCount = -1;
};

struct OFDVariant {
	core::String brandName;
	core::String brandSlug;
	core::String material;
	core::String filamentName;
	core::String filamentSlug;
	core::String name;
	core::String slug;
	core::String colorHex;
	color::RGBA color{0, 0, 0, 255};
};

struct OFDQuery {
	core::String brand;
	core::String material;
	core::DynamicArray<core::String> colors;
};

/**
 * @brief Returns true if the input string uses the Open Filament Database URI scheme (@c ofd:).
 */
bool isOpenFilamentDB(const core::String &uri);

/**
 * @brief Parses @c ofd:<brand>[:<material>[:<color1,color2,...>]] into an @c OFDQuery.
 */
bool parseOFDQuery(const core::String &uri, OFDQuery &query);

bool parseOFDBrandsJson(const core::String &jsonStr, core::DynamicArray<OFDBrand> &brands);
bool parseOFDMaterialsJson(const core::String &jsonStr, core::DynamicArray<OFDMaterial> &materials,
						   core::String *brandNameOut = nullptr);
bool parseOFDFilamentsJson(const core::String &jsonStr, core::DynamicArray<OFDFilament> &filaments);
bool parseOFDVariantsJson(const core::String &jsonStr, const core::String &brandName, const core::String &brandSlug,
						  const core::String &material, const core::String &filamentName,
						  const core::String &filamentSlug, core::DynamicArray<OFDVariant> &variants);

bool matchOFDColorFilter(const OFDVariant &variant, const core::String &filter);
core::String formatOFDColorName(const OFDVariant &variant, bool includeBrand = false);
bool buildPaletteFromOFDVariants(const core::DynamicArray<OFDVariant> &variants, const core::String &paletteName,
								 ColorPalette &palette, bool includeBrandInColorName = false);

bool fetchOFDBrands(const io::ArchivePtr &archive, core::DynamicArray<OFDBrand> &brands, bool force = false);
bool fetchOFDBrands(core::DynamicArray<OFDBrand> &brands, bool force = false);

bool resolveOFDBrandSlug(const io::ArchivePtr &archive, const core::String &brandInput, core::String &resolvedSlug,
						 bool force = false);

bool fetchOFDMaterials(const io::ArchivePtr &archive, const core::String &brandSlug,
					   core::DynamicArray<OFDMaterial> &materials, core::String *brandNameOut = nullptr,
					   bool force = false);
bool fetchOFDMaterials(const core::String &brandSlug, core::DynamicArray<OFDMaterial> &materials,
					   core::String *brandNameOut = nullptr, bool force = false);

bool fetchOFDVariants(const io::ArchivePtr &archive, const core::String &brandSlug, const core::String &materialFilter,
					  core::DynamicArray<OFDVariant> &variants, bool force = false);
bool fetchOFDVariants(const core::String &brandSlug, const core::String &materialFilter,
					  core::DynamicArray<OFDVariant> &variants, bool force = false);

bool loadOFDPalette(const io::ArchivePtr &archive, const core::String &uri, ColorPalette &palette, bool force = false);
bool loadOFDPalette(const core::String &uri, ColorPalette &palette, bool force = false);

} // namespace palette
