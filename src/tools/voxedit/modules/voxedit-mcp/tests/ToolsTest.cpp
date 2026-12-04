/**
 * @file
 */

#include "app/tests/AbstractTest.h"
#include "core/StringUtil.h"
#include "core/TimeProvider.h"
#include "core/Var.h"
#include "image/Image.h"
#include "json/JSON.h"
#include "color/RGBA.h"
#include "voxel/RawVolume.h"
#include "voxedit-mcp/AnimationAddTool.h"
#include "voxedit-mcp/AnimationSetTool.h"
#include "voxedit-mcp/CommandTool.h"
#include "voxedit-mcp/ExtrudeBrushTool.h"
#include "voxedit-mcp/FindColorTool.h"
#include "voxedit-mcp/GetPaletteTool.h"
#include "voxedit-mcp/GetSceneStateTool.h"
#include "voxedit-mcp/GetVoxelsTool.h"
#include "voxedit-mcp/HistogramTool.h"
#include "voxedit-mcp/LineBrushTool.h"
#include "voxedit-mcp/MementoCanRedoTool.h"
#include "voxedit-mcp/MementoCanUndoTool.h"
#include "voxedit-mcp/MementoRedoTool.h"
#include "voxedit-mcp/MementoUndoTool.h"
#include "voxedit-mcp/NodeAddKeyframeTool.h"
#include "voxedit-mcp/NodeAddModelTool.h"
#include "voxedit-mcp/NodeMoveTool.h"
#include "voxedit-mcp/NodeRemoveTool.h"
#include "voxedit-mcp/NodeRenameTool.h"
#include "voxedit-mcp/NodeSetPropertiesTool.h"
#include "voxedit-mcp/PaintBrushTool.h"
#include "voxedit-mcp/PlaceVoxelsTool.h"
#include "voxedit-mcp/DrawShapeTool.h"
#include "voxedit-mcp/DrawSlicesTool.h"
#include "voxedit-mcp/MirrorTool.h"
#include "voxedit-mcp/RecolorTool.h"
#include "voxedit-mcp/ResizeVolumeTool.h"
#include "voxedit-mcp/SetPaletteColorTool.h"
#include "voxedit-mcp/ShiftVoxelsTool.h"
#include "voxedit-mcp/PlaneBrushTool.h"
#include "voxedit-mcp/ScriptApiTool.h"
#include "voxedit-mcp/ScriptCreateTool.h"
#include "voxedit-mcp/ScreenshotTool.h"
#include "voxedit-mcp/SculptBrushTool.h"
#include "voxedit-mcp/SelectBrushTool.h"
#include "voxedit-mcp/ShapeBrushTool.h"
#include "voxedit-mcp/ToolRegistry.h"
#include "voxedit-mcp/TransformBrushTool.h"
#include "voxedit-util/Config.h"
#include "voxedit-util/ISceneRenderer.h"
#include "voxedit-util/SceneManager.h"
#include "voxedit-util/modifier/IModifierRenderer.h"
#include "voxedit-util/modifier/Modifier.h"
#include "voxedit-util/modifier/brush/ShapeBrush.h"

namespace voxedit {

namespace {

struct ImageResultCapture {
	core::String pngBase64;
	core::String mimeType;
	core::String text;
	bool called = false;
	bool isError = false;

	static bool capture(const json::Json &, const core::String &pngBase64, const core::String &mimeType,
						const core::String &text, bool isError) {
		ImageResultCapture *self = _instance;
		self->called = true;
		self->pngBase64 = pngBase64;
		self->mimeType = mimeType;
		self->text = text;
		self->isError = isError;
		return !isError;
	}

	static bool textFallback(const json::Json &, const core::String &text, bool isError) {
		ImageResultCapture *self = _instance;
		self->called = true;
		self->text = text;
		self->isError = isError;
		return !isError;
	}

	static ImageResultCapture *_instance;
};

ImageResultCapture *ImageResultCapture::_instance = nullptr;

} // namespace

class ToolsTest : public app::AbstractTest {
private:
	using Super = app::AbstractTest;

protected:
	SceneManagerPtr _sceneMgr;

