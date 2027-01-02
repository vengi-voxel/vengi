/**
 * @file
 */

#include "VoxConvert.h"
#include "app/I18N.h"
#include "app/system/System.h"
#include "core/ConfigVar.h"
#include "core/Log.h"
#include "core/ProgressBar.h"
#include "core/ScopedPtr.h"
#include "core/String.h"
#include "core/StringUtil.h"
#include "core/TimeProvider.h"
#include "core/Tokenizer.h"
#include "core/Var.h"
#include "core/collection/DynamicArray.h"
#include "core/collection/Set.h"
#include "core/collection/StringSet.h"
#include "core/concurrent/Concurrency.h"
#include "engine-git.h"
#include "image/Image.h"
#include "io/Archive.h"
#include "io/FileStream.h"
#include "io/Filesystem.h"
#include "io/FilesystemArchive.h"
#include "io/FormatDescription.h"
#include "io/StdoutWriteStream.h"
#include "io/ZipArchive.h"
#include "palette/NormalPalette.h"
#include "palette/Palette.h"
#include "palette/PaletteFormatDescription.h"
#include "scenegraph/JsonExporter.h"
#include "scenegraph/SceneGraph.h"
#include "scenegraph/SceneGraphNode.h"
#include "scenegraph/SceneGraphUtil.h"
#include "voxel/Face.h"
#include "voxel/MaterialColor.h"
#include "voxel/RawVolume.h"
#include "voxel/Region.h"
#include "voxel/Voxel.h"
#include "voxelformat/Format.h"
#include "voxelformat/FormatConfig.h"
#include "voxelformat/FormatThumbnail.h"
#include "voxelformat/VolumeFormat.h"
#include "gis/OSMDataLoader.h"
#include "voxelformat/private/mesh/gis/OSMFormat.h"
#include "voxelgenerator/LUAApi.h"
#include "voxelutil/Hollow.h"
#include "scenegraph/SceneGraphImage.h"
#include "voxelutil/ImageUtils.h"
#include "voxelutil/VolumeCropper.h"
#include "voxelutil/VolumeRescaler.h"
#include "voxelutil/VolumeResizer.h"
#include "voxelutil/VolumeRotator.h"
#include "voxelutil/VolumeSplitter.h"
#include "math/Mat4f.h"
#include "math/Vec4f.h"
#include "math/Vec3i.h"
#include "math/Vec3f.h"
#include "math/Mat4Ops.h"
#include "math/Scalar.h"


namespace {

/**
 * Warn when @p ext is claimed by more than one save format and the user did not pick one.
 * @return The first matching description (what saveFormat picks by default), or nullptr.
 */
const io::FormatDescription *warnAmbiguousOutputExtension(const core::String &ext) {
	const io::FormatDescription *first = nullptr;
	core::String names;
	int count = 0;
	for (const io::FormatDescription *desc = voxelformat::voxelSave(); desc->valid(); ++desc) {
		if (!desc->matchesExtension(ext)) {
			continue;
		}
		if (first == nullptr) {
			first = desc;
		}
		if (!names.empty()) {
			names += ", ";
		}
		names += "'";
		names += desc->name;
		names += "'";
		++count;
	}
	if (count > 1 && first != nullptr) {
		Log::warn("Output extension '.%s' matches multiple formats: %s", ext.c_str(), names.c_str());
		Log::warn("Using '%s'. Pass --output-format <name> to choose (substring or fuzzy match is ok)",
				  first->name.c_str());
	}
	return first;
}

} // namespace

VoxConvert::VoxConvert(const io::FilesystemPtr &filesystem, const core::TimeProviderPtr &timeProvider)
	: Super(filesystem, timeProvider, core::cpus()) {
	init(ORGANISATION, "voxconvert");
	_wantCrashLogs = true;
}

app::AppState VoxConvert::onConstruct() {
	const app::AppState state = Super::onConstruct();
	registerArg("--crop").setDescription("Reduce the models to their real voxel sizes").addFlag(ARGUMENT_FLAG_BOOL);
	registerArg("--json")
		.setDescription("Print the scene graph of the input file as json. Comma separated values to control the detail "
						"level: default, all, palette, meshdetails, nodedetails, children, palettematerials, animations")
		.setDefaultValue("default");
	registerArg("--image").setDescription("Print the scene graph of the input file as image to the console").addFlag(ARGUMENT_FLAG_BOOL);
	registerArg("--isometric").setDescription("Create an isometric thumbnail of the input file when --image is used").addFlag(ARGUMENT_FLAG_BOOL);
	registerArg("--export-models").setDescription("Export all the models of a scene into single files").addFlag(ARGUMENT_FLAG_BOOL);
	registerArg("--export-palette").setDescription("Export the palette data into the given output file format").addFlag(ARGUMENT_FLAG_BOOL);
	registerArg("--filter").setDescription("Model filter. For example '1-4,6'");
	registerArg("--filter-property").setDescription("Model filter by property. For example 'name:foo'");
	registerArg("--force").setShort("-f").setDescription("Overwrite existing files").addFlag(ARGUMENT_FLAG_BOOL);
	registerArg("--output-format")
		.setDescription(
			"Force the output format when several formats share an extension. Accepts a full name, substring "
			"(e.g. trench), or a close misspelling (e.g. AceOfSpads)");
	registerArg("--input").setShort("-i").setDescription("Allow to specify input files").addFlag(ARGUMENT_FLAG_FILE);
	registerArg("--wildcard")
		.setShort("-w")
		.setDescription("Allow to specify input file filter if --input is a directory");
	registerArg("--merge").setShort("-m").setDescription("Merge models into one volume").addFlag(ARGUMENT_FLAG_BOOL);
	registerArg("--mirror").setDescription("Mirror by the given axis (x, y or z)");
	registerArg("--output")
		.setShort("-o")
		.setDescription("Allow to specify the output file")
		.addFlag(ARGUMENT_FLAG_FILE);
	registerArg("--rotate")
		.setDescription(
			"Rotate by 90 degree at the given axis (x, y or z), specify e.g. x:180 to rotate around x by 180 degree.");
	registerArg("--resize").setDescription("Resize the volume by the given x (right), y (up) and z (back) values");
	registerArg("--scale").setShort("-s").setDescription("Scale model to 50% of its original size").addFlag(ARGUMENT_FLAG_BOOL);
	registerArg("--script").setDescription("Apply the given lua script to the output volume");
	registerArg("--scene-id").setDescription("Assign reproducible node UUIDs for a generated scene");
	registerArg("--scriptcolor")
		.setDefaultValue("1")
		.setDescription("Set the palette index that is given to the color script parameters of the main function");
	registerArg("--split").setDescription("Slices the models into pieces of the given size <x:y:z>");
	registerArg("--surface-only")
		.setDescription("Remove any non surface voxel. If you are meshing with this, you get also faces on the inner "
						"side of your mesh.")
		.addFlag(ARGUMENT_FLAG_BOOL);
	registerArg("--translate").setShort("-t").setDescription("Translate the models by x (right), y (up), z (back)");
	registerArg("--print-formats").setDescription("Print supported formats as json for easier parsing in other tools").addFlag(ARGUMENT_FLAG_BOOL);
	registerArg("--print-scripts").setDescription("Print found lua scripts as json for easier parsing in other tools").addFlag(ARGUMENT_FLAG_BOOL);
	registerArg("--print-lua-api").setDescription("Print the lua api documentation as json for easier parsing in other tools").addFlag(ARGUMENT_FLAG_BOOL);
	registerArg("--osm-lat").setDescription("Latitude of the OSM selection (decimal degrees). Requires --osm-lon");
	registerArg("--osm-lon").setDescription("Longitude of the OSM selection (decimal degrees). Requires --osm-lat");
	registerArg("--osm-radius").setDefaultValue(core::string::toString(gis::OSMSelection::DefaultRadiusKm))
		.setDescription("Radius of the OSM selection in km");
	registerArg("--osm-buildings").setDefaultValue("true").setDescription("Include buildings in OSM download");
	registerArg("--osm-roads").setDefaultValue("true").setDescription("Include roads in OSM download");
	registerArg("--osm-natural").setDefaultValue("true").setDescription("Include natural features in OSM download");
	registerArg("--osm-water").setDefaultValue("true").setDescription("Include water features in OSM download");
	registerArg("--osm-landuse").setDefaultValue("true").setDescription("Include land use features in OSM download");
	registerArg("--progress")
		.setDescription("Enable progress output on stderr")
		.addFlag(ARGUMENT_FLAG_BOOL);

	voxelformat::FormatConfig::init();

	_mergeQuads = core::getVar(cfg::VoxformatMergequads);
	_reuseVertices = core::getVar(cfg::VoxformatReusevertices);
	_ambientOcclusion = core::getVar(cfg::VoxformatAmbientocclusion);
	_scale = core::getVar(cfg::VoxformatScale);
	_scaleX = core::getVar(cfg::VoxformatScaleX);
	_scaleY = core::getVar(cfg::VoxformatScaleY);
	_scaleZ = core::getVar(cfg::VoxformatScaleZ);
	_quads = core::getVar(cfg::VoxformatQuads);
	_withColor = core::getVar(cfg::VoxformatWithColor);
	_withTexCoords = core::getVar(cfg::VoxformatWithtexcoords);
	if (!filesystem()->registerPath("scripts/")) {
		Log::warn("Failed to register lua generator script path");
	}

	return state;
}

