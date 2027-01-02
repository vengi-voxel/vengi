/**
 * @file
 */

#include "PalConvert.h"
#include "color/ColorUtil.h"
#include "core/StringUtil.h"
#include "core/TimeProvider.h"
#include "core/Var.h"
#include "core/concurrent/Concurrency.h"
#include "engine-git.h"
#include "io/Archive.h"
#include "io/FileStream.h"
#include "io/Filesystem.h"
#include "io/FilesystemArchive.h"
#include "io/StdoutWriteStream.h"
#include "io/Stream.h"
#include "json/JSON.h"
#include "palette/FormatConfig.h"
#include "palette/Material.h"
#include "palette/OpenFilamentDB.h"
#include "palette/Palette.h"
#include "palette/PaletteFormatDescription.h"
#include "palette/PaletteUtil.h"
#include "palette/private/PaletteFormat.h"

PalConvert::PalConvert(const io::FilesystemPtr &filesystem, const core::TimeProviderPtr &timeProvider)
	: Super(filesystem, timeProvider, core::cpus()) {
	init(ORGANISATION, "palconvert");
	_wantCrashLogs = true;
}

void PalConvert::printUsageHeader() const {
	Super::printUsageHeader();
	Log::info("Git commit " GIT_COMMIT " - " GIT_COMMIT_DATE);
}

void PalConvert::usage() const {
	Super::usage();
	Log::info("Supported palette formats:");
	int maxNameLen = 0;
	int maxExtLen = 0;
	for (const io::FormatDescription *desc = palette::palettes(); desc->valid(); ++desc) {
		maxNameLen = core_max(maxNameLen, (int)desc->name.size());
		for (const core::String &ext : desc->exts) {
			maxExtLen = core_max(maxExtLen, (int)ext.size());
		}
	}
	for (const io::FormatDescription *desc = palette::palettes(); desc->valid(); ++desc) {
		const char *save = desc->flags & FORMAT_FLAG_SAVE ? "yes" : "no";
		for (const core::String &ext : desc->exts) {
			Log::info(" * %-*s (*.%-*s) (save: %s)", maxNameLen, desc->name.c_str(), maxExtLen, ext.c_str(), save);
		}
	}
	Log::info("Built-in palettes:");
	for (int i = 0; i < lengthof(palette::Palette::builtIn); ++i) {
		Log::info(" * %s", palette::Palette::builtIn[i]);
	}
	Log::info("Online sources for --input:");
	Log::info(" * lospec:<id>");
	Log::info(" * ofd:<vendor>[:<material>[:<color1,color2,...>]] (openfilamentdatabase.org)");

	usageFooter();
}

app::AppState PalConvert::onConstruct() {
	const app::AppState state = Super::onConstruct();
	registerArg("--input")
		.setShort("-i")
		.setDescription("Allow to specify input files, built-in:*, lospec:*, or ofd:<vendor>[:<material>[:<colors>]]")
		.addFlag(ARGUMENT_FLAG_FILE);
	registerArg("--type").setShort("-t").setDescription("Specify the output type (ansi, json, hex)");
	registerArg("--force").setShort("-f").setDescription("Overwrite existing files").addFlag(ARGUMENT_FLAG_BOOL);
	registerArg("--output")
		.setShort("-o")
		.setDescription("Allow to specify the output file")
		.addFlag(ARGUMENT_FLAG_FILE);
	registerArg("--quantize").setShort("-q").setDescription("Quantize the input palette to 256 colors").addFlag(ARGUMENT_FLAG_BOOL);
	registerArg("--optimize").setDescription("Optimize the palette by removing duplicated or full transparent colors").addFlag(ARGUMENT_FLAG_BOOL);
	registerArg("--ofd-brands").setDescription("List available vendors from Open Filament Database").addFlag(ARGUMENT_FLAG_BOOL);
	registerArg("--ofd-materials").setDescription("List available materials for an Open Filament Database vendor slug");
	registerArg("--ofd-colors").setDescription("List available filament colors for <vendor> or <vendor>:<material>");

	palette::FormatConfig::init();

	return state;
}

bool PalConvert::listOFDBrands() {
	const io::ArchivePtr archive = io::openFilesystemArchive(_filesystem, "", false);
	core::DynamicArray<palette::OFDBrand> brands;
	if (!palette::fetchOFDBrands(archive, brands)) {
		Log::error("Failed to fetch brands from Open Filament Database");
		return false;
	}
	if (getArgVal("--type", "ansi") == "json") {
		json::Json root = json::Json::object();
		json::Json arr = json::Json::array();
		for (const palette::OFDBrand &b : brands) {
			json::Json item = json::Json::object();
			item.set("slug", b.slug);
			item.set("name", b.name);
			item.set("origin", b.origin);
			item.set("material_count", b.materialCount);
			arr.push(item);
		}
		root.set("brands", arr);
		io::StdoutWriteStream out;
		out.writeString(root.dump(2) + "\n", false);
		return true;
	}
	Log::printf("Open Filament Database vendors (%i):\n", (int)brands.size());
	for (const palette::OFDBrand &b : brands) {
		Log::printf("  %-24s %-28s [%s] (%i materials)\n", b.slug.c_str(), b.name.c_str(), b.origin.c_str(),
					b.materialCount);
	}
	return true;
}