	void TearDown() override {
		if (_sceneMgr) {
			_sceneMgr->shutdown();
			_sceneMgr.release();
		}
		Super::TearDown();
	}

	void SetUp() override {
		Super::SetUp();
		const auto timeProvider = core::make_shared<core::TimeProvider>();
		const auto sceneRenderer = core::make_shared<ISceneRenderer>();
		const auto modifierRenderer = core::make_shared<IModifierRenderer>();
		_sceneMgr =
			core::make_shared<SceneManager>(timeProvider, _testApp->filesystem(), sceneRenderer, modifierRenderer);
		const core::VarDef uILastDirectory(cfg::UILastDirectory, "", "Last Directory",
										   "The last directory used in the UI", core::CV_NOPERSIST);
		core::Var::registerVar(uILastDirectory);
		const core::VarDef clientMouseRotationSpeed(cfg::ClientMouseRotationSpeed, 0.01f, "Mouse Rotation Speed",
													"The speed at which the camera rotates with the mouse",
													core::CV_NONE);
		core::Var::registerVar(clientMouseRotationSpeed);
		const core::VarDef clientCameraZoomSpeed(cfg::ClientCameraZoomSpeed, 0.1f, "Camera Zoom Speed",
												 "The speed at which the camera zooms", core::CV_NONE);
		core::Var::registerVar(clientCameraZoomSpeed);
		_sceneMgr->construct();
		ASSERT_TRUE(_sceneMgr->init());
		ASSERT_TRUE(_sceneMgr->newScene(true, "screenshot-test", voxel::Region{0, 7}));
	}
};

TEST_F(ToolsTest, screenshotToolOrthographicAndIsometric) {
	scenegraph::SceneGraphNode *node = _sceneMgr->sceneGraphModelNodeByUUID(_sceneMgr->activeNodeUUID());
	ASSERT_NE(nullptr, node);
	voxel::RawVolume *volume = node->volume();
	ASSERT_NE(nullptr, volume);
	ASSERT_TRUE(volume->setVoxel(2, 2, 2, voxel::createVoxel(voxel::VoxelType::Generic, 1)));
	ASSERT_TRUE(volume->setVoxel(3, 2, 2, voxel::createVoxel(voxel::VoxelType::Generic, 2)));
	ASSERT_TRUE(volume->setVoxel(2, 3, 2, voxel::createVoxel(voxel::VoxelType::Generic, 3)));

	ScreenshotTool tool;
	ImageResultCapture capture;
	ImageResultCapture::_instance = &capture;

	ToolContext ctx;
	ctx.sceneMgr = _sceneMgr.get();
	ctx.result = ImageResultCapture::textFallback;
	ctx.resultImage = ImageResultCapture::capture;

	json::Json args = json::Json::object();
	args.set("nodeUUID", node->uuid().str().c_str());
	args.set("face", "front");
	ASSERT_TRUE(tool.execute(json::Json::parse("1"), args, ctx));
	ASSERT_TRUE(capture.called);
	ASSERT_FALSE(capture.isError);
	EXPECT_EQ("image/png", capture.mimeType);
	EXPECT_FALSE(capture.pngBase64.empty());
	EXPECT_TRUE(core::string::startsWith(capture.pngBase64, "iVBORw0KGgo"));
	EXPECT_TRUE(capture.text.contains("orthographic"));

	capture = ImageResultCapture{};
	ImageResultCapture::_instance = &capture;
	args.set("isometric", true);
	ASSERT_TRUE(tool.execute(json::Json::parse("2"), args, ctx));
	ASSERT_TRUE(capture.called);
	ASSERT_FALSE(capture.isError);
	EXPECT_EQ("image/png", capture.mimeType);
	EXPECT_FALSE(capture.pngBase64.empty());
	EXPECT_TRUE(core::string::startsWith(capture.pngBase64, "iVBORw0KGgo"));
	EXPECT_TRUE(capture.text.contains("isometric"));

	ImageResultCapture::_instance = nullptr;
}

TEST_F(ToolsTest, screenshotToolLargeUpscale) {
	scenegraph::SceneGraphNode *node = _sceneMgr->sceneGraphModelNodeByUUID(_sceneMgr->activeNodeUUID());
	ASSERT_NE(nullptr, node);
	voxel::RawVolume *volume = node->volume();
	ASSERT_NE(nullptr, volume);
	ASSERT_TRUE(volume->setVoxel(2, 2, 2, voxel::createVoxel(voxel::VoxelType::Generic, 1)));

	ScreenshotTool tool;
	ImageResultCapture capture;
	ImageResultCapture::_instance = &capture;

	ToolContext ctx;
	ctx.sceneMgr = _sceneMgr.get();
	ctx.result = ImageResultCapture::textFallback;
	ctx.resultImage = ImageResultCapture::capture;

	json::Json args = json::Json::object();
	args.set("nodeUUID", node->uuid().str().c_str());
	args.set("face", "front");
	args.set("width", 1000);
	args.set("height", 560);
	args.set("depthFactor", 0.2);
	args.set("bgR", 230);
	args.set("bgG", 230);
	args.set("bgB", 230);
	args.set("bgA", 255);
	ASSERT_TRUE(tool.execute(json::Json::parse("1"), args, ctx));
	ASSERT_TRUE(capture.called);
	ASSERT_FALSE(capture.isError);
	EXPECT_FALSE(capture.pngBase64.empty());
	EXPECT_TRUE(capture.text.contains("1000x560"));
	// Upscaled flat-ish PNG should stay well under a few MB of base64
	EXPECT_LT(capture.pngBase64.size(), 4u * 1024u * 1024u);

	ImageResultCapture::_instance = nullptr;
}

TEST_F(ToolsTest, screenshotToolMergedScene) {
	scenegraph::SceneGraphNode *node = _sceneMgr->sceneGraphModelNodeByUUID(_sceneMgr->activeNodeUUID());
	ASSERT_NE(nullptr, node);
	ASSERT_TRUE(node->volume()->setVoxel(1, 1, 1, voxel::createVoxel(voxel::VoxelType::Generic, 1)));

	ScreenshotTool tool;
	ImageResultCapture capture;
	ImageResultCapture::_instance = &capture;

	ToolContext ctx;
	ctx.sceneMgr = _sceneMgr.get();
	ctx.result = ImageResultCapture::textFallback;
	ctx.resultImage = ImageResultCapture::capture;

	json::Json args = json::Json::object();
	args.set("face", "left");
	args.set("width", 32);
	args.set("height", 32);
	ASSERT_TRUE(tool.execute(json::Json::parse("1"), args, ctx));
	ASSERT_TRUE(capture.called);
	ASSERT_FALSE(capture.isError);
	EXPECT_TRUE(capture.text.contains("merged scene"));
	EXPECT_TRUE(core::string::startsWith(capture.pngBase64, "iVBORw0KGgo"));

	ImageResultCapture::_instance = nullptr;
}

namespace {

struct TextResultCapture {
	core::String text;
	bool called = false;
	bool isError = false;