void VoxConvert::printUsageHeader() const {
	Super::printUsageHeader();
	Log::info("Git commit " GIT_COMMIT " - " GIT_COMMIT_DATE);
}

void VoxConvert::usage() const {
	Super::usage();
	Log::info("Load support:");
	for (const io::FormatDescription *desc = voxelformat::voxelLoad(); desc->valid(); ++desc) {
		for (const core::String &ext : desc->exts) {
			Log::info(" * %s (*.%s)", desc->name.c_str(), ext.c_str());
		}
	}
	Log::info("Save support:");
	for (const io::FormatDescription *desc = voxelformat::voxelSave(); desc->valid(); ++desc) {
		for (const core::String &ext : desc->exts) {
			Log::info(" * %s (*.%s)", desc->name.c_str(), ext.c_str());
		}
	}
	Log::info("Supported image formats:");
	for (const io::FormatDescription *desc = io::format::images(); desc->valid(); ++desc) {
		for (const core::String &ext : desc->exts) {
			Log::info(" * %s (*.%s)", desc->name.c_str(), ext.c_str());
		}
	}
	Log::info("Supported palette formats:");
	for (const io::FormatDescription *desc = palette::palettes(); desc->valid(); ++desc) {
		for (const core::String &ext : desc->exts) {
			Log::info(" * %s (*.%s)", desc->name.c_str(), ext.c_str());
		}
	}
	Log::info("Built-in palettes:");
	for (int i = 0; i < lengthof(palette::Palette::builtIn); ++i) {
		Log::info(" * %s", palette::Palette::builtIn[i]);
	}
	Log::info("Scripts:");
	voxelgenerator::LUAApi scriptApi(filesystem());
	core::DynamicArray<voxelgenerator::LUAScript> scripts = scriptApi.listScripts();
	for (voxelgenerator::LUAScript &script : scripts) {
		scriptApi.reloadScriptParameters(script);
	}
	for (const voxelgenerator::LUAScript &script : scripts) {
		Log::info(" * %s%s %s", script.filename.c_str(), script.valid ? "" : " (invalid)", script.desc.c_str());
		if (!script.valid) {
			continue;
		}
		for (const voxelgenerator::LUAParameterDescription &param : script.parameterDescription) {
			Log::info("   * %s: %s (default: '%s')", param.name.c_str(), param.description.c_str(),
					  param.defaultValue.c_str());
		}
	}

	usageFooter();
}

app::AppState VoxConvert::onRunning() {
	if (!convert() && _exitCode == 0) {
		_exitCode = 1;
	}
	return Super::onRunning();
}

