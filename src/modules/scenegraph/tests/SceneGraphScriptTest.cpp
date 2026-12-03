/**
 * @file
 */

#include "app/tests/AbstractTest.h"
#include "io/FormatDescription.h"
#include "io/Filesystem.h"
#include "palette/Palette.h"
#include "scenegraph/SceneGraph.h"
#include "scenegraph/SceneGraphLUA.h"
#include "scenegraph/SceneGraphNode.h"
#include "scenegraph/SceneGraphUtil.h"
#include "scenegraph/ScenePlay.h"
#include "voxel/RawVolume.h"
#include "voxel/Voxel.h"

namespace scenegraph {

class SceneGraphScriptTest : public app::AbstractTest {
protected:
	int addModelNode(SceneGraph &sceneGraph, const char *name = "model") {
		SceneGraphNode node(SceneGraphNodeType::Model);
		node.setName(name);
		node.createVolume(voxel::Region(0, 0, 0, 3, 3, 3));
		palette::Palette pal;
		pal.setSize(8);
		pal.setColor(1, color::RGBA(255, 0, 0, 255));
		pal.setColor(2, color::RGBA(0, 255, 0, 255));
		pal.setColor(3, color::RGBA(0, 0, 255, 255));
		pal.setColor(4, color::RGBA(255, 255, 0, 255));
		node.setPalette(pal);
		return sceneGraph.emplace(core::move(node));
	}

