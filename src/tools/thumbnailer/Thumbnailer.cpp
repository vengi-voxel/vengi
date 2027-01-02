/**
 * @file
 */

#include "Thumbnailer.h"
#include "Shared.h"
#include "app/I18N.h"
#include "core/ConfigVar.h"
#include "core/Log.h"
#include "core/StringUtil.h"
#include "core/TimeProvider.h"
#include "core/Var.h"
#include "engine-git.h"
#include "image/Image.h"
#include "io/Archive.h"
#include "io/FileStream.h"
#include "io/Filesystem.h"
#include "io/FilesystemArchive.h"
#include "voxel/Face.h"
#include "voxelformat/FormatConfig.h"
#include "voxelformat/FormatThumbnail.h"
#include "voxelformat/VolumeFormat.h"
#include "voxelpathtracer/PathTracerConfig.h"
#include "voxelpathtracer/PathTracerState.h"
#include "voxelrender/BuildView.h"
#include "voxelrender/RenderUtil.h"
#include "math/Vec3f.h"
#include "math/Vec2i.h"
#include "math/Scalar.h"
#include <limits.h>

Thumbnailer::Thumbnailer(const io::FilesystemPtr &filesystem, const core::TimeProviderPtr &timeProvider)
	: Super(filesystem, timeProvider, 2) {
	init(ORGANISATION, "thumbnailer");
	_showWindow = false;
	_wantCrashLogs = false;
	_initialLogLevel = Log::Level::Error;
}

void Thumbnailer::printUsageHeader() const {
	Super::printUsageHeader();
	Log::info("Git commit " GIT_COMMIT " - " GIT_COMMIT_DATE);
}