bool VoxConvert::convert() {
	if (_argc < 2) {
		_logLevelVar->setVal((int)Log::Level::Info);
		Log::init();
		usage();
		return false;
	}

	if (hasArg("--print-formats")) {
		Log::printf("{\"voxels\":[");
		io::format::printJson(voxelformat::voxelLoad(), {{"thumbnail_embedded", VOX_FORMAT_FLAG_SCREENSHOT_EMBEDDED},
														 {"palette_embedded", VOX_FORMAT_FLAG_PALETTE_EMBEDDED},
														 {"mesh", VOX_FORMAT_FLAG_MESH},
														 {"animation", VOX_FORMAT_FLAG_ANIMATION},
														 {"save", FORMAT_FLAG_SAVE}});
		Log::printf("],\"images\":[");
		io::format::printJson(io::format::images(), {{"save", FORMAT_FLAG_SAVE}});
		Log::printf("],\"palettes\":[");
		io::format::printJson(palette::palettes(), {{"save", FORMAT_FLAG_SAVE}});
		Log::printf("]}\n");
		return true;
	}

	if (hasArg("--print-scripts")) {
		voxelgenerator::LUAApi scriptApi(filesystem());
		scriptApi.init();
		io::StdoutWriteStream stream;
		scriptApi.scriptsJsonToStream(stream);
		scriptApi.shutdown();
		return true;
	}

	if (hasArg("--print-lua-api")) {
		voxelgenerator::LUAApi scriptApi(filesystem());
		scriptApi.init();
		io::StdoutWriteStream stream;
		scriptApi.apiJsonToStream(stream);
		scriptApi.shutdown();
		return true;
	}

	const bool hasScript = hasArg("--script");
	const bool hasOsmInput = hasArg("--osm-lat");
	const core::String sceneId = getArgVal("--scene-id");
	if (hasArg("--scene-id") &&
		(sceneId.empty() || sceneId[0] == '-' || !hasScript || hasArg("--input") || hasOsmInput)) {
		Log::error("--scene-id requires a scene identifier and --script without an input file");
		return false;
	}
	if (hasOsmInput != hasArg("--osm-lon")) {
		Log::error("Specify both --osm-lat and --osm-lon");
		return false;
	}

	if (hasArg("--progress")) {
		core::ProgressBar::setMode(core::ProgressBar::Mode::Always);
	}

	core::String infilesstr;
	core::DynamicArray<core::String> infiles;
	bool inputIsMesh = false;
	if (hasArg("--input")) {
		int argn = 0;
		for (;;) {
			core::String val = getArgVal("--input", "", &argn);
			if (val.empty()) {
				break;
			}
			io::normalizePath(val);
			infiles.push_back(val);
			if (voxelformat::isMeshFormat(val, false)) {
				inputIsMesh = true;
			}
			if (!infilesstr.empty()) {
				infilesstr += ", ";
			}
			infilesstr += val;
		}
	} else if (!hasScript && !hasOsmInput) {
		Log::error("No input file was specified");
		return false;
	}

	core::String outfilesstr;
	core::DynamicArray<core::String> outfiles;
	bool outputIsMesh = false;
	if (hasArg("--output")) {
		int argn = 0;
		for (;;) {
			core::String val = getArgVal("--output", "", &argn);
			if (val.empty()) {
				break;
			}
			io::normalizePath(val);
			outfiles.push_back(val);
			if (voxelformat::isMeshFormat(val, false)) {
				outputIsMesh = true;
			}
			if (!outfilesstr.empty()) {
				outfilesstr += ", ";
			}
			outfilesstr += val;
		}
	}

	_mergeModels = hasArg("--merge");
	_scaleModels = hasArg("--scale");
	_mirrorModels = hasArg("--mirror");
	_rotateModels = hasArg("--rotate");
	_translateModels = hasArg("--translate");
	_exportPalette = hasArg("--export-palette");
	_exportModels = hasArg("--export-models");
	_cropModels = hasArg("--crop");
	_surfaceOnly = hasArg("--surface-only");
	_splitModels = hasArg("--split");
	_outputJson = hasArg("--json");
	_outputImage = hasArg("--image");
	_resizeModels = hasArg("--resize");

	Log::info("Options");
	if (inputIsMesh || outputIsMesh) {
		Log::info("* mergeQuads:        - %s", _mergeQuads->strVal().c_str());
		Log::info("* reuseVertices:     - %s", _reuseVertices->strVal().c_str());
		Log::info("* ambientOcclusion:  - %s", _ambientOcclusion->strVal().c_str());
		Log::info("* scale:             - %s", _scale->strVal().c_str());
		Log::info("* scaleX:            - %s", _scaleX->strVal().c_str());
		Log::info("* scaleY:            - %s", _scaleY->strVal().c_str());
		Log::info("* scaleZ:            - %s", _scaleZ->strVal().c_str());
		Log::info("* quads:             - %s", _quads->strVal().c_str());
		Log::info("* withColor:         - %s", _withColor->strVal().c_str());
		Log::info("* withTexCoords:     - %s", _withTexCoords->strVal().c_str());
	}
	const core::VarPtr &paletteVar = core::getVar(cfg::VoxelPalette);
	if (!paletteVar->strVal().empty()) {
		Log::info("* palette:           - %s", paletteVar->strVal().c_str());
	}
	const int targetColors = core::getVar(cfg::VoxformatTargetColors)->intVal();
	if (targetColors > 0) {
		Log::info("* target colors:     - %i", targetColors);
	}
	Log::info("* input files:       - %s", infilesstr.c_str());
	if (!outfilesstr.empty()) {
		Log::info("* output files:      - %s", outfilesstr.c_str());
	}
	if (hasScript) {
		int argn = 0;
		for (;;) {
			core::String val = getArgVal("--script", "", &argn);
			if (val.empty()) {
				break;
			}
			if (val.empty()) {
				Log::error("* script:            - Missing script parameters");
			} else {
				Log::info("* script:            - %s", val.c_str());
			}
		}
	}

	Log::info("* show scene graph:  - %s", (_outputJson ? "true" : "false"));
	Log::info("* scene graph image: - %s", (_outputImage ? "true" : "false"));
	Log::info("* merge models:      - %s", (_mergeModels ? "true" : "false"));
	Log::info("* scale models:      - %s", (_scaleModels ? "true" : "false"));
	Log::info("* crop models:       - %s", (_cropModels ? "true" : "false"));
	Log::info("* surface only:      - %s", (_surfaceOnly ? "true" : "false"));
	Log::info("* split models:      - %s", (_splitModels ? "true" : "false"));
	Log::info("* mirror models:     - %s", (_mirrorModels ? "true" : "false"));
	Log::info("* translate models:  - %s", (_translateModels ? "true" : "false"));
	Log::info("* rotate models:     - %s", (_rotateModels ? "true" : "false"));
	Log::info("* export palette:    - %s", (_exportPalette ? "true" : "false"));
	Log::info("* export models:     - %s", (_exportModels ? "true" : "false"));
	Log::info("* resize models:     - %s", (_resizeModels ? "true" : "false"));

	if (core::getVar(cfg::MetricFlavor)->strVal().empty()) {
		Log::info(
			"Please enable anonymous usage statistics. You can do this by setting the metric_flavor cvar to 'json'");
		Log::info("Example: '%s -set metric_flavor json --input xxx --output yyy'", fullAppname().c_str());
	}

	if (!outfiles.empty()) {
		if (!hasArg("--force")) {
			for (const core::String &outfile : outfiles) {
				const bool outfileExists = filesystem()->open(outfile)->exists();
				if (outfileExists) {
					Log::error("Given output file '%s' already exists", outfile.c_str());
					return false;
				}
			}
		}
	} else if (!_exportModels && !_outputJson && !_outputImage) {
		Log::error("No output specified");
		return false;
	}

	static image::ImagePtr thumbnail;
	if (infiles.size() == 1) {
		voxelformat::LoadContext loadCtx;
		loadCtx.progress = progressSink();
		thumbnail = voxelformat::loadScreenshot(infiles[0], io::openFilesystemArchive(filesystem()), loadCtx);
	}
	const io::ArchivePtr &fsArchive = io::openFilesystemArchive(filesystem());
	scenegraph::SceneGraph sceneGraph(sceneId);

	gis::OSMDataLoader::Options osmOptions;
	const gis::OSMSelection *osmSelection = hasOsmInput ? &osmOptions : nullptr;
	if (hasOsmInput) {
		osmOptions.lat = core::string::toDouble(getArgVal("--osm-lat"));
		osmOptions.lon = core::string::toDouble(getArgVal("--osm-lon"));
		osmOptions.radiusKm = core::string::toDouble(getArgVal("--osm-radius"));
		if (!osmOptions.valid()) {
			Log::error("OSM: Invalid coordinates or radius");
			return false;
		}
		bool hasOsmFile = false;
		for (const core::String &file : infiles) {
			if (io::isA(file, voxelformat::OSMFormat::format())) {
				hasOsmFile = true;
				break;
			}
		}
		if (!hasOsmFile) {
			osmOptions.includeBuildings = getArgVal("--osm-buildings") == "true";
			osmOptions.includeRoads = getArgVal("--osm-roads") == "true";
			osmOptions.includeNatural = getArgVal("--osm-natural") == "true";
			osmOptions.includeWater = getArgVal("--osm-water") == "true";
			osmOptions.includeLanduse = getArgVal("--osm-landuse") == "true";
			core::String cacheFilename;
			if (gis::OSMDataLoader::download(fsArchive, osmOptions, core::getVar(cfg::VoxformatOSMURL)->strVal(), &cacheFilename).empty()) {
				return false;
			}
			infiles.push_back(cacheFilename);
		}
	}

	for (size_t inputIdx = 0; inputIdx < infiles.size(); ++inputIdx) {
		const core::String &infile = infiles[inputIdx];
		if (shouldQuit()) {
			break;
		}
		if (infiles.size() > 1) {
			_progressBar.print("input files", (int)inputIdx, (int)infiles.size());
		}
		if (io::Filesystem::sysIsReadableDir(infile)) {
			core::DynamicArray<io::FilesystemEntry> entities;
			filesystem()->list(infile, entities, getArgVal("--wildcard", ""));
			Log::info("Found %i entries in dir %s", (int)entities.size(), infile.c_str());
			int success = 0;
			for (const io::FilesystemEntry &entry : entities) {
				if (shouldQuit()) {
					break;
				}
				if (entry.type != io::FilesystemEntry::Type::file) {
					continue;
				}
				const core::String fullpath = core::string::path(infile, entry.name);
				if (handleInputFile(fullpath, fsArchive, sceneGraph, entities.size() > 1, osmSelection)) {
					++success;
				}
			}
			if (success == 0) {
				Log::error("Could not find a valid input file in directory %s", infile.c_str());
				return false;
			}
		} else if (!io::isA(infile, voxelformat::voxelLoad()) && io::isZipArchive(infile)) {
			io::FileStream archiveStream(filesystem()->open(infile, io::FileMode::SysRead));
			io::ArchivePtr archive = io::openZipArchive(&archiveStream);
			if (!archive) {
				Log::error("Failed to open archive %s", infile.c_str());
				return false;
			}

			const core::String filter = getArgVal("--wildcard", "");
			io::ArchiveFiles archiveEntries;
			archive->list("", archiveEntries, "");
			for (const auto &entry : archiveEntries) {
				if (shouldQuit()) {
					break;
				}
				if (!entry.isFile()) {
					continue;
				}
				if (!io::isA(entry.name, voxelformat::voxelLoad())) {
					continue;
				}
				if (!filter.empty()) {
					if (!core::string::fileMatchesMultiple(entry.name.c_str(), filter.c_str())) {
						Log::debug("Entity %s doesn't match filter %s", entry.name.c_str(), filter.c_str());
						continue;
					}
				}
				const core::String &fullPath = filesystem()->homeWritePath(entry.fullPath);
				if (!handleInputFile(fullPath, archive, sceneGraph, archiveEntries.size() > 1, osmSelection)) {
					Log::error("Failed to handle input file %s", fullPath.c_str());
				}
			}
		} else {
			if (!handleInputFile(infile, fsArchive, sceneGraph, infiles.size() > 1, osmSelection)) {
				return false;
			}
		}
	}
	if (infiles.size() > 1) {
		_progressBar.print("input files", (int)infiles.size(), (int)infiles.size());
	}
	if (hasArg("--script") && sceneGraph.empty()) {
		scenegraph::SceneGraphNode node(scenegraph::SceneGraphNodeType::Model);
		const voxel::Region region(0, 63);
		node.createVolume(region);
		node.setName("Script generated");
		sceneGraph.emplace(core::move(node));
	}

	if (sceneGraph.empty()) {
		if (_exportPalette) {
			return true;
		}
		Log::error("No valid input found in the scenegraph to operate on.");
		return false;
	}

	// STEP 1: apply the filter
	applyFilters(sceneGraph, infiles, outfiles);

	if (_exportModels) {
		if (infiles.size() > 1) {
			Log::warn("The format and path of the first input file is used for exporting all models");
		}
		for (const core::String &outfile : outfiles) {
			io::FilePtr outputFile = filesystem()->open(outfile, io::FileMode::SysWrite);
			if (!outputFile->validHandle()) {
				Log::error("Could not open target file: %s", outfile.c_str());
				return false;
			}
			exportModelsIntoSingleObjects(sceneGraph, infiles[0], outputFile ? outputFile->extension() : "");
		}
		return true;
	}

	// STEP 2: merge all models
	if (_mergeModels) {
		Log::info("Merge models");
		const scenegraph::SceneGraph::MergeResult &merged = sceneGraph.merge();
		if (!merged.hasVolume()) {
			Log::error("Failed to merge models");
			return false;
		}
		sceneGraph.clear();
		scenegraph::SceneGraphNode node(scenegraph::SceneGraphNodeType::Model);
		node.setVolume(merged.volume());
		node.setPalette(merged.palette());
		node.setNormalPalette(merged.normalPalette());
		node.setName(infilesstr);
		sceneGraph.emplace(core::move(node));
	}

	// STEP 3: lod 50% downsampling
	if (_scaleModels) {
		scale(sceneGraph);
	}

	// STEP 4: resize to the given size
	if (_resizeModels) {
		resize(getArgIvec3("--resize"), sceneGraph);
	}

	// STEP 5: apply mirror
	if (_mirrorModels) {
		mirror(getArgVal("--mirror"), sceneGraph);
	}

	// STEP 6: apply rotation
	if (_rotateModels) {
		rotate(getArgVal("--rotate"), sceneGraph);
	}

	// STEP 7: apply translation
	if (_translateModels) {
		translate(getArgIvec3("--translate"), sceneGraph);
	}

	// STEP 8: apply scripts
	if (!applyScripts(sceneGraph)) {
		return false;
	}

	// STEP 9: crop the models
	if (_cropModels) {
		crop(sceneGraph);
	}

	// STEP 10: remove non surface voxels
	if (_surfaceOnly) {
		removeNonSurfaceVoxels(sceneGraph);
	}

	// STEP 11: split the models
	if (_splitModels) {
		split(getArgIvec3("--split"), sceneGraph);
	}

	// STEP 12: remove empty model nodes (volumes with no solid voxels)
	{
		core::Buffer<int> emptyNodes;
		for (const auto &e : sceneGraph.nodes()) {
			const scenegraph::SceneGraphNode &node = e->value;
			if (!node.isModelNode()) {
				continue;
			}
			if (node.visibilityForFrame(0) == scenegraph::KeyFrameVisibility::Inherit && !node.hasVoxels()) {
				emptyNodes.push_back(node.id());
			}
		}
		for (int nodeId : emptyNodes) {
			sceneGraph.removeNode(nodeId, false);
		}
	}

	if (_outputJson) {
		core::String jsonFlagsVal = getArgVal("--json", "default");
		uint32_t jsonFlags = 0;
		while (!jsonFlagsVal.empty()) {
			size_t pos = jsonFlagsVal.find_first_of(',');
			if (pos == core::String::npos) {
				pos = jsonFlagsVal.size();
			}
			const core::String &flag = jsonFlagsVal.substr(0, pos);
			if (flag == "default") {
				jsonFlags |= scenegraph::JSONEXPORTER_ALL & ~scenegraph::JSONEXPORTER_MESHDETAILS;
			} else if (flag == "all") {
				jsonFlags |= scenegraph::JSONEXPORTER_ALL;
			} else if (flag == "palette") {
				jsonFlags |= scenegraph::JSONEXPORTER_PALETTE | scenegraph::JSONEXPORTER_CHILDREN;
			} else if (flag == "meshdetails") {
				jsonFlags |= scenegraph::JSONEXPORTER_MESHDETAILS;
			} else if (flag == "nodedetails") {
				// keep animations with nodedetails for backward compatibility
				jsonFlags |= scenegraph::JSONEXPORTER_NODEDETAILS | scenegraph::JSONEXPORTER_ANIMATIONS;
			} else if (flag == "children") {
				jsonFlags |= scenegraph::JSONEXPORTER_CHILDREN;
			} else if (flag == "palettematerials") {
				jsonFlags |= scenegraph::JSONEXPORTER_PALETTEMATERIALS;
			} else if (flag == "animations") {
				jsonFlags |= scenegraph::JSONEXPORTER_ANIMATIONS;
			} else {
				Log::warn("Unknown json flag '%s' (use default, all, palette, meshdetails, nodedetails, children, "
						  "palettematerials, animations)",
						  flag.c_str());
			}
			jsonFlagsVal = jsonFlagsVal.substr(pos + 1);
		}

		io::StdoutWriteStream stream;
		scenegraph::sceneGraphJson(sceneGraph, stream, jsonFlags, _jsonInputs);
	}

	if (_outputImage) {
		const bool saveToPng = !outfiles.empty() && io::isA(outfiles[0], io::format::png());
		const bool useSixel = !saveToPng && app::systemTerminalSupportsSixel();
		int width = -1;
		int height = -1;
		if (!saveToPng && !useSixel) {
			width = terminalWidth();
		}
		const color::RGBA bgColor(0, 0, 0, 255);
		const core::String &faceStr = getArgVal("--image", voxel::faceNameString(voxel::FaceNames::Front));
		Log::debug("Print image with width %i and height %i for face %s", width, height, faceStr.c_str());
		const voxel::FaceNames frontFace = voxel::toFaceNames(faceStr, voxel::FaceNames::Front);
		image::ImagePtr image;
		if (hasArg("--isometric")) {
			voxelutil::IsoRenderConfig config = voxelutil::IsoRenderConfig::fromCvars();
			config.frontFace = frontFace;
			config.background = bgColor;
			config.imgW = width;
			config.imgH = height;
			image = scenegraph::renderIsometricImage(sceneGraph, config);
		} else {
			voxelutil::ImageRenderConfig config = voxelutil::ImageRenderConfig::fromCvars();
			config.frontFace = frontFace;
			config.background = bgColor;
			config.imgW = width;
			config.imgH = height;
			config.upScale = false;
			image = scenegraph::renderToImage(sceneGraph, config);
		}
		if (!image || !image->isLoaded()) {
			Log::error("No valid volume in the scenegraph to print");
			return false;
		}
		if (saveToPng) {
			io::FilePtr outputFile = filesystem()->open(outfiles[0], io::FileMode::SysWrite);
			if (!outputFile->validHandle()) {
				Log::error("Could not open target file: %s", outfiles[0].c_str());
				return false;
			}
			io::FileStream outStream(outputFile);
			if (!image::writePNG(image, outStream)) {
				Log::error("Failed to write image to %s", outfiles[0].c_str());
				return false;
			} else {
				Log::info("Wrote image to %s", outfiles[0].c_str());
				return true;
			}
		} else {
			const core::String prt(image::print(image, false, useSixel ? image::PrintMode::Sixel : image::PrintMode::Ansi));
			Log::printf("%s", prt.c_str());
		}
	}

	for (const core::String &outfile : outfiles) {
		if (_exportPalette || (!io::isA(outfile, voxelformat::voxelSave()) && io::isA(outfile, palette::palettes()))) {
			// if the given format is a palette only format (some voxel formats might have the same
			// extension - so we check that here)
			palette::Palette palette;
			const int exportTargetColors = core::getVar(cfg::VoxformatTargetColors)->intVal();
			if (exportTargetColors > 0 && exportTargetColors < palette::PaletteMaxColors) {
				palette = voxelformat::Format::createQuantizedPalette(sceneGraph, exportTargetColors);
				if (palette.colorCount() == 0) {
					palette = sceneGraph.mergePalettes(false);
				}
			} else {
				palette = sceneGraph.mergePalettes(false);
			}
			if (!palette.save(outfile.c_str())) {
				Log::error("Failed to save palette to %s", outfile.c_str());
				return false;
			}
			Log::info("Saved palette with %i colors to %s", palette.colorCount(), outfile.c_str());
		} else {
			Log::debug("Save %i models", (int)sceneGraph.size());
			voxelformat::SaveContext saveCtx;
			saveCtx.progress = progressSink();
			if (thumbnail && thumbnail->isLoaded()) {
				auto fn = [](const scenegraph::SceneGraph &, const voxelformat::ThumbnailContext &ctx) {
					thumbnail->resize(ctx.outputSize.x, ctx.outputSize.y);
					return thumbnail;
				};
				saveCtx.thumbnailCreator = fn;
				Log::info("Using thumbnail with size %i x %i", thumbnail->width(), thumbnail->height());
			}
			const io::FormatDescription *outDesc = nullptr;
			const core::String knownExt = io::getFormatExtension(outfile, voxelformat::voxelSave());
			const core::String ext = knownExt.empty() ? core::string::extractExtension(outfile) : knownExt;
			if (hasArg("--output-format")) {
				const core::String &formatName = getArgVal("--output-format");
				outDesc = io::resolveFormatDescription(voxelformat::voxelSave(), formatName, ext);
				if (outDesc == nullptr) {
					Log::error("Unknown or unsupported save format '%s' for extension '%s'", formatName.c_str(),
							   ext.c_str());
					Log::error("Use --print-formats for the list of names, or try a substring like 'magica' / 'ace'");
					return false;
				}
				Log::info("Using output format '%s'", outDesc->name.c_str());
			} else {
				warnAmbiguousOutputExtension(ext);
			}
			if (!voxelformat::saveFormat(sceneGraph, outfile, outDesc, fsArchive, saveCtx)) {
				Log::error("Failed to write to output file '%s'", outfile.c_str());
				return false;
			}
			Log::info("Wrote output file %s", outfile.c_str());
		}
	}
	return true;
}

