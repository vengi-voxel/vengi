/**
 * @file
 */

#include "OpenFilamentDB.h"
#include "app/App.h"
#include "color/ColorUtil.h"
#include "core/Log.h"
#include "core/StringUtil.h"
#include "http/HttpCacheStream.h"
#include "io/Filesystem.h"
#include "io/FilesystemArchive.h"
#include "json/JSON.h"

namespace palette {

namespace {

constexpr const char *OFDBaseUrl = "https://api.openfilamentdatabase.org/api/v1";
constexpr const char *OFDPrefix = "ofd:";

core::String encodeUrlSpaces(const core::String &path) {
	core::String out;
	out.reserve(path.size());
	for (size_t i = 0; i < path.size(); ++i) {
		if (path[i] == ' ') {
			out += "%20";
		} else {
			out += path[i];
		}
	}
	return out;
}

core::String fetchOFDJson(const io::ArchivePtr &archive, const core::String &relPath, bool force) {
	if (!archive) {
		return core::String::Empty;
	}
	const core::String cacheFile = "ofd/" + relPath;
	const core::String url = core::String(OFDBaseUrl) + "/" + encodeUrlSpaces(relPath);
	return http::HttpCacheStream::string(archive, cacheFile, url, force);
}

core::String dirOfPath(const core::String &path) {
	const size_t pos = path.rfind('/');
	if (pos == core::String::npos) {
		return core::String::Empty;
	}
	return path.substr(0, pos);
}

core::String joinPath(const core::String &dir, const core::String &rel) {
	if (dir.empty()) {
		return rel;
	}
	if (!rel.empty() && rel[0] == '/') {
		return dir + rel;
	}
	return dir + "/" + rel;
}

} // namespace

bool isOpenFilamentDB(const core::String &uri) {
	return core::string::startsWith(uri.c_str(), OFDPrefix);
}

bool parseOFDQuery(const core::String &uri, OFDQuery &query) {
	query = OFDQuery{};
	if (!isOpenFilamentDB(uri)) {
		return false;
	}
	const core::String body = uri.substr(4).trim();
	if (body.empty()) {
		return false;
	}

	const size_t firstColon = body.find(":");
	if (firstColon == core::String::npos) {
		query.brand = body;
		return !query.brand.empty();
	}

	query.brand = body.substr(0, firstColon).trim();
	if (query.brand.empty()) {
		return false;
	}

	const core::String rest = body.substr(firstColon + 1);
	const size_t secondColon = rest.find(":");
	if (secondColon == core::String::npos) {
		query.material = rest.trim();
		return true;
	}

	query.material = rest.substr(0, secondColon).trim();
	const core::String colorsPart = rest.substr(secondColon + 1);
	core::DynamicArray<core::String> tokens;
	core::string::splitString(colorsPart, tokens, ",");
	for (const core::String &tok : tokens) {
		const core::String trimmed = tok.trim();
		if (!trimmed.empty()) {
			query.colors.push_back(trimmed);
		}
	}
	return true;
}

bool parseOFDBrandsJson(const core::String &jsonStr, core::DynamicArray<OFDBrand> &brands) {
	brands.clear();
	if (jsonStr.empty()) {
		return false;
	}
	const json::Json doc = json::Json::parse(jsonStr);
	if (!doc.isValid() || !doc.contains("brands")) {
		return false;
	}
	const json::Json arr = doc.get("brands");
	if (!arr.isArray()) {
		return false;
	}
	for (auto it = arr.begin(); it != arr.end(); ++it) {
		const json::Json item = *it;
		OFDBrand b;
		b.name = item.strVal("name", "");
		b.slug = item.strVal("slug", "");
		b.origin = item.strVal("origin", "");
		b.path = item.strVal("path", "");
		b.materialCount = item.intVal("material_count", 0);
		if (!b.slug.empty() && !b.path.empty()) {
			brands.push_back(core::move(b));
		}
	}
	return true;
}

bool parseOFDMaterialsJson(const core::String &jsonStr, core::DynamicArray<OFDMaterial> &materials,
						   core::String *brandNameOut) {
	materials.clear();
	if (jsonStr.empty()) {
		return false;
	}
	const json::Json doc = json::Json::parse(jsonStr);
	if (!doc.isValid() || !doc.contains("materials")) {
		return false;
	}
	if (brandNameOut != nullptr) {
		*brandNameOut = doc.strVal("name", "");
	}
	const json::Json arr = doc.get("materials");
	if (!arr.isArray()) {
		return false;
	}
	for (auto it = arr.begin(); it != arr.end(); ++it) {
		const json::Json item = *it;
		OFDMaterial m;
		m.material = item.strVal("material", "");
		m.slug = item.strVal("slug", "");
		m.path = item.strVal("path", "");
		m.filamentCount = item.intVal("filament_count", 0);
		if (m.slug.empty()) {
			m.slug = m.material;
		}
		if (!m.path.empty()) {
			materials.push_back(core::move(m));
		}
	}
	return true;
}

bool parseOFDFilamentsJson(const core::String &jsonStr, core::DynamicArray<OFDFilament> &filaments) {
	filaments.clear();
	if (jsonStr.empty()) {
		return false;
	}
	const json::Json doc = json::Json::parse(jsonStr);
	if (!doc.isValid() || !doc.contains("filaments")) {
		return false;
	}
	const json::Json arr = doc.get("filaments");
	if (!arr.isArray()) {
		return false;
	}
	for (auto it = arr.begin(); it != arr.end(); ++it) {
		const json::Json item = *it;
		OFDFilament f;
		f.name = item.strVal("name", "");
		f.slug = item.strVal("slug", "");
		f.path = item.strVal("path", "");
		f.variantCount = item.intVal("variant_count", -1);
		if (!f.slug.empty() && !f.path.empty()) {
			filaments.push_back(core::move(f));
		}
	}
	return true;
}

bool parseOFDVariantsJson(const core::String &jsonStr, const core::String &brandName, const core::String &brandSlug,
						  const core::String &material, const core::String &filamentName,
						  const core::String &filamentSlug, core::DynamicArray<OFDVariant> &variants) {
	if (jsonStr.empty()) {
		return false;
	}
	const json::Json doc = json::Json::parse(jsonStr);
	if (!doc.isValid() || !doc.contains("variants")) {
		return false;
	}
	const json::Json arr = doc.get("variants");
	if (!arr.isArray()) {
		return false;
	}
	const core::String resolvedFilName = filamentName.empty() ? doc.strVal("name", "") : filamentName;
	const core::String resolvedFilSlug = filamentSlug.empty() ? doc.strVal("slug", "") : filamentSlug;
	const core::String resolvedMat = material.empty() ? doc.strVal("material", "") : material;

	for (auto it = arr.begin(); it != arr.end(); ++it) {
		const json::Json item = *it;
		core::String hex = item.strVal("color_hex", "").trim();
		color::RGBA rgba(0, 0, 0, 255);
		bool parsed = false;
		if (!hex.empty()) {
			parsed = color::parseColor(hex, rgba);
		}
		if (!parsed && item.contains("color_hexes")) {
			const json::Json hexes = item.get("color_hexes");
			if (hexes.isArray()) {
				for (auto hit = hexes.begin(); hit != hexes.end(); ++hit) {
					const core::String cand = (*hit).str().trim();
					if (!cand.empty() && color::parseColor(cand, rgba)) {
						hex = cand;
						parsed = true;
						break;
					}
				}
			}
		}
		if (!parsed) {
			continue;
		}
		if (hex.size() == 7 && hex[0] == '#') {
			rgba.a = 255;
		}
		OFDVariant v;
		v.brandName = brandName;
		v.brandSlug = brandSlug;
		v.material = resolvedMat;
		v.filamentName = resolvedFilName;
		v.filamentSlug = resolvedFilSlug;
		v.name = item.strVal("name", "");
		v.slug = item.strVal("slug", "");
		v.colorHex = hex;
		v.color = rgba;
		variants.push_back(core::move(v));
	}
	return true;
}

bool matchOFDColorFilter(const OFDVariant &variant, const core::String &filter) {
	const core::String trimmed = filter.trim();
	if (trimmed.empty()) {
		return false;
	}
	if (core::string::iequals(variant.slug, trimmed) || core::string::iequals(variant.name, trimmed)) {
		return true;
	}
	if (!variant.filamentSlug.empty() && !variant.slug.empty()) {
		const core::String qualified = variant.filamentSlug + "/" + variant.slug;
		if (core::string::iequals(qualified, trimmed)) {
			return true;
		}
	}
	return false;
}

core::String formatOFDColorName(const OFDVariant &variant, bool includeBrand) {
	core::String prefix;
	if (includeBrand) {
		const core::String &b = variant.brandName.empty() ? variant.brandSlug : variant.brandName;
		if (!b.empty()) {
			prefix = b + " ";
		}
	}
	core::String fil = variant.filamentName.empty() ? variant.filamentSlug : variant.filamentName;
	if (!variant.material.empty() && (fil.empty() || !core::string::icontains(fil, variant.material))) {
		fil = fil.empty() ? variant.material : (variant.material + " " + fil);
	}
	if (!fil.empty() && !variant.name.empty()) {
		return prefix + fil + " - " + variant.name;
	}
	if (!variant.name.empty()) {
		return prefix + variant.name;
	}
	return prefix + variant.slug;
}

bool buildPaletteFromOFDVariants(const core::DynamicArray<OFDVariant> &variants, const core::String &paletteName,
								 ColorPalette &palette, bool includeBrandInColorName) {
	if (variants.empty()) {
		return false;
	}
	palette.setSize(0);
	palette.setName(paletteName);
	palette.setFilename("");
	for (const OFDVariant &v : variants) {
		palette.add(v.color, formatOFDColorName(v, includeBrandInColorName));
	}
	palette.markDirty();
	return palette.size() > 0;
}

bool fetchOFDBrands(const io::ArchivePtr &archive, core::DynamicArray<OFDBrand> &brands, bool force) {
	const core::String jsonStr = fetchOFDJson(archive, "brands/index.json", force);
	if (jsonStr.empty()) {
		Log::warn("Failed to fetch Open Filament Database brands index");
		return false;
	}
	return parseOFDBrandsJson(jsonStr, brands);
}

bool fetchOFDBrands(core::DynamicArray<OFDBrand> &brands, bool force) {
	return fetchOFDBrands(io::openFilesystemArchive(io::filesystem(), "", false), brands, force);
}

bool fetchOFDMaterials(const io::ArchivePtr &archive, const core::String &brandSlug,
					   core::DynamicArray<OFDMaterial> &materials, core::String *brandNameOut, bool force) {
	if (brandSlug.empty()) {
		return false;
	}
	const core::String jsonStr = fetchOFDJson(archive, "brands/" + brandSlug + "/index.json", force);
	if (jsonStr.empty()) {
		return false;
	}
	return parseOFDMaterialsJson(jsonStr, materials, brandNameOut);
}

bool fetchOFDMaterials(const core::String &brandSlug, core::DynamicArray<OFDMaterial> &materials,
					   core::String *brandNameOut, bool force) {
	return fetchOFDMaterials(io::openFilesystemArchive(io::filesystem(), "", false), brandSlug, materials, brandNameOut,
							 force);
}

bool resolveOFDBrandSlug(const io::ArchivePtr &archive, const core::String &brandInput, core::String &resolvedSlug,
						 bool force) {
	const core::String trimmed = brandInput.trim();
	if (trimmed.empty()) {
		return false;
	}
	const core::String lower = trimmed.toLower();
	if (!lower.contains(" ")) {
		core::DynamicArray<OFDMaterial> probeMaterials;
		if (fetchOFDMaterials(archive, lower, probeMaterials, nullptr, force)) {
			resolvedSlug = lower;
			return true;
		}
		if (trimmed != lower && fetchOFDMaterials(archive, trimmed, probeMaterials, nullptr, force)) {
			resolvedSlug = trimmed;
			return true;
		}
	}

	core::DynamicArray<OFDBrand> brands;
	if (!fetchOFDBrands(archive, brands, force)) {
		return false;
	}
	for (const OFDBrand &b : brands) {
		if (core::string::iequals(b.slug, trimmed) || core::string::iequals(b.name, trimmed)) {
			resolvedSlug = b.slug;
			return true;
		}
	}
	return false;
}

bool fetchOFDVariants(const io::ArchivePtr &archive, const core::String &brandSlug, const core::String &materialFilter,
					  core::DynamicArray<OFDVariant> &variants, bool force) {
	variants.clear();
	core::DynamicArray<OFDMaterial> materials;
	core::String brandName;
	if (!fetchOFDMaterials(archive, brandSlug, materials, &brandName, force)) {
		Log::warn("Failed to fetch materials for Open Filament Database brand '%s'", brandSlug.c_str());
		return false;
	}
	if (brandName.empty()) {
		brandName = brandSlug;
	}

	const core::String trimmedMat = materialFilter.trim();
	bool matchedMaterial = false;
	for (const OFDMaterial &m : materials) {
		if (!trimmedMat.empty() && !core::string::iequals(m.slug, trimmedMat) &&
			!core::string::iequals(m.material, trimmedMat)) {
			continue;
		}
		matchedMaterial = true;
		const core::String matRelPath = "brands/" + brandSlug + "/" + m.path;
		const core::String matDir = dirOfPath(matRelPath);
		const core::String matJson = fetchOFDJson(archive, matRelPath, force);
		if (matJson.empty()) {
			Log::warn("Failed to fetch filaments for %s/%s", brandSlug.c_str(), m.slug.c_str());
			continue;
		}
		core::DynamicArray<OFDFilament> filaments;
		if (!parseOFDFilamentsJson(matJson, filaments)) {
			continue;
		}
		for (const OFDFilament &f : filaments) {
			if (f.variantCount == 0) {
				continue;
			}
			const core::String filRelPath = joinPath(matDir, f.path);
			const core::String filJson = fetchOFDJson(archive, filRelPath, force);
			if (filJson.empty()) {
				continue;
			}
			parseOFDVariantsJson(filJson, brandName, brandSlug, m.material.empty() ? m.slug : m.material, f.name, f.slug,
								 variants);
		}
	}
	if (!trimmedMat.empty() && !matchedMaterial) {
		Log::warn("Material '%s' not found for Open Filament Database brand '%s'", trimmedMat.c_str(),
				  brandSlug.c_str());
		return false;
	}
	return true;
}

bool fetchOFDVariants(const core::String &brandSlug, const core::String &materialFilter,
					  core::DynamicArray<OFDVariant> &variants, bool force) {
	return fetchOFDVariants(io::openFilesystemArchive(io::filesystem(), "", false), brandSlug, materialFilter, variants,
							force);
}

bool loadOFDPalette(const io::ArchivePtr &archive, const core::String &uri, ColorPalette &palette, bool force) {
	OFDQuery query;
	if (!parseOFDQuery(uri, query)) {
		Log::warn("Invalid Open Filament Database URI '%s'", uri.c_str());
		return false;
	}
	core::String brandSlug;
	if (!resolveOFDBrandSlug(archive, query.brand, brandSlug, force)) {
		Log::warn("Unknown Open Filament Database brand '%s'", query.brand.c_str());
		return false;
	}
	core::DynamicArray<OFDVariant> allVariants;
	if (!fetchOFDVariants(archive, brandSlug, query.material, allVariants, force) || allVariants.empty()) {
		Log::warn("No filament variants found for '%s'", uri.c_str());
		return false;
	}

	core::String palName = brandSlug;
	if (!query.material.empty()) {
		palName += ":" + query.material;
	}

	if (query.colors.empty()) {
		return buildPaletteFromOFDVariants(allVariants, palName, palette, false);
	}

	core::DynamicArray<OFDVariant> picked;
	picked.reserve(query.colors.size());
	for (const core::String &colorToken : query.colors) {
		const bool hasFilamentQualifier = colorToken.contains("/");
		const OFDVariant *bestMatch = nullptr;
		for (const OFDVariant &v : allVariants) {
			if (!matchOFDColorFilter(v, colorToken)) {
				continue;
			}
			if (hasFilamentQualifier || core::string::iequals(v.filamentSlug, "basic")) {
				bestMatch = &v;
				break;
			}
			if (bestMatch == nullptr) {
				bestMatch = &v;
			}
		}
		if (bestMatch == nullptr) {
			Log::warn("Filament color '%s' not found for '%s:%s'", colorToken.c_str(), brandSlug.c_str(),
					  query.material.c_str());
		} else {
			picked.push_back(*bestMatch);
		}
	}
	if (picked.empty()) {
		Log::warn("None of the requested colors matched for '%s'", uri.c_str());
		return false;
	}
	return buildPaletteFromOFDVariants(picked, palName, palette, false);
}

bool loadOFDPalette(const core::String &uri, ColorPalette &palette, bool force) {
	return loadOFDPalette(io::openFilesystemArchive(io::filesystem(), "", false), uri, palette, force);
}

} // namespace palette