app::AppState Thumbnailer::onConstruct() {
	app::AppState state = Super::onConstruct();

	const core::VarDef clientShadowMap(cfg::ClientShadowMap, false, N_("Shadow map"), _("Activate shadow map"));
	const core::VarPtr &shadowMap = core::Var::registerVar(clientShadowMap);
	if ((shadowMap->getFlags() & (core::CV_FROMCOMMANDLINE | core::CV_FROMENV | core::CV_FROMFILE)) == 0u) {
		shadowMap->setVal(false);
		shadowMap->markClean();
	}

	voxelformat::FormatConfig::init();
	voxelpathtracer::PathTracerConfig::init();

	registerArg("--input")
		.setShort("-i")
		.setDescription("The input file to create a thumbnail for")
		.addFlag(ARGUMENT_FLAG_FILE)
		.addFlag(ARGUMENT_FLAG_MANDATORY);
	registerArg("--output")
		.setShort("-o")
		.setDescription("The output image or ASCII text file")
		.addFlag(ARGUMENT_FLAG_FILE | ARGUMENT_FLAG_MANDATORY);
	registerArg("--size").setShort("-s").setDescription("Size of the thumbnail in pixels").setDefaultValue("128");
	registerArg("--source")
		.setDescription("Use an embedded screenshot if available (auto), extract it (embedded), or render a new image (render)")
		.setDefaultValue("auto")
		.addValidValue("auto")
		.addValidValue("embedded")
		.addValidValue("render");
	registerArg("--turntable").setShort("-t").setDescription("Render in different angles (16 by default)").addFlag(ARGUMENT_FLAG_BOOL);
	registerArg("--fallback").setShort("-f").setDescription("Create a fallback thumbnail if an error occurs").addFlag(ARGUMENT_FLAG_BOOL);
	registerArg("--use-scene-camera")
		.setShort("-c")
		.setDescription("Use the first scene camera for rendering the thumbnail")
		.addFlag(ARGUMENT_FLAG_BOOL);
	registerArg("--distance")
		.setShort("-d")
		.setDefaultValue("-1")
		.setDescription("Set the camera distance to the target");
	registerArg("--angles")
		.setShort("-a")
		.setDefaultValue("0:0:0")
		.setDescription("Set the camera angles (pitch:yaw:roll) in degrees");
	registerArg("--sunelevation")
		.setDefaultValue("45")
		.setDescription("Set the sun elevation");
	registerArg("--sunazimuth")
		.setDefaultValue("135")
		.setDescription("Set the sun azimuth");
	registerArg("--position").setShort("-p").setDefaultValue("0:0:0").setDescription("Set the camera position");
	registerArg("--image").setDescription("Create a simple 2d side view image of the scene - doesn't take any camera settings or lighting settings into account").addFlag(ARGUMENT_FLAG_BOOL);
	registerArg("--ascii").setDescription("Write the thumbnail as ASCII art instead of PNG").addFlag(ARGUMENT_FLAG_BOOL);
	registerArg("--columns").setDescription("Text width for --ascii (24-200)").setDefaultValue("80");
	registerArg("--isometric").setDescription("Create an isometric thumbnail of the input file when --image is used").addFlag(ARGUMENT_FLAG_BOOL);
	registerArg("--pathtracer")
		.setDescription("Render with the GPU pathtracer instead of the forward renderer")
		.addFlag(ARGUMENT_FLAG_BOOL);
	Argument &qualityArg = registerArg("--quality")
							   .setDefaultValue(voxelpathtracer::PathTracerQualityArgs[(int)voxelpathtracer::PathTracerQuality::Default])
							   .setDescription("Pathtracer quality (default, preview, high). Only used with --pathtracer");
	for (int i = 0; i < (int)voxelpathtracer::PathTracerQuality::Max; ++i) {
		qualityArg.addValidValue(voxelpathtracer::PathTracerQualityArgs[i]);
	}
	registerArg("--samples")
		.setDescription("Override pathtracer sample count. Only used with --pathtracer");
	Argument &cameraMode =
		registerArg("--camera-mode")
			.setDefaultValue(voxelrender::SceneCameraModeStr[(int)voxelrender::SceneCameraMode::Free])
			.setDescription("Allow to change the camera positioning for rendering");
	for (int i = 0; i < (int)voxelrender::SceneCameraMode::Max; ++i) {
		cameraMode.addValidValue(voxelrender::SceneCameraModeStr[i]);
	}
	registerArg("--build")
		.setDescription("Render a brick-by-brick build animation to avi/mpeg/mpg/gif (--output)")
		.addFlag(ARGUMENT_FLAG_BOOL);
	registerArg("--build-seconds")
		.setDefaultValue("6")
		.setDescription("Build animation length in seconds (1-30). Only used with --build");
	registerArg("--build-bounce")
		.setDefaultValue("0.7")
		.setDescription("Build animation bounce strength (0-1). Only used with --build");
	Argument &buildMode =
		registerArg("--build-mode")
			.setDefaultValue(voxelrender::buildview::BuildModeArgs[(int)voxelrender::buildview::DefaultMode])
			.setDescription("Build assembly style. Only used with --build");
	for (int i = 0; i < (int)voxelrender::buildview::BuildMode::Max; ++i) {
		buildMode.addValidValue(voxelrender::buildview::BuildModeArgs[i]);
	}

	return state;
}

app::AppState Thumbnailer::onInit() {
	const app::AppState state = Super::onInit();

	if (state != app::AppState::Running) {
		const bool fallback = hasArg("--fallback");
		if (fallback) {
			_outfile = getArgVal("--output");
			if (_outfile.empty()) {
				Log::error("No output file given");
				return app::AppState::InitFailure;
			}
			Log::warn("Use fallback (black) image");
			image::ImagePtr image = image::createEmptyImage(_outfile);
			color::RGBA black(0, 0, 0, 255);
			image->loadRGBA((const uint8_t *)&black, 1, 1);
			saveImage(image);
			return app::AppState::Cleanup;
		}
		return state;
	}

	return state;
}