void VoxConvert::applyFilters(scenegraph::SceneGraph &sceneGraph, const core::DynamicArray<core::String> &infiles,
							  const core::DynamicArray<core::String> &outfiles) {
	const bool applyFilter = hasArg("--filter");
	if (applyFilter) {
		if (infiles.size() == 1u) {
			filterModels(sceneGraph);
		} else {
			Log::warn("Don't apply model filters for multiple input files");
		}
	}

	const bool applyFilterProperty = hasArg("--filter-property");
	if (applyFilterProperty) {
		if (infiles.size() == 1u) {
			const core::String &property = getArgVal("--filter-property");
			core::String key = property;
			core::String value;
			const size_t colonPos = property.find(":");
			if (colonPos != core::String::npos) {
				key = property.substr(0, colonPos);
				value = property.substr(colonPos + 1);
			}
			filterModelsByProperty(sceneGraph, key, value);
		} else {
			Log::warn("Don't apply model property filters for multiple input files");
		}
	}
}

bool VoxConvert::applyScripts(scenegraph::SceneGraph &sceneGraph) {
	int argn = 0;
	for (;;) {
		core::String val = getArgVal("--script", "", &argn);
		if (val.empty()) {
			return true;
		}
		const core::String &color = getArgVal("--scriptcolor");
		if (!script(val, sceneGraph, color.toInt())) {
			return false;
		}
	}
}