bool PalConvert::listOFDMaterials(const core::String &brand) {
	const io::ArchivePtr archive = io::openFilesystemArchive(_filesystem, "", false);
	core::String brandSlug;
	if (!palette::resolveOFDBrandSlug(archive, brand, brandSlug)) {
		Log::error("Unknown Open Filament Database vendor '%s'", brand.c_str());
		return false;
	}
	core::DynamicArray<palette::OFDMaterial> materials;
	core::String brandName;
	if (!palette::fetchOFDMaterials(archive, brandSlug, materials, &brandName)) {
		Log::error("Failed to fetch materials for vendor '%s'", brandSlug.c_str());
		return false;
	}
	if (getArgVal("--type", "ansi") == "json") {
		json::Json root = json::Json::object();
		root.set("brand", brandSlug);
		root.set("name", brandName);
		json::Json arr = json::Json::array();
		for (const palette::OFDMaterial &m : materials) {
			json::Json item = json::Json::object();
			item.set("slug", m.slug);
			item.set("material", m.material);
			item.set("filament_count", m.filamentCount);
			arr.push(item);
		}
		root.set("materials", arr);
		io::StdoutWriteStream out;
		out.writeString(root.dump(2) + "\n", false);
		return true;
	}
	Log::printf("Materials for %s (%s):\n", brandName.empty() ? brandSlug.c_str() : brandName.c_str(),
				brandSlug.c_str());
	for (const palette::OFDMaterial &m : materials) {
		Log::printf("  %-14s (%i filaments)\n", m.slug.c_str(), m.filamentCount);
	}
	return true;
}

bool PalConvert::listOFDColors(const core::String &spec) {
	core::String trimmed = spec.trim();
	core::String brandPart = trimmed;
	core::String matPart;
	const size_t colon = trimmed.find(":");
	if (colon != core::String::npos) {
		brandPart = trimmed.substr(0, colon).trim();
		matPart = trimmed.substr(colon + 1).trim();
	}
	if (brandPart.empty()) {
		Log::error("Expected <vendor> or <vendor>:<material> for --ofd-colors");
		return false;
	}
	const io::ArchivePtr archive = io::openFilesystemArchive(_filesystem, "", false);
	core::String brandSlug;
	if (!palette::resolveOFDBrandSlug(archive, brandPart, brandSlug)) {
		Log::error("Unknown Open Filament Database vendor '%s'", brandPart.c_str());
		return false;
	}
	core::DynamicArray<palette::OFDVariant> variants;
	if (!palette::fetchOFDVariants(archive, brandSlug, matPart, variants)) {
		Log::error("Failed to fetch filament colors for '%s'", spec.c_str());
		return false;
	}
	if (getArgVal("--type", "ansi") == "json") {
		json::Json root = json::Json::object();
		root.set("brand", brandSlug);
		if (!matPart.empty()) {
			root.set("material", matPart);
		}
		json::Json arr = json::Json::array();
		for (const palette::OFDVariant &v : variants) {
			json::Json item = json::Json::object();
			item.set("material", v.material);
			item.set("filament", v.filamentName);
			item.set("filament_slug", v.filamentSlug);
			item.set("slug", v.slug);
			item.set("name", v.name);
			item.set("color_hex", v.colorHex);
			arr.push(item);
		}
		root.set("colors", arr);
		io::StdoutWriteStream out;
		out.writeString(root.dump(2) + "\n", false);
		return true;
	}
	Log::printf("Colors for %s%s%s (%i entries):\n", brandSlug.c_str(), matPart.empty() ? "" : ":",
				matPart.empty() ? "" : matPart.c_str(), (int)variants.size());
	for (const palette::OFDVariant &v : variants) {
		const core::String swatch = color::print(v.color, true);
		const core::String qualifiedSlug = v.filamentSlug + "/" + v.slug;
		Log::printf("  %s  %-28s  %-18s  %s (%s)\n", swatch.c_str(), qualifiedSlug.c_str(), v.slug.c_str(),
					v.name.c_str(), v.filamentName.c_str());
	}
	return true;
}