app::AppState Thumbnailer::onRunning() {
	app::AppState state = Super::onRunning();
	if (state != app::AppState::Running) {
		return state;
	}

	const core::String infile = getArgVal("--input");
	if (infile.empty()) {
		Log::error("No input file given");
		return app::AppState::InitFailure;
	}

	_outfile = getArgVal("--output");
	if (_outfile.empty()) {
		Log::error("No output file given");
		return app::AppState::InitFailure;
	}

	Log::debug("infile: %s", infile.c_str());
	Log::debug("outfile: %s", _outfile.c_str());

	if (!io::Filesystem::sysExists(infile)) {
		Log::error("Given input file '%s' does not exist", infile.c_str());
		return app::AppState::InitFailure;
	}

	const int outputSize = core::string::toInt(getArgVal("--size"));

	if (hasArg("--ascii") && (hasArg("--build") || hasArg("--turntable"))) {
		Log::error("--ascii requires a single thumbnail");
		return app::AppState::InitFailure;
	}
	if (hasArg("--build")) {
		if (hasArg("--turntable") || hasArg("--pathtracer") || hasArg("--image")) {
			Log::warn("--build ignores --turntable, --pathtracer and --image");
		}
		voxelrender::BuildVideoSettings settings;
		// Prefer an explicit --size; otherwise use a larger default than thumbnails.
		const int buildSize = hasArg("--size") ? outputSize : 512;
		settings.size = math::Vec2i(buildSize > 0 ? buildSize : 512);
		settings.seconds = core::string::toFloat(getArgVal("--build-seconds", "6"));
		settings.bounce = core::string::toFloat(getArgVal("--build-bounce", "0.7"));
		settings.mode = voxelrender::buildview::parseBuildMode(
			getArgVal("--build-mode", voxelrender::buildview::BuildModeArgs[(int)voxelrender::buildview::DefaultMode]));
		if (!volumeBuildVideo(infile, _outfile, settings)) {
			Log::error("Failed to create build video %s", _outfile.c_str());
			return app::AppState::Cleanup;
		}
		requestQuit();
		return state;
	}
	if (hasArg("--build-seconds") || hasArg("--build-bounce") || hasArg("--build-mode")) {
		Log::warn("--build-seconds, --build-bounce and --build-mode only apply when --build is set");
	}

	voxelformat::ThumbnailContext ctx;
	ctx.outputSize = math::Vec2i(outputSize);
	ctx.useSceneCamera = hasArg("--use-scene-camera");
	ctx.distance = core::string::toFloat(getArgVal("--distance", "-1.0"));
	ctx.cameraMode = getArgVal("--camera-mode", "free");
	ctx.useWorldPosition = hasArg("--position");
	if (ctx.useWorldPosition) {
		const core::String &pos = getArgVal("--position");
		core::string::parseVec3(pos, math::value_ptr(ctx.worldPosition), ":");
		Log::debug("Use position %f:%f:%f", ctx.worldPosition.x, ctx.worldPosition.y, ctx.worldPosition.z);
	}
	if (hasArg("--angles")) {
		const core::String &anglesStr = getArgVal("--angles");
		math::Vec3f angles(0.0f);
		core::string::parseVec3(anglesStr, math::value_ptr(angles), ":");
		ctx.pitch = math::radians(angles.x);
		ctx.yaw = math::radians(angles.y);
		ctx.roll = math::radians(angles.z);
		Log::info("Use euler angles %f:%f:%f", angles.x, angles.y, angles.z);
	}
	if (hasArg("--sunelevation")) {
		ctx.sunElevation = core::string::toFloat(getArgVal("--sunelevation"));
	}
	if (hasArg("--sunazimuth")) {
		ctx.sunAzimuth = core::string::toFloat(getArgVal("--sunazimuth"));
	}
	ctx.shadow = core::getVar(cfg::ClientShadowMap)->boolVal();

	const bool pathTracer = hasArg("--pathtracer");
	voxelpathtracer::PathTracerQuality quality = voxelpathtracer::PathTracerQuality::Default;
	const core::String qualityName =
		getArgVal("--quality", voxelpathtracer::PathTracerQualityArgs[(int)voxelpathtracer::PathTracerQuality::Default]);
	if (!voxelpathtracer::pathTracerQualityFromName(qualityName, quality)) {
		Log::warn("Unknown pathtracer quality '%s', using default", qualityName.c_str());
		quality = voxelpathtracer::PathTracerQuality::Default;
	}
	const int samples = hasArg("--samples") ? core::string::toInt(getArgVal("--samples")) : -1;
	if ((hasArg("--quality") || hasArg("--samples")) && !pathTracer) {
		Log::warn("--quality and --samples only apply when --pathtracer is set");
	}

	const int renderTurntableLoops = hasArg("--turntable") ? getArgVal("--turntable", "16").toInt() : 0;
	if (renderTurntableLoops > 0) {
		volumeTurntable(infile, _outfile, ctx, renderTurntableLoops, pathTracer, quality, samples);
	} else {
		const io::ArchivePtr &archive = io::openFilesystemArchive(_filesystem);
		if (!archive) {
			Log::error("Failed to open %s for reading", infile.c_str());
			return app::AppState::Cleanup;
		}
		voxel::FaceNames frontFace = voxel::FaceNames::Max;
		bool isometric2d = false;
		if (hasArg("--image")) {
			const core::String &faceStr = getArgVal("--image", voxel::faceNameString(voxel::FaceNames::Front));
			frontFace = voxel::toFaceNames(faceStr, voxel::FaceNames::Front);
			isometric2d = hasArg("--isometric");
		}
		const core::String &source = getArgVal("--source");
		image::ImagePtr image;
		if (source == "embedded" || (source == "auto" && !pathTracer)) {
			voxelformat::LoadContext loadctx;
			image = voxelformat::loadScreenshot(infile, archive, loadctx);
		}
		if (!image || !image->isLoaded()) {
			if (source == "embedded") {
				Log::error("No embedded screenshot found");
				return app::AppState::InitFailure;
			}
			image = volumeThumbnail(infile, archive, ctx, frontFace, isometric2d, pathTracer, quality, samples);
		}
		if (!saveImage(image)) {
			return app::AppState::InitFailure;
		}
	}

	requestQuit();
	return state;
}