core::String VoxConvert::getFilenameForModelName(const core::String &inputfile, const core::String &modelName,
												 const core::String &outExt, int id, bool uniqueNames) {
	const core::String &ext = outExt.empty() ? core::string::extractExtension(inputfile) : outExt;
	core::String name;
	if (modelName.empty()) {
		name = core::String::format("model-%i.%s", id, ext.c_str());
	} else if (uniqueNames) {
		name = core::String::format("%s.%s", modelName.c_str(), ext.c_str());
	} else {
		name = core::String::format("%s-%i.%s", modelName.c_str(), id, ext.c_str());
	}
	return core::string::path(core::string::extractDir(inputfile), core::string::sanitizeFilename(name));
}

bool VoxConvert::handleInputFile(const core::String &infile, const io::ArchivePtr &archive,
								 scenegraph::SceneGraph &sceneGraph, bool multipleInputs, const gis::OSMSelection *osmSelection) {
	Log::info("-- current input file: %s", infile.c_str());
	if (!archive->exists(infile)) {
		Log::error("Given input file '%s' does not exist", infile.c_str());
		_exitCode = 127;
		return false;
	}
	scenegraph::SceneGraph newSceneGraph;
	voxelformat::LoadContext loadCtx;
	loadCtx.progress = progressSink();
	loadCtx.osmSelection = osmSelection;
	io::FileDescription fileDesc;
	fileDesc.set(infile);
	if (!voxelformat::loadFormat(fileDesc, archive, newSceneGraph, loadCtx, _outputJson ? &fileDesc.desc : nullptr)) {
		Log::error("Failed to load input file '%s'", infile.c_str());
		return false;
	}
	if (_outputJson) {
		_jsonInputs.emplace_back(core::move(fileDesc));
	}

	int parent = sceneGraph.root().id();
	if (multipleInputs) {
		scenegraph::SceneGraphNode groupNode(scenegraph::SceneGraphNodeType::Group);
		groupNode.setName(core::string::extractFilename(infile));
		parent = sceneGraph.emplace(core::move(groupNode), parent);
	}
	scenegraph::addSceneGraphNodes(sceneGraph, newSceneGraph, parent);

	return true;
}