	int addData(SceneGraph &graph, const char *name, const core::String &mime, const core::String &bytes,
				const char *role) {
		SceneGraphNode node(SceneGraphNodeType::Data);
		node.setName(name);
		node.setProperty("mimetype", mime);
		node.setProperty("role", role);
		if (!node.setBlobData(bytes.c_str(), bytes.size())) {
			return InvalidNodeId;
		}
		return graph.emplace(core::move(node));
	}
};

TEST_F(SceneGraphScriptTest, testSetGetAndClearScript) {
	SceneGraph sceneGraph;
	EXPECT_FALSE(sceneGraph.hasScript());
	EXPECT_TRUE(sceneGraph.script().empty());

	const core::String src = "function tick(dt, now, frame)\nend\n";
	ASSERT_TRUE(sceneGraph.setScript(src));
	EXPECT_TRUE(sceneGraph.hasScript());
	EXPECT_EQ(src, sceneGraph.script());
	ASSERT_NE(nullptr, sceneGraph.scriptNode());
	EXPECT_TRUE(sceneGraph.scriptNode()->isDataNode());
	EXPECT_EQ(io::format::lua()->mimeType(), sceneGraph.scriptNode()->property("mimetype"));
	EXPECT_FALSE(sceneGraph.root().hasBlobData());

	sceneGraph.clearScript();
	EXPECT_FALSE(sceneGraph.hasScript());
	EXPECT_TRUE(sceneGraph.script().empty());
}

TEST_F(SceneGraphScriptTest, testInstalledLuaModulesLoadWithSceneGraphBindings) {
	ASSERT_TRUE(_testApp->filesystem()->registerPath(core::String("scripts/")));
	lua::LUA lua;
	registerLuaBindings(lua.state());
	ASSERT_TRUE(lua.load(R"(
		for _, name in ipairs({"perlin", "volume", "JSON", "stb_aos", "tree_utils", "url", "util"}) do
			assert(type(require("modules." .. name)) == "table", name)
		end
		local json = require("modules.JSON")
		assert(json:decode(json:encode({ role = "waypoint" })).role == "waypoint")
		assert(type(g_noise.voronoi(1, 2, 3)) == "number")
		assert(type(g_sculpt.erode) == "function" and type(g_font.new) == "function")
		assert(type(g_algorithm.shadow) == "function")
		assert(g_algorithm.genland == nil and g_shape == nil and g_lsystem == nil)
	)")) << lua.error().c_str();
}

TEST_F(SceneGraphScriptTest, testGeneratorNodeHandleDoesNotResolveToReusedId) {
	SceneGraph graph;
	const int original = addModelNode(graph, "original");
	ASSERT_EQ(1, original);
	lua::LUA lua;
	registerLuaBindings(lua.state());
	luaVoxel_setSceneGraph(lua.state(), graph);
	ASSERT_TRUE(lua.load("saved = g_scenegraph.get(1); assert(saved:name() == 'original')")) << lua.error().c_str();

	graph.clear();
	ASSERT_EQ(original, addModelNode(graph, "replacement"));
	ASSERT_TRUE(lua.load(R"(
		local ok, err = pcall(function() return saved:name() end)
		assert(not ok and err:find("Scene node no longer exists", 1, true))
		assert(g_scenegraph.get(1):name() == "replacement")
	)")) << lua.error().c_str();
}

TEST_F(SceneGraphScriptTest, testScenePlayActionDeclarations) {
	const auto actions = parseScenePlayActions(
		" move_left = left\r\ninteract=ctrl+e\ninvalid;command=x\nmove_left=a\nmissing_key\nspare=\n");
	ASSERT_EQ(3u, actions.size());
	EXPECT_EQ("move_left", actions[0].name);
	EXPECT_EQ("left", actions[0].defaultKey);
	EXPECT_EQ("interact", actions[1].name);
	EXPECT_EQ("ctrl+e", actions[1].defaultKey);
	EXPECT_EQ("spare", actions[2].name);
	EXPECT_TRUE(actions[2].defaultKey.empty());
	EXPECT_TRUE(parseScenePlayActions(core::String(4097, 'x')).empty());
}

TEST_F(SceneGraphScriptTest, testScenePlayInput) {
	SceneGraph graph;
	const int nodeId = addModelNode(graph);
	ASSERT_NE(InvalidNodeId, nodeId);
	ASSERT_TRUE(graph.setScript(R"(
		function tick(dt, now, frame)
			assert(not g_input.down("unknown"))
			assert(not g_input.down("action" .. string.char(0)))
			local node = g_scenegraph.getByName("model")
			node:setProperty("held", g_input.down("action") and "yes" or "no")
		end
	)"));
	graph.setScriptEnabled(true);
	ASSERT_TRUE(graph.tick(ScenePlay::Step)) << graph.scriptError().c_str();
	EXPECT_EQ("no", graph.node(nodeId).property("held"));

	ScenePlay play;
	ASSERT_TRUE(play.start(graph, 0));
	play.update(ScenePlay::Step / 2, {"action"}, 100);
	EXPECT_EQ("no", play.scene()->node(nodeId).property("held"));
	play.update(ScenePlay::Step / 2, {"action"}, 100);
	ASSERT_TRUE(play.scene()->scriptError().empty()) << play.scene()->scriptError().c_str();
	EXPECT_EQ("yes", play.scene()->node(nodeId).property("held"));
	play.update(ScenePlay::Step, {}, 100);
	EXPECT_EQ("no", play.scene()->node(nodeId).property("held"));
	EXPECT_EQ("no", graph.node(nodeId).property("held"));
}

TEST_F(SceneGraphScriptTest, testTickPaletteColorCycling) {
	SceneGraph sceneGraph;
	const int nodeId = addModelNode(sceneGraph);
	ASSERT_NE(InvalidNodeId, nodeId);

	const core::String script = R"(
		local step = 0
		function init()
			step = 0
		end
		function tick(dt, now, frame)
			step = step + 1
			local node = g_scenegraph.get(g_scenegraph.nodeIds()[1])
			local pal = node:palette()
			local r0, g0, b0, a0 = pal:rgba(1)
			for i = 1, 3 do
				local r, g, b, a = pal:rgba(i + 1)
				pal:setColor(i, r, g, b, a)
			end
			pal:setColor(4, r0, g0, b0, a0)
		end
	)";
	ASSERT_TRUE(sceneGraph.setScript(script));
	sceneGraph.setScriptEnabled(true);

	ASSERT_TRUE(sceneGraph.tick(0.016, 0.016, 0));
	EXPECT_TRUE(sceneGraph.scriptError().empty());
	const palette::Palette &pal1 = sceneGraph.node(nodeId).palette();
	EXPECT_EQ(color::RGBA(0, 255, 0, 255), pal1.color(1));
	EXPECT_EQ(color::RGBA(0, 0, 255, 255), pal1.color(2));
	EXPECT_EQ(color::RGBA(255, 255, 0, 255), pal1.color(3));
	EXPECT_EQ(color::RGBA(255, 0, 0, 255), pal1.color(4));

	ASSERT_TRUE(sceneGraph.tick(0.016, 0.032, 1));
	EXPECT_EQ(color::RGBA(0, 0, 255, 255), pal1.color(1));
	EXPECT_EQ(color::RGBA(255, 255, 0, 255), pal1.color(2));
	EXPECT_EQ(color::RGBA(255, 0, 0, 255), pal1.color(3));
	EXPECT_EQ(color::RGBA(0, 255, 0, 255), pal1.color(4));
}

TEST_F(SceneGraphScriptTest, testTickModifiesVolumeAndReportsDirtyRegions) {
	SceneGraph sceneGraph;
	const int nodeId = addModelNode(sceneGraph);
	ASSERT_NE(InvalidNodeId, nodeId);

	const core::String script = R"(
		function tick(dt, now, frame)
			local node = g_scenegraph.get(g_scenegraph.nodeIds()[1])
			local vol = node:volume()
			vol:setVoxel(1, 2, 1, 3)
		end
	)";
	ASSERT_TRUE(sceneGraph.setScript(script));
	sceneGraph.setScriptEnabled(true);
	ASSERT_TRUE(sceneGraph.tick(0.016, 0.016, 0));

	EXPECT_EQ(3u, sceneGraph.node(nodeId).volume()->voxel(1, 2, 1).getColor());
	SceneScriptNodeChanges changes;
	ASSERT_TRUE(sceneGraph.scriptChanges().get(nodeId, changes));
	EXPECT_TRUE(changes.volume.containsPoint(math::Vec3i(1, 2, 1)));
	ASSERT_TRUE(sceneGraph.tick(0.016, 0.032, 1));
	EXPECT_TRUE(sceneGraph.scriptChanges().empty());
}

TEST_F(SceneGraphScriptTest, testTickDisabledDoesNotRun) {
	SceneGraph sceneGraph;
	const int nodeId = addModelNode(sceneGraph);
	ASSERT_NE(InvalidNodeId, nodeId);

	const core::String script = R"(
		function tick(dt, now, frame)
			local node = g_scenegraph.get(g_scenegraph.nodeIds()[1])
			node:palette():setColor(1, 10, 20, 30, 255)
		end
	)";
	ASSERT_TRUE(sceneGraph.setScript(script));
	EXPECT_FALSE(sceneGraph.scriptEnabled());
	EXPECT_FALSE(sceneGraph.tick(0.016, 0.016, 0));
	EXPECT_EQ(color::RGBA(255, 0, 0, 255), sceneGraph.node(nodeId).palette().color(1));

	sceneGraph.setScriptEnabled(true);
	ASSERT_TRUE(sceneGraph.tick(0.016, 0.032, 1));
	EXPECT_EQ(color::RGBA(10, 20, 30, 255), sceneGraph.node(nodeId).palette().color(1));
}

TEST_F(SceneGraphScriptTest, testTickErrorAndReload) {
	SceneGraph sceneGraph;
	addModelNode(sceneGraph);

	ASSERT_TRUE(sceneGraph.setScript("function tick(dt, now, frame)\n\terror('boom')\nend\n"));
	sceneGraph.setScriptEnabled(true);
	EXPECT_FALSE(sceneGraph.tick(0.016, 0.016, 0));
	EXPECT_FALSE(sceneGraph.scriptError().empty());
	// Remains stopped until reloaded or replaced
	EXPECT_FALSE(sceneGraph.tick(0.016, 0.032, 1));

	ASSERT_TRUE(sceneGraph.setScript("function tick(dt, now, frame)\nend\n"));
	EXPECT_FALSE(sceneGraph.scriptEnabled());
	EXPECT_FALSE(sceneGraph.tick(0.016, 0.048, 2));
	sceneGraph.setScriptEnabled(true);
	EXPECT_TRUE(sceneGraph.tick(0.016, 0.064, 3));
	EXPECT_TRUE(sceneGraph.scriptError().empty());
}

TEST_F(SceneGraphScriptTest, testTickInstructionLimit) {
	SceneGraph sceneGraph;
	addModelNode(sceneGraph);

	ASSERT_TRUE(sceneGraph.setScript("function tick(dt, now, frame)\n\twhile true do end\nend\n"));
	sceneGraph.setScriptEnabled(true);
	EXPECT_FALSE(sceneGraph.tick(0.016, 0.016, 0));
	EXPECT_FALSE(sceneGraph.scriptError().empty());
}

TEST_F(SceneGraphScriptTest, testTickSandboxed) {
	SceneGraph sceneGraph;
	const int nodeId = addModelNode(sceneGraph);
	ASSERT_NE(InvalidNodeId, nodeId);

	const core::String script = R"(
		function tick(dt, now, frame)
			local node = g_scenegraph.get(g_scenegraph.nodeIds()[1])
			local blocked = (io == nil) and (os == nil) and (debug == nil) and (package == nil)
				and (g_cmd == nil) and (g_http == nil) and (g_io == nil) and (g_sys == nil)
				and (require == nil) and (ioloader == nil) and (load == nil)
				and (dofile == nil) and (loadfile == nil) and (coroutine == nil)
				and (pcall == nil) and (g_scenegraph.new == nil)
				and (node.clone == nil) and (node.setName == nil) and (node:palette().save == nil)
			node:setProperty("sandboxed", blocked and "true" or "false")
		end
	)";
	ASSERT_TRUE(sceneGraph.setScript(script));
	sceneGraph.setScriptEnabled(true);
	ASSERT_TRUE(sceneGraph.tick(0.016, 0.016, 0));
	EXPECT_EQ("true", sceneGraph.node(nodeId).property("sandboxed"));
}