static bool writeAscii(io::WriteStream &stream, const image::ImagePtr &image) {
	static constexpr char ramp[] = " .:-=+*#%@";
	core::String row(image->width(), ' ');
	for (int y = 0; y < image->height(); ++y) {
		for (int x = 0; x < image->width(); ++x) {
			const color::RGBA c = image->colorAt(x, y);
			const float luma = 0.2126f * c.r + 0.7152f * c.g + 0.0722f * c.b;
			row[x] = ramp[(int)math::round(luma * (sizeof(ramp) - 2) / 255.0f)];
		}
		if (!stream.writeLine(row)) {
			return false;
		}
	}
	return true;
}

bool Thumbnailer::saveImage(const image::ImagePtr &image) {
	if (!image || !image->isLoaded()) {
		Log::error("Failed to create thumbnail");
		return false;
	}
	const bool ascii = hasArg("--ascii");
	if (ascii) {
		const core::String &width = getArgVal("--columns");
		const int columns = width.toInt();
		if (!core::string::isInteger(width) || columns < 24 || columns > 200) {
			Log::error("--columns must be an integer between 24 and 200");
			return false;
		}
		// Monospace characters are taller than they are wide.
		const double rows = math::round(0.55 * columns * image->height() / image->width());
		if (rows > INT_MAX / columns / image->components() || !image->resize(columns, core_max(1, (int)rows))) {
			Log::error("Failed to resize thumbnail for ASCII output");
			return false;
		}
	}
	const io::FilePtr &outfile = io::filesystem()->open(_outfile, io::FileMode::SysWrite);
	io::FileStream outStream(outfile);
	if (!outStream.valid()) {
		Log::error("Failed to open %s for writing", _outfile.c_str());
		return false;
	}
	const bool written = ascii ? writeAscii(outStream, image) : image->writePNG(outStream);
	if (!written) {
		Log::error("Failed to write thumbnail %s", _outfile.c_str());
		return false;
	}
	Log::info("Wrote thumbnail %s", _outfile.c_str());
	return true;
}

app::AppState Thumbnailer::onCleanup() {
	return Super::onCleanup();
}

#ifndef WINDOWS_THUMBNAILER_DLL
#include "core/sdl/SDLConsoleMain.h"

int main(int argc, char *argv[]) {
	const io::FilesystemPtr &filesystem = core::make_shared<io::Filesystem>();
	const core::TimeProviderPtr &timeProvider = core::make_shared<core::TimeProvider>();
	Thumbnailer app(filesystem, timeProvider);
	return app.runToCompletion(argc, argv);
}
#endif