static bool hasUniqueModelNames(const scenegraph::SceneGraph &sceneGraph) {
	core::StringSet names;
	for (const auto &entry : sceneGraph.nodes()) {
		const scenegraph::SceneGraphNode &node = entry->value;
		if (!node.isModelNode()) {
			continue;
		}
		if (!names.insert(node.name())) {
			return false;
		}
	}
	return true;
}

void VoxConvert::exportModelsIntoSingleObjects(scenegraph::SceneGraph &sceneGraph, const core::String &inputfile,
											   const core::String &ext) {
	Log::info("Export models into single objects");
	const io::FormatDescription *outDesc = nullptr;
	if (hasArg("--output-format")) {
		const core::String &formatName = getArgVal("--output-format");
		outDesc = io::resolveFormatDescription(voxelformat::voxelSave(), formatName, ext);
		if (outDesc == nullptr) {
			Log::error("Unknown or unsupported save format '%s' for extension '%s'", formatName.c_str(), ext.c_str());
			return;
		}
		Log::info("Using output format '%s'", outDesc->name.c_str());
	} else {
		warnAmbiguousOutputExtension(ext);
	}
	int id = 0;
	voxelformat::SaveContext saveCtx;
	saveCtx.progress = progressSink();
	const auto &nodes = sceneGraph.nodes();
	const bool uniqueNames = hasUniqueModelNames(sceneGraph);
	const int modelCount = (int)sceneGraph.size(scenegraph::SceneGraphNodeType::Model);
	for (auto entry : nodes) {
		const scenegraph::SceneGraphNode &node = entry->value;
		if (!node.isModelNode()) {
			continue;
		}
		_progressBar.print("export models", id, modelCount);
		scenegraph::SceneGraph newSceneGraph;
		scenegraph::SceneGraphNode newNode(scenegraph::SceneGraphNodeType::Model);
		scenegraph::copyNode(node, newNode, false);
		newSceneGraph.emplace(core::move(newNode));
		const core::String &filename = getFilenameForModelName(inputfile, node.name(), ext, id, uniqueNames);
		const io::ArchivePtr &archive = io::openFilesystemArchive(filesystem());
		if (voxelformat::saveFormat(newSceneGraph, filename, outDesc, archive, saveCtx)) {
			Log::info(" .. %s", filename.c_str());
		} else {
			Log::error(" .. %s", filename.c_str());
		}
		++id;
	}
	if (modelCount > 0) {
		_progressBar.print("export models", modelCount, modelCount);
	}
}