	static bool capture(const json::Json &, const core::String &text, bool isError) {
		TextResultCapture *self = _instance;
		self->called = true;
		self->text = text;
		self->isError = isError;
		return !isError;
	}

	static TextResultCapture *_instance;
};

TextResultCapture *TextResultCapture::_instance = nullptr;

} // namespace

TEST_F(ToolsTest, getSceneStateToolDetailPresets) {
	scenegraph::SceneGraphNode *node = _sceneMgr->sceneGraphModelNodeByUUID(_sceneMgr->activeNodeUUID());
	ASSERT_NE(nullptr, node);
	ASSERT_TRUE(node->volume()->setVoxel(1, 1, 1, voxel::createVoxel(voxel::VoxelType::Generic, 1)));

	GetSceneStateTool tool;
	TextResultCapture capture;
	TextResultCapture::_instance = &capture;

	ToolContext ctx;
	ctx.sceneMgr = _sceneMgr.get();
	ctx.result = TextResultCapture::capture;

	json::Json args = json::Json::object();
	ASSERT_TRUE(tool.execute(json::Json::parse("1"), args, ctx));
	ASSERT_TRUE(capture.called);
	ASSERT_FALSE(capture.isError);
	EXPECT_NE(capture.text.find("\"volume\""), core::String::npos);
	EXPECT_NE(capture.text.find("\"voxel_count\""), core::String::npos);
	EXPECT_EQ(capture.text.find("\"palette\""), core::String::npos);
	EXPECT_EQ(capture.text.find("\"animations\""), core::String::npos);
	EXPECT_EQ(capture.text.find("\"mesh\""), core::String::npos);
	const size_t summarySize = capture.text.size();

	capture = TextResultCapture{};
	TextResultCapture::_instance = &capture;
	args.set("detail", "structure");
	ASSERT_TRUE(tool.execute(json::Json::parse("2"), args, ctx));
	ASSERT_TRUE(capture.called);
	ASSERT_FALSE(capture.isError);
	EXPECT_NE(capture.text.find("\"volume\""), core::String::npos);
	EXPECT_NE(capture.text.find("\"animations\""), core::String::npos);
	EXPECT_NE(capture.text.find("\"keyframes\""), core::String::npos);
	EXPECT_EQ(capture.text.find("\"palette\""), core::String::npos);
	EXPECT_GT(capture.text.size(), summarySize);

	capture = TextResultCapture{};
	TextResultCapture::_instance = &capture;
	args.set("detail", "full");
	ASSERT_TRUE(tool.execute(json::Json::parse("3"), args, ctx));
	ASSERT_TRUE(capture.called);
	ASSERT_FALSE(capture.isError);
	EXPECT_NE(capture.text.find("\"palette\""), core::String::npos);
	EXPECT_NE(capture.text.find("\"animations\""), core::String::npos);
	EXPECT_GT(capture.text.size(), summarySize);

	capture = TextResultCapture{};
	TextResultCapture::_instance = &capture;
	args.set("detail", "structure");
	args.set("skipinfo", "animations");
	ASSERT_TRUE(tool.execute(json::Json::parse("4"), args, ctx));
	ASSERT_TRUE(capture.called);
	ASSERT_FALSE(capture.isError);
	EXPECT_EQ(capture.text.find("\"animations\""), core::String::npos);
	EXPECT_NE(capture.text.find("\"volume\""), core::String::npos);

	capture = TextResultCapture{};
	TextResultCapture::_instance = &capture;
	args = json::Json::object();
	args.set("detail", "bogus");
	ASSERT_FALSE(tool.execute(json::Json::parse("5"), args, ctx));
	ASSERT_TRUE(capture.called);
	ASSERT_TRUE(capture.isError);

	TextResultCapture::_instance = nullptr;
}

static void assertValidMcpToolSchema(const json::Json &tool) {
	ASSERT_TRUE(tool.isObject()) << tool.dump();
	ASSERT_TRUE(tool.contains("name")) << tool.dump();
	ASSERT_TRUE(tool.get("name").isString()) << tool.dump();
	ASSERT_TRUE(tool.contains("description")) << tool.dump();
	ASSERT_TRUE(tool.contains("inputSchema")) << tool.get("name").str().c_str() << " missing inputSchema";
	const json::Json schema = tool.get("inputSchema");
	ASSERT_TRUE(schema.isObject()) << tool.get("name").str().c_str();
	ASSERT_EQ("object", schema.strVal("type", "")) << tool.get("name").str().c_str();
	ASSERT_TRUE(schema.contains("properties")) << tool.get("name").str().c_str() << " missing properties";
	ASSERT_TRUE(schema.get("properties").isObject()) << tool.get("name").str().c_str();
	if (schema.contains("required")) {
		ASSERT_TRUE(schema.get("required").isArray()) << tool.get("name").str().c_str();
		for (const auto &req : schema.get("required")) {
			ASSERT_TRUE(req.isString()) << tool.get("name").str().c_str();
			ASSERT_TRUE(schema.get("properties").contains(req.cStr()))
				<< tool.get("name").str().c_str() << " required '" << req.cStr() << "' missing from properties";
		}
	}
}

TEST_F(ToolsTest, registeredToolsHaveValidMcpInputSchemas) {
	ToolRegistry registry;
	registry.registerTool(new AnimationAddTool());
	registry.registerTool(new AnimationSetTool());
	registry.registerTool(new FindColorTool());
	registry.registerTool(new GetPaletteTool());
	registry.registerTool(new GetSceneStateTool());
	registry.registerTool(new GetVoxelsTool());
	registry.registerTool(new HistogramTool());
	registry.registerTool(new ScreenshotTool());
	registry.registerTool(new MementoCanRedoTool());
	registry.registerTool(new MementoCanUndoTool());
	registry.registerTool(new MementoRedoTool());
	registry.registerTool(new MementoUndoTool());
	registry.registerTool(new NodeAddKeyframeTool());
	registry.registerTool(new NodeAddModelTool());
	registry.registerTool(new NodeMoveTool());
	registry.registerTool(new NodeRemoveTool());
	registry.registerTool(new NodeRenameTool());
	registry.registerTool(new NodeSetPropertiesTool());
	registry.registerTool(new PlaceVoxelsTool());
	registry.registerTool(new DrawSlicesTool());
	registry.registerTool(new DrawShapeTool());
	registry.registerTool(new RecolorTool());
	registry.registerTool(new MirrorTool());
	registry.registerTool(new ShiftVoxelsTool());
	registry.registerTool(new SetPaletteColorTool());
	registry.registerTool(new ResizeVolumeTool());
	registry.registerTool(new ScriptApiTool());
	registry.registerTool(new ScriptCreateTool());
	registry.registerTool(new ShapeBrushTool());
	registry.registerTool(new PaintBrushTool());
	registry.registerTool(new LineBrushTool());
	registry.registerTool(new SelectBrushTool());
	registry.registerTool(new PlaneBrushTool());
	registry.registerTool(new SculptBrushTool());
	registry.registerTool(new TransformBrushTool());
	registry.registerTool(new ExtrudeBrushTool());
	registry.registerTool(new CommandTool());
	registry.registerTool(new CommandListTool());

	json::Json tools = json::Json::array();
	registry.addRegisteredTools(tools);
	ASSERT_GT(tools.size(), 0);
	core::String previousName;
	for (const auto &tool : tools) {
		assertValidMcpToolSchema(tool);
		const core::String name = tool.get("name").str();
		if (!previousName.empty()) {
			EXPECT_TRUE(previousName < name) << "tools/list must be sorted: " << previousName.c_str() << " before "
											 << name.c_str();
		}
		previousName = name;
	}
}

TEST_F(ToolsTest, brushRequestPreservesActiveToolAndSettings) {
	auto &modifier = _sceneMgr->modifier();
	modifier.setTool("paint");
	modifier.shapeBrush().setRadius(5);
	auto *node = _sceneMgr->sceneGraphModelNodeByUUID(_sceneMgr->activeNodeUUID());
	ASSERT_NE(nullptr, node);
	ShapeBrushTool tool;
	TextResultCapture capture;
	TextResultCapture::_instance = &capture;
	ToolContext ctx;
	ctx.sceneMgr = _sceneMgr.get();
	ctx.result = TextResultCapture::capture;
	json::Json args = json::Json::parse(
		"{\"region\":{\"minX\":1,\"minY\":1,\"minZ\":1,\"maxX\":2,\"maxY\":2,\"maxZ\":2},\"colorIndex\":1}");
	args.set("nodeUUID", node->uuid().str().c_str());
	ASSERT_TRUE(tool.execute(json::Json::parse("1"), args, ctx));
	ASSERT_FALSE(capture.isError);
	EXPECT_EQ(core::String("paint"), modifier.toolId());
	EXPECT_EQ(5, modifier.shapeBrush().radius());
	EXPECT_EQ(1, node->volume()->voxel(1, 1, 1).getColor());
	EXPECT_EQ(1, node->volume()->voxel(2, 2, 2).getColor());
	ASSERT_TRUE(_sceneMgr->undo());
	EXPECT_TRUE(voxel::isAir(_sceneMgr->volume(node->uuid())->voxel(1, 1, 1).getMaterial()));
}

static ToolContext textContext(SceneManager *sceneMgr, TextResultCapture &capture) {
	TextResultCapture::_instance = &capture;
	ToolContext ctx;
	ctx.sceneMgr = sceneMgr;
	ctx.result = TextResultCapture::capture;
	return ctx;
}

TEST_F(ToolsTest, reportsToolErrorsWithoutTreatingToolAsUnknown) {
	ToolRegistry registry;
	registry.registerTool(new CommandTool());
	TextResultCapture capture;
	ToolContext ctx = textContext(_sceneMgr.get(), capture);
	const json::Json id = json::Json::parse("1");
	const json::Json args = json::Json::object();
	EXPECT_TRUE(registry.call("voxedit_cmd", id, args, ctx));
	EXPECT_TRUE(capture.called);
	EXPECT_TRUE(capture.isError);
	EXPECT_EQ("Missing required parameter 'command'", capture.text);

	capture.called = false;
	EXPECT_FALSE(registry.call("unknown_tool", id, args, ctx));
	EXPECT_FALSE(capture.called);
}

TEST_F(ToolsTest, drawSlicesAndShape) {
	scenegraph::SceneGraphNode *node = _sceneMgr->sceneGraphModelNodeByUUID(_sceneMgr->activeNodeUUID());
	ASSERT_NE(nullptr, node);

	DrawSlicesTool slices;
	TextResultCapture capture;
	ToolContext ctx = textContext(_sceneMgr.get(), capture);
	json::Json args = json::Json::parse(
		"{\"origin\":[0,0,0],\"plane\":\"xz\",\"slices\":[[\"#.\"],[\".#\"]],\"legend\":{\"#\":\"#ff0000\"}}");
	ASSERT_TRUE(args.isValid());
	ASSERT_TRUE(slices.execute(json::Json::parse("1"), args, ctx));
	ASSERT_FALSE(capture.isError) << capture.text.c_str();

	int red = -1;
	const palette::Palette &palette = node->palette();
	for (int i = 0; i < palette.colorCount(); ++i) {
		if (palette.color((uint8_t)i) == color::RGBA(255, 0, 0, 255)) {
			red = i;
		}
	}
	ASSERT_GE(red, 0);
	EXPECT_EQ(red, node->volume()->voxel(0, 0, 0).getColor());
	EXPECT_TRUE(voxel::isAir(node->volume()->voxel(1, 0, 0).getMaterial()));
	EXPECT_TRUE(voxel::isAir(node->volume()->voxel(0, 1, 0).getMaterial()));
	EXPECT_EQ(red, node->volume()->voxel(1, 1, 0).getColor());

	DrawShapeTool shape;
	capture = TextResultCapture{};
	ctx = textContext(_sceneMgr.get(), capture);
	args = json::Json::parse("{\"shape\":\"box\",\"from\":[1,1,1],\"to\":[3,3,3],\"color\":1,\"hollow\":true}");
	ASSERT_TRUE(shape.execute(json::Json::parse("2"), args, ctx));
	ASSERT_FALSE(capture.isError) << capture.text.c_str();
	EXPECT_FALSE(voxel::isAir(node->volume()->voxel(1, 1, 1).getMaterial()));
	EXPECT_EQ(1, node->volume()->voxel(1, 1, 1).getColor());
	EXPECT_TRUE(voxel::isAir(node->volume()->voxel(2, 2, 2).getMaterial()));

	ASSERT_TRUE(_sceneMgr->undo());
	EXPECT_TRUE(voxel::isAir(node->volume()->voxel(1, 1, 1).getMaterial()));
	EXPECT_EQ(red, node->volume()->voxel(0, 0, 0).getColor());
}

TEST_F(ToolsTest, mirrorShiftRecolorAndPalette) {
	scenegraph::SceneGraphNode *node = _sceneMgr->sceneGraphModelNodeByUUID(_sceneMgr->activeNodeUUID());
	ASSERT_NE(nullptr, node);
	voxel::RawVolume *volume = node->volume();
	ASSERT_TRUE(volume->setVoxel(5, 1, 1, voxel::createVoxel(voxel::VoxelType::Generic, 1)));
	ASSERT_TRUE(volume->setVoxel(1, 1, 1, voxel::createVoxel(voxel::VoxelType::Generic, 2)));

	MirrorTool mirror;
	TextResultCapture capture;
	ToolContext ctx = textContext(_sceneMgr.get(), capture);
	json::Json args = json::Json::parse("{\"axis\":\"x\"}");
	ASSERT_TRUE(mirror.execute(json::Json::parse("1"), args, ctx));
	ASSERT_FALSE(capture.isError) << capture.text.c_str();
	EXPECT_EQ(1, volume->voxel(5, 1, 1).getColor());
	EXPECT_EQ(1, volume->voxel(2, 1, 1).getColor());
	EXPECT_TRUE(voxel::isAir(volume->voxel(1, 1, 1).getMaterial()));

	ShiftVoxelsTool shift;
	capture = TextResultCapture{};
	ctx = textContext(_sceneMgr.get(), capture);
	args = json::Json::parse("{\"offset\":[1,0,0]}");
	ASSERT_TRUE(shift.execute(json::Json::parse("2"), args, ctx));
	ASSERT_FALSE(capture.isError) << capture.text.c_str();
	EXPECT_TRUE(voxel::isAir(volume->voxel(5, 1, 1).getMaterial()));
	EXPECT_EQ(1, volume->voxel(6, 1, 1).getColor());

	RecolorTool recolor;
	capture = TextResultCapture{};
	ctx = textContext(_sceneMgr.get(), capture);
	args = json::Json::parse("{\"fromColor\":1,\"toColor\":\"#010203\"}");
	ASSERT_TRUE(recolor.execute(json::Json::parse("3"), args, ctx));
	ASSERT_FALSE(capture.isError) << capture.text.c_str();
	const uint8_t painted = volume->voxel(6, 1, 1).getColor();
	EXPECT_EQ(color::RGBA(1, 2, 3, 255), node->palette().color(painted));

	SetPaletteColorTool setColor;
	capture = TextResultCapture{};
	ctx = textContext(_sceneMgr.get(), capture);
	args = json::Json::parse("{\"index\":2,\"color\":\"#112233\"}");
	ASSERT_TRUE(setColor.execute(json::Json::parse("4"), args, ctx));
	ASSERT_FALSE(capture.isError) << capture.text.c_str();
	EXPECT_EQ(color::RGBA(17, 34, 51, 255), node->palette().color(2));

	PlaceVoxelsTool place;
	capture = TextResultCapture{};
	ctx = textContext(_sceneMgr.get(), capture);
	args = json::Json::parse("{\"voxels\":[[0,0,0,\"#00ff00\"]]}");
	ASSERT_TRUE(place.execute(json::Json::parse("5"), args, ctx));
	ASSERT_FALSE(capture.isError) << capture.text.c_str();
	const uint8_t green = volume->voxel(0, 0, 0).getColor();
	EXPECT_EQ(color::RGBA(0, 255, 0, 255), node->palette().color(green));
}

TEST_F(ToolsTest, placeVoxelSlotZeroAndEraseWithMinusOne) {
	scenegraph::SceneGraphNode *node = _sceneMgr->sceneGraphModelNodeByUUID(_sceneMgr->activeNodeUUID());
	ASSERT_NE(nullptr, node);

	SetPaletteColorTool setColor;
	TextResultCapture capture;
	ToolContext ctx = textContext(_sceneMgr.get(), capture);
	json::Json args = json::Json::parse("{\"index\":0,\"color\":\"#010203\"}");
	ASSERT_TRUE(setColor.execute(json::Json::parse("1"), args, ctx));
	ASSERT_FALSE(capture.isError) << capture.text.c_str();

	PlaceVoxelsTool place;
	capture = TextResultCapture{};
	ctx = textContext(_sceneMgr.get(), capture);
	args = json::Json::parse("{\"voxels\":[[2,2,2,0]]}");
	ASSERT_TRUE(place.execute(json::Json::parse("2"), args, ctx));
	ASSERT_FALSE(capture.isError) << capture.text.c_str();
	EXPECT_FALSE(voxel::isAir(node->volume()->voxel(2, 2, 2).getMaterial()));
	EXPECT_EQ(0, node->volume()->voxel(2, 2, 2).getColor());

	capture = TextResultCapture{};
	ctx = textContext(_sceneMgr.get(), capture);
	args = json::Json::parse("{\"voxels\":[[2,2,2,-1]]}");
	ASSERT_TRUE(place.execute(json::Json::parse("3"), args, ctx));
	ASSERT_FALSE(capture.isError) << capture.text.c_str();
	EXPECT_TRUE(voxel::isAir(node->volume()->voxel(2, 2, 2).getMaterial()));
}

TEST_F(ToolsTest, resizeVolumeSizeAndFit) {
	scenegraph::SceneGraphNode *node = _sceneMgr->sceneGraphModelNodeByUUID(_sceneMgr->activeNodeUUID());
	ASSERT_NE(nullptr, node);
	ASSERT_TRUE(node->volume()->setVoxel(2, 2, 2, voxel::createVoxel(voxel::VoxelType::Generic, 1)));

	ResizeVolumeTool tool;
	TextResultCapture capture;
	ToolContext ctx = textContext(_sceneMgr.get(), capture);
	json::Json args = json::Json::parse("{\"fit\":true,\"padding\":1}");
	ASSERT_TRUE(tool.execute(json::Json::parse("1"), args, ctx));
	ASSERT_FALSE(capture.isError) << capture.text.c_str();
	const voxel::RawVolume *fitted = _sceneMgr->volume(node->uuid());
	ASSERT_NE(nullptr, fitted);
	EXPECT_EQ(1, fitted->region().getLowerCorner().x);
	EXPECT_EQ(1, fitted->region().getLowerCorner().y);
	EXPECT_EQ(1, fitted->region().getLowerCorner().z);
	EXPECT_EQ(3, fitted->region().getUpperCorner().x);
	EXPECT_EQ(3, fitted->region().getUpperCorner().y);
	EXPECT_EQ(3, fitted->region().getUpperCorner().z);
	EXPECT_EQ(1, fitted->voxel(2, 2, 2).getColor());

	capture = TextResultCapture{};
	ctx = textContext(_sceneMgr.get(), capture);
	args = json::Json::parse("{\"size\":[4,4,4]}");
	ASSERT_TRUE(tool.execute(json::Json::parse("2"), args, ctx));
	ASSERT_FALSE(capture.isError) << capture.text.c_str();
	const voxel::RawVolume *resized = _sceneMgr->volume(node->uuid());
	ASSERT_NE(nullptr, resized);
	EXPECT_EQ(1, resized->region().getLowerCorner().x);
	EXPECT_EQ(1, resized->region().getLowerCorner().y);
	EXPECT_EQ(1, resized->region().getLowerCorner().z);
	EXPECT_EQ(4, resized->region().getUpperCorner().x);
	EXPECT_EQ(4, resized->region().getUpperCorner().y);
	EXPECT_EQ(4, resized->region().getUpperCorner().z);
}

TEST_F(ToolsTest, screenshotToolSheet) {
	scenegraph::SceneGraphNode *node = _sceneMgr->sceneGraphModelNodeByUUID(_sceneMgr->activeNodeUUID());
	ASSERT_NE(nullptr, node);
	ASSERT_TRUE(node->volume()->setVoxel(2, 2, 2, voxel::createVoxel(voxel::VoxelType::Generic, 1)));

	ScreenshotTool tool;
	ImageResultCapture capture;
	ImageResultCapture::_instance = &capture;
	ToolContext ctx;
	ctx.sceneMgr = _sceneMgr.get();
	ctx.result = ImageResultCapture::textFallback;
	ctx.resultImage = ImageResultCapture::capture;

	json::Json args = json::Json::object();
	args.set("nodeUUID", node->uuid().str().c_str());
	args.set("view", "sheet");
	args.set("size", 192);
	ASSERT_TRUE(tool.execute(json::Json::parse("1"), args, ctx));
	ASSERT_TRUE(capture.called);
	ASSERT_FALSE(capture.isError);
	EXPECT_EQ("image/png", capture.mimeType);
	EXPECT_TRUE(core::string::startsWith(capture.pngBase64, "iVBORw0KGgo"));
	EXPECT_TRUE(capture.text.contains("sheet"));
	EXPECT_TRUE(capture.text.contains("front"));
	ImageResultCapture::_instance = nullptr;
}

} // namespace voxedit