bool PalConvert::handleInputFile(const core::String &infile, const core::String &outfile) {
	Log::info("-- current input file: %s", infile.c_str());
	palette::ColorPalette palette;
	if (palette::Palette::isOpenFilamentDB(infile)) {
		if (!palette::loadOFDPalette(io::openFilesystemArchive(_filesystem, "", false), infile, palette)) {
			Log::error("Failed to load palette from '%s'", infile.c_str());
			return false;
		}
		if (hasArg("--quantize") && palette.size() > palette::PaletteMaxColors) {
			palette = palette::toColorPalette(palette::toPalette(palette));
			Log::info("Quantized palette to %i colors", palette.colorCount());
		}
	} else if (palette::Palette::isBuiltIn(infile) || palette::Palette::isLospec(infile)) {
		palette::Palette pal;
		if (!pal.load(infile.c_str())) {
			Log::error("Failed to load palette from '%s'", infile.c_str());
			return false;
		}
		palette = palette::toColorPalette(pal);
	} else {
		const io::FilePtr &file = _filesystem->open(infile);
		io::FileStream stream(file);
		if (!stream.valid()) {
			Log::error("Failed to open input file '%s'", infile.c_str());
			return false;
		}
		if (hasArg("--quantize")) {
			palette::Palette pal;
			if (!palette::loadPalette(infile, stream, pal)) {
				Log::error("Failed to load palette from '%s'", infile.c_str());
				return false;
			}
			palette = palette::toColorPalette(pal);
			Log::info("Quantized palette to %i colors", palette.colorCount());
		} else if (!palette::loadPalette(infile, stream, palette)) {
			Log::error("Failed to load palette from '%s'", infile.c_str());
			return false;
		}
	}

	Log::info("Palette with %i colors loaded from '%s' with name '%s'\n", (int)palette.size(), infile.c_str(),
			  palette.name().c_str());

	if (hasArg("--optimize")) {
		palette.optimize();
		Log::info("Optimized palette to %i colors", palette.colorCount());
	}

	if (outfile.empty()) {
		const core::String type = getArgVal("--type", "ansi");
		if (type == "json") {
			palette::printJson(palette);
		} else if (type == "hex") {
			palette::printHexPalette(palette);
		} else {
			const core::String &paletteName = palette.name();
			if (!paletteName.empty()) {
				Log::printf("Palette name: %s\n", paletteName.c_str());
			}
			const core::String palStr = palette::toString(palette);
			Log::printf("%s", palStr.c_str());
			Log::printf("\n");

			for (int i = 0; i < palette.colorCount(); ++i) {
				const core::String &name = palette.colorName(i);
				if (name.empty()) {
					continue;
				}
				Log::printf("%03i: %s\n", i, name.c_str());
			}
		}
	} else {
		const io::FilePtr &file = _filesystem->open(outfile, io::FileMode::SysWrite);
		io::FileStream stream(file);
		if (!palette::savePalette(palette, outfile, stream)) {
			Log::error("Failed to save palette to '%s'", outfile.c_str());
			return false;
		}
		Log::info("Palette saved to '%s'", outfile.c_str());
	}

	return true;
}

app::AppState PalConvert::onInit() {
	const app::AppState state = Super::onInit();
	if (state != app::AppState::Running) {
		return state;
	}

	if (_argc < 2) {
		_logLevelVar->setVal((int)Log::Level::Info);
		Log::init();
		usage();
		return app::AppState::InitFailure;
	}

	if (hasArg("--ofd-brands")) {
		return listOFDBrands() ? state : app::AppState::InitFailure;
	}
	if (hasArg("--ofd-materials")) {
		return listOFDMaterials(getArgVal("--ofd-materials")) ? state : app::AppState::InitFailure;
	}
	if (hasArg("--ofd-colors")) {
		return listOFDColors(getArgVal("--ofd-colors")) ? state : app::AppState::InitFailure;
	}

	if (!hasArg("--input")) {
		Log::error("No input file given");
		return app::AppState::InitFailure;
	}

	core::String infile = getArgVal("--input");
	if (!palette::Palette::isBuiltIn(infile) && !palette::Palette::isLospec(infile) &&
		!palette::Palette::isOpenFilamentDB(infile)) {
		io::normalizePath(infile);
	}

	core::String outfile;
	if (hasArg("--output")) {
		outfile = getArgVal("--output");
		io::normalizePath(outfile);
	}

	Log::info("* input file:        - %s", infile.c_str());
	if (!outfile.empty()) {
		Log::info("* output file:       - %s", outfile.c_str());
	}

	if (core::getVar(cfg::MetricFlavor)->strVal().empty()) {
		Log::info(
			"Please enable anonymous usage statistics. You can do this by setting the metric_flavor cvar to 'json'");
		Log::info("Example: '%s -set metric_flavor json --input xxx --output yyy'", fullAppname().c_str());
	}

	if (!outfile.empty()) {
		if (!hasArg("--force")) {
			const bool outfileExists = filesystem()->open(outfile)->exists();
			if (outfileExists) {
				Log::error("Given output file '%s' already exists", outfile.c_str());
				return app::AppState::InitFailure;
			}
		}
	}

	if (!handleInputFile(infile, outfile)) {
		return app::AppState::InitFailure;
	}

	return state;
}

#include "core/sdl/SDLConsoleMain.h"

int main(int argc, char *argv[]) {
	const io::FilesystemPtr &filesystem = core::make_shared<io::Filesystem>();
	const core::TimeProviderPtr &timeProvider = core::make_shared<core::TimeProvider>();
	PalConvert app(filesystem, timeProvider);
	return app.runToCompletion(argc, argv);
}