math::Vec3i VoxConvert::getArgIvec3(const core::String &name) {
	const core::String &arguments = getArgVal(name);
	math::Vec3i t(0);
	SDL_sscanf(arguments.c_str(), "%i:%i:%i", &t.x, &t.y, &t.z);
	return t;
}

void VoxConvert::split(const math::Vec3i &size, scenegraph::SceneGraph &sceneGraph) {
	Log::info("split volumes at %i:%i:%i", size.x, size.y, size.z);
	const scenegraph::SceneGraph::MergeResult &merged = sceneGraph.merge();
	sceneGraph.clear();
	core::ScopedPtr<voxel::RawVolume> volume(merged.volume());
	core::Buffer<voxel::RawVolume *> rawVolumes = voxelutil::splitVolume(volume, size);
	for (voxel::RawVolume *v : rawVolumes) {
		if (v == nullptr) {
			continue;
		}
		scenegraph::SceneGraphNode node(scenegraph::SceneGraphNodeType::Model);
		node.setVolume(v);
		node.setPalette(merged.palette());
		node.setNormalPalette(merged.normalPalette());

		sceneGraph.emplace(core::move(node));
	}
}

void VoxConvert::crop(scenegraph::SceneGraph &sceneGraph) {
	Log::info("Crop volumes");
	for (auto iter = sceneGraph.beginModel(); iter != sceneGraph.end(); ++iter) {
		scenegraph::SceneGraphNode &node = *iter;
		if (voxel::RawVolume *v = voxelutil::cropVolume(node.volume())) {
			node.setVolume(v);
		}
	}
}

void VoxConvert::removeNonSurfaceVoxels(scenegraph::SceneGraph &sceneGraph) {
	Log::info("Remove non-surface voxels");
	for (auto iter = sceneGraph.beginModel(); iter != sceneGraph.end(); ++iter) {
		scenegraph::SceneGraphNode &node = *iter;
		voxelutil::hollow(*node.volume());
	}
}

bool VoxConvert::script(const core::String &scriptParameters, scenegraph::SceneGraph &sceneGraph, uint8_t color) {
	voxelgenerator::LUAApi script(_filesystem);
	bool success = false;
	if (!script.init()) {
		Log::warn("Failed to initialize the script bindings");
	} else {
		core::TokenizerConfig cfg;
		core::Tokenizer tokenizer(cfg, scriptParameters);
		const core::Tokens &tokens = tokenizer.tokens();
		for (const core::String &token : tokens) {
			Log::debug("Script token: %s", token.c_str());
		}
		const core::String luaScript = tokens.empty() ? "" : script.loadWithModules(tokens[0]);
		if (luaScript.empty()) {
			Log::error("Failed to load %s", scriptParameters.c_str());
		} else {
			const voxel::Voxel voxel = voxel::createVoxel(voxel::VoxelType::Generic, color);
			core::DynamicArray<core::String> args(tokens.size() - 1);
			for (size_t i = 1; i < tokens.size(); ++i) {
				args[i - 1] = tokens[i];
			}
			Log::info("Execute script %s", tokens[0].c_str());
			core::Buffer<int> nodes;
			for (auto iter = sceneGraph.beginModel(); iter != sceneGraph.end(); ++iter) {
				nodes.push_back((*iter).id());
			}
			success = true;
			for (int nodeId : nodes) {
				const scenegraph::SceneGraphNode &node = sceneGraph.node(nodeId);
				Log::debug("execute for node: %i", nodeId);
				if (!script.exec(luaScript, sceneGraph, node.id(), node.region(), voxel, args)) {
					Log::error("Failed to execute %s: %s", tokens[0].c_str(), script.error().c_str());
					success = false;
					break;
				}
				while (success && script.scriptStillRunning()) {
					success = script.update(0.0) != voxelgenerator::ScriptState::Error;
				}
				if (!success) {
					break;
				}
			}
		}
	}

	script.shutdown();
	return success;
}

void VoxConvert::scale(scenegraph::SceneGraph &sceneGraph) {
	Log::info("Scale models");
	for (auto iter = sceneGraph.beginModel(); iter != sceneGraph.end(); ++iter) {
		scenegraph::SceneGraphNode &node = *iter;
		const voxel::Region srcRegion = node.region();
		const math::Vec3i &targetDimensionsHalf = (srcRegion.getDimensionsInVoxels() / 2) - 1;
		const voxel::Region destRegion(srcRegion.getLowerCorner(), srcRegion.getLowerCorner() + targetDimensionsHalf);
		if (destRegion.isValid()) {
			voxel::RawVolume *destVolume = new voxel::RawVolume(destRegion);
			voxelutil::scaleDown(*node.volume(), node.palette(), *destVolume);
			node.setVolume(destVolume);
		}
	}
}

void VoxConvert::resize(const math::Vec3i &size, scenegraph::SceneGraph &sceneGraph) {
	Log::info("Resize models");
	for (auto iter = sceneGraph.beginModel(); iter != sceneGraph.end(); ++iter) {
		scenegraph::SceneGraphNode &node = *iter;
		voxel::RawVolume *v = voxelutil::resize(node.volume(), size);
		if (v == nullptr) {
			Log::warn("Failed to resize volume");
			continue;
		}
		node.setVolume(v);
	}
}

void VoxConvert::filterModels(scenegraph::SceneGraph &sceneGraph) {
	const core::String &filter = getArgVal("--filter");
	if (filter.empty()) {
		Log::warn("No filter specified");
		return;
	}

	core::Set<int> models;
	core::DynamicArray<core::String> tokens;
	core::string::splitString(filter, tokens, ",");
	for (const core::String &token : tokens) {
		if (token.contains("-")) {
			const int start = token.toInt();
			const size_t index = token.find("-");
			const core::String &endString = token.substr(index + 1);
			const int end = endString.toInt();
			for (int modelIndex = start; modelIndex <= end; ++modelIndex) {
				models.insert(modelIndex);
			}
		} else {
			const int modelIndex = token.toInt();
			models.insert(modelIndex);
		}
	}
	auto iter = sceneGraph.beginModel();
	core::Set<int> removeNodes;
	for (int i = 0; iter != sceneGraph.end(); ++i, ++iter) {
		if (!models.has(i)) {
			removeNodes.insert((*iter).id());
			Log::debug("Remove model %i - not part of the filter expression", i);
		}
	}
	for (const auto &entry : removeNodes) {
		sceneGraph.removeNode(entry->key, false);
	}
	Log::info("Filtered models: %i", (int)models.size());
}