TEST_F(SceneGraphScriptTest, testMoveSceneGraphPreservesScript) {
	SceneGraph src;
	addModelNode(src);
	ASSERT_TRUE(src.setScript("function tick(dt, now, frame)\nend\n"));
	src.setScriptEnabled(true);
	ASSERT_TRUE(src.tick(0.016, 0.016, 0));

	SceneGraph dst(core::move(src));
	EXPECT_TRUE(dst.hasScript());
	EXPECT_FALSE(dst.scriptEnabled());
	EXPECT_FALSE(dst.tick(0.016, 0.032, 1));
	dst.setScriptEnabled(true);
	EXPECT_TRUE(dst.tick(0.016, 0.048, 2));
	EXPECT_TRUE(dst.scriptError().empty());
}

TEST_F(SceneGraphScriptTest, testEmbeddedModulesRunOnlyWithCurrentApproval) {
	SceneGraph graph;
	const int model = addModelNode(graph);
	ASSERT_NE(InvalidNodeId, model);
	const core::String luaMime = io::format::lua()->mimeType();
	const int module = addData(graph, "rules", luaMime, "return { step = 2 }", "scene-module");
	ASSERT_NE(InvalidNodeId, module);
	const char config[] = {'a', '\0', 'b'};
	SceneGraphNode settings(SceneGraphNodeType::Data);
	settings.setName("settings");
	settings.setProperty("mimetype", "application/octet-stream");
	ASSERT_TRUE(settings.setBlobData(config, sizeof(config)));
	ASSERT_NE(InvalidNodeId, graph.emplace(core::move(settings)));
	ASSERT_NE(InvalidNodeId, addData(graph, "cooldowns", luaMime, R"(
		return { advance = function(remaining, dt) return math.max(0, remaining - dt) end }
	)", "scene-module"));
	ASSERT_TRUE(graph.setScript(R"(
		local rules = g_scenegraph.module("rules")
		assert(g_scenegraph.module("rules") == rules)
		local cooldowns = g_scenegraph.module("cooldowns")
		local remaining = 1
		assert(require == nil and load == nil and io == nil)
		local bytes, mime = g_scenegraph.data("settings")
		assert(#bytes == 3 and bytes:byte(2) == 0 and mime == "application/octet-stream")
		function tick(dt)
			remaining = cooldowns.advance(remaining, dt)
			if remaining == 0 then
				g_scenegraph.get():setProperty("step", tostring(rules.step))
			end
		end
	)"));

	EXPECT_FALSE(graph.tick(0.1));
	graph.setScriptEnabled(true);
	ASSERT_TRUE(graph.tick(0.5)) << graph.scriptError().c_str();
	EXPECT_TRUE(graph.node(model).property("step").empty());
	ASSERT_TRUE(graph.tick(0.5)) << graph.scriptError().c_str();
	EXPECT_EQ("2", graph.node(model).property("step"));

	const core::String replacement = "return { step = 4 }";
	ASSERT_TRUE(graph.node(module).setBlobData(replacement.c_str(), replacement.size()));
	EXPECT_FALSE(graph.scriptEnabled());
	EXPECT_FALSE(graph.tick(0.1));
	EXPECT_EQ("2", graph.node(model).property("step"));
	graph.setScriptEnabled(true);
	ASSERT_TRUE(graph.tick(1.0)) << graph.scriptError().c_str();
	EXPECT_EQ("4", graph.node(model).property("step"));
}

TEST_F(SceneGraphScriptTest, testEmbeddedModuleRejectsCyclesAndUntypedData) {
	SceneGraph graph;
	ASSERT_NE(InvalidNodeId, addData(graph, "cycle", io::format::lua()->mimeType(),
									"return g_scenegraph.module('cycle')", "scene-module"));
	ASSERT_NE(InvalidNodeId, addData(graph, "text", "text/plain", "return {}", "scene-module"));
	ASSERT_TRUE(graph.setScript("g_scenegraph.module('cycle')"));
	graph.setScriptEnabled(true);
	EXPECT_FALSE(graph.tick(0.1));
	EXPECT_TRUE(graph.scriptError().contains("Cyclic scene module"));

	ASSERT_TRUE(graph.setScript("g_scenegraph.module('text')"));
	graph.setScriptEnabled(true);
	EXPECT_FALSE(graph.tick(0.1));
	EXPECT_TRUE(graph.scriptError().contains("No unique Lua scene module"));
}

TEST_F(SceneGraphScriptTest, testNamedPoints) {
	SceneGraph graph;
	const int model = addModelNode(graph, "terrain");
	ASSERT_NE(InvalidNodeId, model);
	SceneGraphNode &terrain = graph.node(model);
	terrain.transform().setLocalTranslation(math::Vec3f(8, 0, 0));
	SceneGraphNode point(SceneGraphNodeType::Point);
	point.setName("start");
	point.setProperty("role", "waypoint");
	point.transform().setLocalTranslation(math::Vec3f(0, 2, 3));
	ASSERT_NE(InvalidNodeId, graph.emplace(core::move(point), model));
	graph.updateTransforms();

	ASSERT_TRUE(graph.setScript(R"(
		function tick()
			local start = g_scenegraph.getByName("start")
			local models = g_scenegraph.nodeIds()
			assert(g_scenegraph.get(-1):id() == g_scenegraph.get():id())
			assert(#models == 1 and g_scenegraph.get(models[1]):name() == "terrain")
			assert(g_scenegraph.nodeIds("waypoint")[1] == start:id())
			assert(g_scenegraph.getByUUID(start:uuid()):id() == start:id())
			assert(g_scenegraph.getByName("missing") == nil)
			assert(g_scenegraph.getByUUID("missing") == nil)
			local wx, wy, wz = start:worldPosition()
			assert(wx == 8 and wy == 2 and wz == 3)
		end
	)"));
	graph.setScriptEnabled(true);
	ASSERT_TRUE(graph.tick(0.1)) << graph.scriptError().c_str();
}

TEST_F(SceneGraphScriptTest, testLocalPositionAndVisibilityAtCurrentFrame) {
	SceneGraph graph;
	const int model = addModelNode(graph, "terrain");
	ASSERT_NE(InvalidNodeId, model);
	graph.node(model).transform().setLocalTranslation(math::Vec3f(8, 0, 0));
	SceneGraphNode point(SceneGraphNodeType::Point);
	point.setName("marker");
	point.setVisible(false);
	point.transform().setLocalTranslation(math::Vec3f(0, 2, 3));
	point.keyFrame(0).interpolation = InterpolationType::Linear;
	const KeyFrameIndex key = point.addKeyFrame(10);
	ASSERT_NE(InvalidKeyFrame, key);
	point.transform(key).setLocalTranslation(math::Vec3f(4, 2, 3));
	ASSERT_NE(InvalidNodeId, graph.emplace(core::move(point), model));
	graph.updateTransforms();

	ASSERT_TRUE(graph.setScript(R"(
		function tick()
			local marker = g_scenegraph.getByName("marker")
			assert(not marker:isVisible() and g_scenegraph.getByName("terrain"):isVisible())
			local x, y, z = marker:localPosition()
			assert(x == 2 and y == 2 and z == 3)
			local wx, wy, wz = marker:worldPosition()
			assert(wx == 10 and wy == y and wz == z)
		end
	)"));
	graph.setScriptEnabled(true);
	ASSERT_TRUE(graph.tick(0.1, 0.1, 5)) << graph.scriptError().c_str();
	EXPECT_TRUE(graph.scriptChanges().empty());
}

TEST_F(SceneGraphScriptTest, testClonePreservesNodeIdentityAndSceneData) {
	SceneGraph graph;
	const int model = addModelNode(graph);
	ASSERT_NE(InvalidNodeId, model);
	const int ref = createNodeReference(graph, graph.node(model));
	ASSERT_NE(InvalidNodeId, ref);
	ASSERT_TRUE(graph.setActiveNode(ref));
	ASSERT_TRUE(graph.setScript("function tick() end"));
	graph.setScriptEnabled(true);

	const auto copy = graph.clone();
	ASSERT_TRUE(copy);
	EXPECT_EQ(graph.root().uuid(), copy->root().uuid());
	EXPECT_EQ(ref, copy->activeNode());
	EXPECT_EQ(graph.node(ref).uuid(), copy->node(ref).uuid());
	EXPECT_EQ(copy->node(model).volume(), copy->resolveVolume(copy->node(ref)));
	EXPECT_NE(graph.node(model).volume(), copy->node(model).volume());
	EXPECT_EQ(graph.script(), copy->script());
	EXPECT_FALSE(copy->scriptEnabled());
}

TEST_F(SceneGraphScriptTest, testWorldRaycast) {
	SceneGraph graph;
	const int model = addModelNode(graph, "terrain");
	ASSERT_NE(InvalidNodeId, model);
	SceneGraphNode &terrain = graph.node(model);
	terrain.transform().setLocalTranslation(math::Vec3f(8, 0, 0));
	ASSERT_TRUE(terrain.volume()->setVoxel(1, 1, 1, voxel::createVoxel(voxel::VoxelType::Generic, 1)));
	SceneGraphNode reference(SceneGraphNodeType::ModelReference);
	ASSERT_TRUE(reference.setReference(terrain));
	reference.setName("reference");
	reference.transform().setLocalTranslation(math::Vec3f(12, 0, 0));
	ASSERT_NE(InvalidNodeId, graph.emplace(core::move(reference)));
	graph.updateTransforms();

	ASSERT_TRUE(graph.setScript(R"(
		function tick()
			local hit, fraction, x, y, z, nx, ny, nz = g_scenegraph.raycast(-2, 1.5, 1.5, 20, 1.5, 1.5)
			assert(hit and hit:name() == "terrain")
			assert(math.abs(fraction - 0.5) < 0.0001 and x == 9 and y == 1.5 and z == 1.5)
			assert(nx == -1 and ny == 0 and nz == 0)
			local nextHit = g_scenegraph.raycast(-2, 1.5, 1.5, 20, 1.5, 1.5, hit:id())
			assert(nextHit and nextHit:name() == "reference")
			assert(g_scenegraph.raycast(-2, 3.5, 3.5, 20, 3.5, 3.5) == nil)
		end
	)"));
	graph.setScriptEnabled(true);
	ASSERT_TRUE(graph.tick(0.1)) << graph.scriptError().c_str();
}

TEST_F(SceneGraphScriptTest, testEraseSphere) {
	SceneGraph graph;
	const int id = addModelNode(graph, "terrain");
	ASSERT_NE(InvalidNodeId, id);
	const int nearby = addModelNode(graph, "nearby");
	ASSERT_NE(InvalidNodeId, nearby);
	auto &node = graph.node(id);
	auto &other = graph.node(nearby);
	other.transform().setLocalTranslation(math::Vec3f(10, 0, 0));
	node.transform().setLocalTranslation(math::Vec3f(8, 0, 0));
	node.transform().setLocalScale(math::Vec3f(2, 1, 1));
	graph.updateTransforms();
	const voxel::Voxel solid = voxel::createVoxel(voxel::VoxelType::Generic, 1);
	ASSERT_TRUE(node.volume()->setVoxel(1, 1, 1, solid));
	ASSERT_TRUE(node.volume()->setVoxel(2, 1, 1, solid));
	ASSERT_TRUE(other.volume()->setVoxel(1, 1, 1, solid));
	ASSERT_TRUE(graph.setScript(R"(
		function tick()
			assert(g_scenegraph.eraseSphere(11, 1.5, 1.5, 1.1) == 2)
			assert(g_scenegraph.eraseSphere(11, 1.5, 1.5, 1.1) == 0)
		end
	)"));
	graph.setScriptEnabled(true);
	ASSERT_TRUE(graph.tick(0.1)) << graph.scriptError().c_str();
	EXPECT_TRUE(voxel::isAir(node.volume()->voxel(1, 1, 1).getMaterial()));
	EXPECT_EQ(solid, node.volume()->voxel(2, 1, 1));
	EXPECT_TRUE(voxel::isAir(other.volume()->voxel(1, 1, 1).getMaterial()));
}

TEST_F(SceneGraphScriptTest, testMoveBody) {
	SceneGraph graph;
	const int terrainId = addModelNode(graph, "terrain");
	const int wallId = addModelNode(graph, "wall");
	const int distantId = addModelNode(graph, "distant");
	ASSERT_NE(InvalidNodeId, terrainId);
	ASSERT_NE(InvalidNodeId, wallId);
	ASSERT_NE(InvalidNodeId, distantId);
	SceneGraphNode &terrain = graph.node(terrainId);
	SceneGraphNode &wall = graph.node(wallId);
	terrain.transform().setLocalTranslation(math::Vec3f(10, 0, 0));
	wall.transform().setLocalTranslation(math::Vec3f(12, 0, 0));
	graph.node(distantId).transform().setLocalTranslation(math::Vec3f(1.0e12f, 0, 0));
	const voxel::Voxel solid = voxel::createVoxel(voxel::VoxelType::Generic, 1);
	ASSERT_TRUE(wall.volume()->setVoxel(0, 1, 1, solid));
	ASSERT_TRUE(terrain.volume()->setVoxel(0, 0, 1, solid));
	ASSERT_TRUE(terrain.volume()->setVoxel(0, 3, 1, solid));
	graph.updateTransforms();

	ASSERT_TRUE(graph.setScript(R"(
		function tick()
			local terrain = g_scenegraph.getByName("terrain")
			local body = { x = 0.5, y = 1.1, z = 1.5, vx = 20 }
			local free = terrain:moveBody(body, 0.2, 0)
			assert(math.abs(free.x - 4.5) < 0.001 and free.vx == 20 and not free.collidedX)
			local hit = terrain:moveBody(body, 0.2, 0, true)
			assert(math.abs(hit.x - 1.8) < 0.001 and hit.vx == 0 and hit.collidedX)
			assert(body.x == 0.5 and body.vx == 20)
			local floor = terrain:moveBody({ x = 0.5, y = 1.1, z = 1.5, vy = -6 }, 0.1)
			assert(floor.y >= 1 and floor.collidedY and floor.grounded and floor.vy == 0)
			local ceiling = terrain:moveBody({ x = 0.5, y = 1.9, z = 1.5, vy = 6 }, 0.1, 0)
			assert(ceiling.collidedY and not ceiling.grounded and ceiling.vy == 0)
		end
	)"));
	graph.setScriptEnabled(true);
	ASSERT_TRUE(graph.tick(0.1)) << graph.scriptError().c_str();
	EXPECT_TRUE(graph.scriptChanges().empty());
}

TEST_F(SceneGraphScriptTest, testMoveBodyRejectsExcessiveStep) {
	SceneGraph graph;
	ASSERT_NE(InvalidNodeId, addModelNode(graph));
	ASSERT_TRUE(graph.setScript("g_scenegraph.get():moveBody({}, 0.5)"));
	graph.setScriptEnabled(true);
	EXPECT_FALSE(graph.tick(0.1));
	EXPECT_TRUE(graph.scriptError().contains("dt must be within"));
}

TEST_F(SceneGraphScriptTest, testRaycastWorkLimit) {
	SceneGraph graph;
	SceneGraphNode node(SceneGraphNodeType::Model);
	node.createVolume(voxel::Region(0, 0, 0, 70000, 0, 0));
	ASSERT_NE(InvalidNodeId, graph.emplace(core::move(node)));
	ASSERT_TRUE(graph.setScript("g_scenegraph.raycast(0, 0.5, 0.5, 70000, 0.5, 0.5)"));
	graph.setScriptEnabled(true);
	EXPECT_FALSE(graph.tick(0.1));
	EXPECT_TRUE(graph.scriptError().contains("query budget exceeded"));
}

TEST_F(SceneGraphScriptTest, testChildIds) {
	SceneGraph graph;
	SceneGraphNode group(SceneGraphNodeType::Group);
	group.setName("branch");
	const int groupId = graph.emplace(core::move(group));
	ASSERT_NE(InvalidNodeId, groupId);
	SceneGraphNode nested(SceneGraphNodeType::Point);
	nested.setName("nested");
	nested.setProperty("role", "marker");
	ASSERT_NE(InvalidNodeId, graph.emplace(core::move(nested), groupId));
	SceneGraphNode direct(SceneGraphNodeType::Point);
	direct.setName("direct");
	direct.setProperty("role", "marker");
	ASSERT_NE(InvalidNodeId, graph.emplace(core::move(direct)));

	ASSERT_TRUE(graph.setScript(R"(
		function tick()
			local root = g_scenegraph.get(0)
			local direct = g_scenegraph.getByName("direct")
			local nested = g_scenegraph.getByName("nested")
			assert(#root:childIds() == 3) -- Includes the embedded scene script.
			local children = root:childIds("marker")
			assert(#children == 1 and children[1] == direct:id())
			local descendants = root:childIds("marker", true)
			assert(#descendants == 2 and descendants[1] == direct:id() and descendants[2] == nested:id())
			assert(#nested:childIds() == 0)
		end
	)"));
	graph.setScriptEnabled(true);
	ASSERT_TRUE(graph.tick(0.1)) << graph.scriptError().c_str();
}

TEST_F(SceneGraphScriptTest, testChildIdsWorkLimitCountsUnmatchedNodes) {
	SceneGraph graph;
	for (int i = 0; i < 256; ++i) {
		SceneGraphNode point(SceneGraphNodeType::Point);
		ASSERT_NE(InvalidNodeId, graph.emplace(core::move(point)));
	}
	ASSERT_TRUE(graph.setScript(R"(
		local root = g_scenegraph.get(0)
		for i = 1, 257 do
			assert(#root:childIds("absent", true) == 0)
		end
	)"));
	graph.setScriptEnabled(true);
	EXPECT_FALSE(graph.tick(0.1, 0.1, 0, 1000));
	EXPECT_TRUE(graph.scriptError().contains("query budget exceeded"));
}

} // namespace scenegraph