void VoxConvert::filterModelsByProperty(scenegraph::SceneGraph &sceneGraph, const core::String &property,
										const core::String &value) {
	if (property.empty()) {
		Log::warn("No property specified to filter");
		return;
	}

	core::Set<int> removeNodes;
	for (auto iter : sceneGraph.nodes()) {
		const scenegraph::SceneGraphNode &node = iter->value;
		if (!node.isModelNode()) {
			continue;
		}
		const core::String &pkey = node.property(property);
		if (value.empty() && !pkey.empty()) {
			continue;
		}
		if (pkey == value) {
			continue;
		}
		Log::debug("Remove model %i - not part of the filter expression", node.id());
		removeNodes.insert(node.id());
	}
	for (const auto &entry : removeNodes) {
		sceneGraph.removeNode(entry->key, false);
	}
	Log::info("Filtered models: %i", (int)sceneGraph.size(scenegraph::SceneGraphNodeType::Model));
}

void VoxConvert::mirror(const core::String &axisStr, scenegraph::SceneGraph &sceneGraph) {
	const math::Axis axis = math::toAxis(axisStr);
	if (axis == math::Axis::None) {
		return;
	}
	Log::info("Mirror on axis %c", axisStr[0]);
	for (auto iter = sceneGraph.beginModel(); iter != sceneGraph.end(); ++iter) {
		scenegraph::SceneGraphNode &node = *iter;
		node.setVolume(voxelutil::mirrorAxis(node.volume(), axis));
	}
}

void VoxConvert::rotate(const core::String &axisStr, scenegraph::SceneGraph &sceneGraph) {
	const math::Axis axis = math::toAxis(axisStr);
	if (axis == math::Axis::None) {
		return;
	}
	float degree = 90.0f;
	if (axisStr.contains(":")) {
		degree = math::mod(axisStr.substr(2).toFloat(), 360.0f);
	}
	if (degree <= 1.0f) {
		Log::warn("Don't rotate on axis %c by %f degree", axisStr[0], degree);
		return;
	}
	Log::info("Rotate on axis %c by %f degree", axisStr[0], degree);

	// Use world-space scene region (accounts for node transforms)
	const voxel::Region sceneReg = sceneGraph.sceneRegion();
	const math::Vec3f scenePivot = sceneReg.calcCenterf();

	// For exact 90-degree multiples, use lossless rotateAxis (same as VoxEdit's rotateall)
	const int intDegree = (int)math::round(degree);
	const bool exact90 = (intDegree % 90 == 0) && math::abs(degree - (float)intDegree) < 0.01f;
	const int rotations = exact90 ? (intDegree / 90) % 4 : 0;

	if (exact90 && rotations > 0) {
		for (int r = 0; r < rotations; ++r) {
			for (auto iter = sceneGraph.beginModel(); iter != sceneGraph.end(); ++iter) {
				scenegraph::SceneGraphNode &node = *iter;
				const voxel::RawVolume *v = node.volume();
				if (v == nullptr) {
					continue;
				}
				voxel::RawVolume *newVolume = voxelutil::rotateAxis(v, axis);
				if (newVolume == nullptr) {
					continue;
				}
				const math::Vec3f oldRegionCenter = v->region().calcCenterf();
				const math::Vec3f newRegionCenter = newVolume->region().calcCenterf();

				node.setVolume(newVolume);

				// Rotate the volume's world-space center around the scene pivot,
				// then back-compute the new translation so the center lands correctly.
				scenegraph::SceneGraphTransform &transform = node.transform(0);
				const math::Vec3f worldCenter = transform.worldTranslation() + oldRegionCenter;
				const math::Vec3f rel = worldCenter - scenePivot;
				math::Vec3f newWorldCenter = worldCenter;
				if (axis == math::Axis::X) {
					newWorldCenter.y = scenePivot.y + rel.z;
					newWorldCenter.z = scenePivot.z - rel.y;
				} else if (axis == math::Axis::Y) {
					newWorldCenter.x = scenePivot.x - rel.z;
					newWorldCenter.z = scenePivot.z + rel.x;
				} else {
					newWorldCenter.x = scenePivot.x + rel.y;
					newWorldCenter.y = scenePivot.y - rel.x;
				}
				transform.setWorldTranslation(newWorldCenter - newRegionCenter);
			}
			sceneGraph.updateTransforms();
		}
	} else {
		// General case: use floating-point rotation with backward mapping
		const float pitch = math::radians(axis == math::Axis::X ? degree : 0.0f);
		const float yaw = math::radians(axis == math::Axis::Y ? degree : 0.0f);
		const float roll = math::radians(axis == math::Axis::Z ? degree : 0.0f);
		const math::Mat4f mat = math::eulerAngleXYZ(pitch, yaw, roll);

		for (auto iter = sceneGraph.beginModel(); iter != sceneGraph.end(); ++iter) {
			scenegraph::SceneGraphNode &node = *iter;
			const voxel::RawVolume *v = node.volume();
			if (v == nullptr) {
				continue;
			}
			const math::Vec3f oldRegionCenter = v->region().calcCenterf();

			// Rotate volume around its own center
			const math::Vec3f normalizedPivot(0.5f);
			math::Vec3f rotVec{0.0f};
			rotVec[math::getIndexForAxis(axis)] = degree;
			node.setVolume(voxelutil::rotateVolumeDegrees(v, rotVec, normalizedPivot));

			const math::Vec3f newRegionCenter = node.volume()->region().calcCenterf();

			// Rotate world center around scene pivot
			scenegraph::SceneGraphTransform &transform = node.transform(0);
			const math::Vec3f worldCenter = transform.worldTranslation() + oldRegionCenter;
			const math::Vec3f offset = worldCenter - scenePivot;
			const math::Vec3f newWorldCenter = scenePivot + math::Vec3f(mat * math::Vec4f(offset, 0.0f));
			transform.setWorldTranslation(newWorldCenter - newRegionCenter);
		}
		sceneGraph.updateTransforms();
	}
}

void VoxConvert::translate(const math::Vec3i &pos, scenegraph::SceneGraph &sceneGraph) {
	Log::info("Translate by %i:%i:%i", pos.x, pos.y, pos.z);
	for (auto iter = sceneGraph.beginModel(); iter != sceneGraph.end(); ++iter) {
		scenegraph::SceneGraphNode &node = *iter;
		if (voxel::RawVolume *v = node.volume()) {
			v->translate(pos);
		}
	}
}

void VoxConvert::writeConfigJsonExtra(io::WriteStream &stream, const core::VarPtr &var) const {
	voxelformat::FormatConfig::writeConfigJson(stream, var);
}

#include "core/sdl/SDLConsoleMain.h"

int main(int argc, char *argv[]) {
	const io::FilesystemPtr &filesystem = core::make_shared<io::Filesystem>();
	const core::TimeProviderPtr &timeProvider = core::make_shared<core::TimeProvider>();
	VoxConvert app(filesystem, timeProvider);
	return app.runToCompletion(argc, argv);
}
