/**
 * @file
 */

#include "app/tests/AbstractTest.h"
#include "core/StringUtil.h"
#include "io/BufferedReadWriteStream.h"
#include "io/FormatDescription.h"
#include "json/JSON.h"
#include "math/QuatOps.h"
#include "palette/Palette.h"
#include "scenegraph/SceneGraph.h"
#include "scenegraph/SceneGraphLUA.h"
#include "scenegraph/SceneGraphNode.h"
#include "scenegraph/SceneScriptInput.h"
#include "voxel/RawVolume.h"
#include "voxel/Voxel.h"
#include <SDL3/SDL_keycode.h>
#include <SDL3/SDL_mouse.h>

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
		node.setProperty(scenegraph::PropMimetype, mime);
		node.setProperty(scenegraph::PropRole, role);
		if (!node.setBlobData(bytes.c_str(), bytes.size())) {
			return InvalidNodeId;
		}
		return graph.emplace(core::move(node));
	}
};

TEST_F(SceneGraphScriptTest, testSceneScriptApiDocumentation) {
	io::BufferedReadWriteStream stream;
	ASSERT_TRUE(sceneScriptApiJsonToStream(stream));
	ASSERT_EQ(0, stream.seek(0));
	core::String contents;
	ASSERT_TRUE(stream.readString((int)stream.size(), contents));
	const json::Json api = json::Json::parse(contents.c_str());
	ASSERT_TRUE(api.isValid());
	bool localPosition = false;
	for (const json::Json &method : api.get("scene-script-node").get("methods")) {
		if (method.strVal("name", "") == "localPosition") {
			EXPECT_EQ("g_vec3", method.get("returns").get((int)0).strVal("type", ""));
			localPosition = true;
		}
	}
	EXPECT_TRUE(localPosition);
	EXPECT_FALSE(api.get("g_scenegraph").isValid());
}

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
	EXPECT_EQ(io::format::lua()->mimeType(), sceneGraph.scriptNode()->property(scenegraph::PropMimetype));
	EXPECT_FALSE(sceneGraph.root().hasBlobData());

	sceneGraph.clearScript();
	EXPECT_FALSE(sceneGraph.hasScript());
	EXPECT_TRUE(sceneGraph.script().empty());
}

TEST_F(SceneGraphScriptTest, testColorBounds) {
	SceneGraph graph;
	addModelNode(graph);
	ASSERT_TRUE(graph.setScript("function tick() g_scenegraph.get():palette():setColor(256,0,0,0) end"));
	graph.setScriptEnabled(true);
	EXPECT_FALSE(graph.tick(0.016, 0.016, 0));
	EXPECT_TRUE(graph.scriptError().contains("out of range"));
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
			local node = g_scenegraph.get(g_scenegraph.modelIds()[1])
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
			local node = g_scenegraph.get(g_scenegraph.modelIds()[1])
			local vol = node:volume()
			assert(vol:setVoxel(1, 2, 1, 3) == (frame == 0))
			assert(not vol:setVoxel(1, 2, 1, 3))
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
			local node = g_scenegraph.get(g_scenegraph.modelIds()[1])
			assert(node:palette():setColor(1, 10, 20, 30, 255))
			assert(not node:palette():setColor(1, 10, 20, 30))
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

TEST_F(SceneGraphScriptTest, testCallbackDiagnostics) {
	SceneGraph graph;
	addModelNode(graph);
	ASSERT_TRUE(graph.setScript("tick = 42"));
	graph.setScriptEnabled(true);
	EXPECT_FALSE(graph.tick(0.016, 0.016, 0));
	EXPECT_TRUE(graph.scriptError().contains("tick"));
	ASSERT_TRUE(graph.setScript("local function inner() error('boom') end function init() inner() end"));
	graph.setScriptEnabled(true);
	EXPECT_FALSE(graph.tick(0.016, 0.016, 0));
	EXPECT_TRUE(graph.scriptError().contains("boom"));
	EXPECT_TRUE(graph.scriptError().contains("stack traceback"));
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

TEST_F(SceneGraphScriptTest, testSimulationSubstepsShareVoxelEditBudget) {
	SceneGraph sceneGraph;
	for (int i = 0; i < 2; ++i) {
		SceneGraphNode node(SceneGraphNodeType::Model);
		node.createVolume(voxel::Region(0, 0, 0, 767, 1023, 0));
		ASSERT_NE(InvalidNodeId, sceneGraph.emplace(core::move(node)));
	}
	ASSERT_TRUE(sceneGraph.setScript(R"(
		local step = 0
		function tick()
			step = step + 1
			local volume = g_scenegraph.get(g_scenegraph.modelIds()[step]):volume()
			assert(volume:setVoxel(0, 0, 0, 1))
			assert(volume:setVoxel(767, 1023, 0, 1))
		end
	)"));
	sceneGraph.setScriptEnabled(true);
	sceneGraph.setSimulationEnabled(true);
	EXPECT_FALSE(sceneGraph.tick(2.0 / 60.0));
	EXPECT_TRUE(sceneGraph.scriptError().contains("voxel edits span too large a region"));
}

TEST_F(SceneGraphScriptTest, testSimulationTicksImpulsesAndDiscardsRuntimeTransforms) {
	SceneGraph sceneGraph;
	const int bodyId = addModelNode(sceneGraph);
	ASSERT_NE(InvalidNodeId, bodyId);
	sceneGraph.node(bodyId).setPhysicsBodyType(PhysicsBodyType::Kinematic);
	sceneGraph.node(bodyId).transform().setLocalTranslation(math::Vec3f(2.0f, 4.0f, 1.0f));
	sceneGraph.node(bodyId).volume()->setVoxel(0, 0, 0, voxel::createVoxel(voxel::VoxelType::Generic, 1));
	SceneGraphNode child(SceneGraphNodeType::Model);
	child.createVolume(voxel::Region(0, 0));
	child.volume()->setVoxel(0, 0, 0, voxel::createVoxel(voxel::VoxelType::Generic, 1));
	child.transform().setLocalTranslation(math::Vec3f(0.15f, 0.0f, 0.0f));
	const int childId = sceneGraph.emplace(core::move(child), bodyId);
	ASSERT_NE(InvalidNodeId, childId);
	sceneGraph.updateTransforms();

	ASSERT_TRUE(sceneGraph.setScript(R"(
		function init()
			if not g_scenegraph.simulationEnabled() then return end
			local body = g_scenegraph.get()
			assert(body:physicsBodyType() == "kinematic")
			assert(body:physicsMass(2) == 2)
			assert(body:physicsMass() == 2)
			body:applyImpulse(24, 0, 0)
		end
		function tick(dt, now)
			if not g_scenegraph.simulationEnabled() then return end
			assert(math.abs(dt - 1/60) < 0.000001)
			local x, y, z, vx, vy = g_scenegraph.get():physicsState()
			assert(math.abs(x - (2 + 12 * (now - dt))) < 0.00001)
			assert(vx == 12 and z == 1 and y <= 4 and vy <= 0)
			local id, _, hitX = g_scenegraph.raycast(0, 4.5, 1.5, 6, 4.5, 1.5)
			assert(id == g_scenegraph.get():id() and math.abs(hitX - x) < 0.00001)
		end
	)"));
	sceneGraph.setScriptEnabled(true);
	const scenegraph::SceneGraphNode &body = sceneGraph.node(bodyId);
	const auto x = [&]() { return sceneGraph.transformForFrame(body, 0).worldTranslation().x; };
	ASSERT_TRUE(sceneGraph.tick(1.0, 1.0, 0)) << sceneGraph.scriptError().c_str();
	EXPECT_FLOAT_EQ(2.0f, x());

	sceneGraph.setSimulationEnabled(true);
	ASSERT_TRUE(sceneGraph.tick(1.0 / 120, 1.01, 0)) << sceneGraph.scriptError().c_str();
	EXPECT_FLOAT_EQ(2.0f, x());
	ASSERT_TRUE(sceneGraph.tick(1.0 / 120, 1.02, 0)) << sceneGraph.scriptError().c_str();
	sceneGraph.buildFrameTransforms(0);
	EXPECT_NEAR(2.2f, x(), 0.00001f);
	EXPECT_NEAR(2.35f, sceneGraph.transformForFrame(sceneGraph.node(childId), 0).worldTranslation().x, 0.00001f);
	EXPECT_FLOAT_EQ(2.0f, body.transform().localTranslation().x);
	ASSERT_TRUE(sceneGraph.tick(2.0 / 60, 1.05, 0)) << sceneGraph.scriptError().c_str();
	EXPECT_NEAR(2.6f, x(), 0.00001f);

	sceneGraph.setSimulationEnabled(false);
	EXPECT_FLOAT_EQ(2.0f, x());
	EXPECT_TRUE(sceneGraph.scriptEnabled());
	sceneGraph.setSimulationEnabled(true);
	ASSERT_TRUE(sceneGraph.tick(1.0 / 60, 1.07, 0)) << sceneGraph.scriptError().c_str();
	EXPECT_NEAR(2.2f, x(), 0.00001f);
}

TEST_F(SceneGraphScriptTest, testResetPhysicsBodyIsLocalToSimulation) {
	SceneGraph graph;
	const voxel::Voxel solid = voxel::createVoxel(voxel::VoxelType::Generic, 1);
	SceneGraphNode floor(SceneGraphNodeType::Model);
	floor.setName("floor");
	floor.createVolume(voxel::Region(0, 0));
	floor.volume()->setVoxel(0, 0, 0, solid);
	floor.setPhysicsBodyType(PhysicsBodyType::Static);
	ASSERT_NE(InvalidNodeId, graph.emplace(core::move(floor)));

	SceneGraphNode ball(SceneGraphNodeType::Model);
	ball.setName("ball");
	ball.createVolume(voxel::Region(0, 0));
	ball.volume()->setVoxel(0, 0, 0, solid);
	ball.setPivot(math::Vec3f(0.25f, 0.0f, 0.5f));
	const math::Vec3f spawn(0.25f, 1.02f, 0.5f);
	ball.setTranslation(spawn);
	ball.setPhysicsBodyType(PhysicsBodyType::Kinematic);
	const int ballId = graph.emplace(core::move(ball));
	ASSERT_NE(InvalidNodeId, ballId);

	SceneGraphNode marker(SceneGraphNodeType::Point);
	marker.setName("marker");
	marker.setTranslation(math::Vec3f(0.0f, 2.0f, 0.0f));
	ASSERT_NE(InvalidNodeId, graph.emplace(core::move(marker), ballId));

	const int otherId = addModelNode(graph, "other");
	ASSERT_NE(InvalidNodeId, otherId);
	SceneGraphNode &other = graph.node(otherId);
	other.setTranslation(math::Vec3f(30.0f, 20.0f, 0.0f));
	other.setPhysicsBodyType(PhysicsBodyType::Kinematic);
	graph.updateTransforms();

	ASSERT_TRUE(graph.setScript(R"(
		function init()
			local ball = g_scenegraph.getByName("ball")
			local marker = g_scenegraph.getByName("marker")
			local destination = g_vec3.new(4, 8, 6)
			assert(not g_scenegraph.getByName("floor"):resetPhysicsBody(destination))
			local original = ball:worldPosition()
			assert(not ball:resetPhysicsBody(g_vec3.new(math.huge, 8, 6)))
			assert(ball:worldPosition() == original)
			assert(ball:resetPhysicsBody(destination))
			assert(ball:worldPosition() == destination)
			assert(marker:worldPosition() == destination + g_vec3.new(0, 2, 0))
			ball:applyImpulse(2, 3, 4)
			assert(ball:resetPhysicsBody(destination))
			local x, y, z, vx, vy, vz, grounded = ball:physicsState()
			assert(x == 4 and y == 8 and z == 6 and vx == 0 and vy == 0 and vz == 0 and not grounded)
		end
	)"));

	graph.setSimulationEnabled(true);
	constexpr double Step = 1.0 / 60.0;
	for (int step = 0; step < 60; ++step) {
		ASSERT_TRUE(graph.tick(Step));
	}
	const KinematicBody *body = graph.physicsBody(ballId);
	ASSERT_NE(nullptr, body);
	ASSERT_TRUE(body->sleeping);
	const math::Quatf orientation = body->rotation;
	const KinematicBody *otherBody = graph.physicsBody(otherId);
	ASSERT_NE(nullptr, otherBody);
	const float otherSpeed = otherBody->velocity.y;
	ASSERT_LT(otherSpeed, 0.0f);

	graph.buildFrameTransforms(0);
	graph.setScriptEnabled(true);
	graph.markClean();
	ASSERT_TRUE(graph.tick(Step)) << graph.scriptError().c_str();
	EXPECT_FALSE(body->sleeping);
	EXPECT_EQ(InvalidNodeId, body->supportId);
	EXPECT_EQ(orientation, body->rotation);
	EXPECT_LT(body->modelOrigin().y, 8.0f);
	EXPECT_LT(otherBody->velocity.y, otherSpeed);
	EXPECT_TRUE(graph.scriptChanges().empty());
	EXPECT_FALSE(graph.dirty());
	EXPECT_EQ(spawn, graph.node(ballId).transform().localTranslation());
	graph.setSimulationEnabled(false);
	EXPECT_EQ(spawn, graph.transformForFrame(graph.node(ballId), 0).worldTranslation());
}

TEST_F(SceneGraphScriptTest, testFixedStepKeyboardInput) {
	SceneGraph graph;
	const int id = addModelNode(graph);
	ASSERT_NE(InvalidNodeId, id);
	SceneGraphNode &node = graph.node(id);
	node.volume()->setVoxel(0, 0, 0, voxel::createVoxel(voxel::VoxelType::Generic, 1));
	node.setPhysicsBodyType(PhysicsBodyType::Kinematic);
	graph.updateTransforms();
	ASSERT_TRUE(graph.setScript(R"(
		function tick()
			local input = g_input
			assert(math.type(input.KEY.SPACE) == "integer")
			assert(not input.down(0))
			local shift = (input.modifiers() & input.MOD.SHIFT) ~= 0
			assert(shift == input.down(input.KEY.SPACE))
			if input.down(input.KEY.SPACE) then
				g_scenegraph.get():applyImpulse(2, 0, 0)
			end
		end
	)"));
	graph.setScriptEnabled(true);
	SceneScriptInput input;
	input.keys.insert(SDLK_SPACE);
	input.modifiers = SDL_KMOD_RSHIFT;
	constexpr double Step = 1.0 / 60.0;
	ASSERT_TRUE(graph.tick(Step, Step, 0, &input)) << graph.scriptError().c_str();
	EXPECT_EQ(nullptr, graph.physicsBody(id));

	graph.setSimulationEnabled(true);
	ASSERT_TRUE(graph.tick(2.0 * Step, 3.0 * Step, 0, &input)) << graph.scriptError().c_str();
	ASSERT_NE(nullptr, graph.physicsBody(id));
	EXPECT_FLOAT_EQ(4.0f, graph.physicsBody(id)->velocity.x);

	input.keys.remove(SDLK_SPACE);
	input.modifiers = SDL_KMOD_NONE;
	ASSERT_TRUE(graph.tick(Step, 4.0 * Step, 0, &input)) << graph.scriptError().c_str();
	EXPECT_FLOAT_EQ(4.0f, graph.physicsBody(id)->velocity.x);
	ASSERT_TRUE(graph.tick(Step, 5.0 * Step, 0)) << graph.scriptError().c_str();
	EXPECT_FLOAT_EQ(4.0f, graph.physicsBody(id)->velocity.x);
}

TEST_F(SceneGraphScriptTest, testFixedStepMouseInput) {
	SceneGraph graph;
	ASSERT_TRUE(graph.setScript(R"(
		local step = 0
		function tick()
			local input = g_input
			local button = input.MOUSE.LEFT
			assert(math.type(button) == 'integer')
			assert(not input.mouseDown(input.MOUSE.RIGHT))
			assert(not input.mouseDown(0) and not input.mouseDown(33))
			step = step + 1
			local pos = input.mousePosition()
			assert(input.mouseDown(button) == (step >= 2 and step <= 3))
			assert(input.mousePressed(button) == (step == 2))
			assert(input.mouseReleased(button) == (step == 4))
			if step >= 2 and step <= 3 then
				assert(pos.x == 12.5 and pos.y == 23)
			else
				assert(pos == nil)
			end
		end
	)"));
	graph.setScriptEnabled(true);
	graph.setSimulationEnabled(true);
	SceneScriptInput input;
	constexpr double Step = 1.0 / 60;
	ASSERT_TRUE(graph.tick(Step, Step, 0));
	input.mousePosition = {12.5f, 23.0f};
	input.mouseInViewport = true;
	input.mouseButtons = SDL_BUTTON_LMASK;
	input.mousePressed = SDL_BUTTON_LMASK;
	ASSERT_TRUE(graph.tick(Step / 2, 1.5 * Step, 0, &input));
	EXPECT_EQ(SDL_BUTTON_LMASK, input.mousePressed);
	ASSERT_TRUE(graph.tick(1.5 * Step, 3.0 * Step, 0, &input)) << graph.scriptError().c_str();
	EXPECT_EQ(0u, input.mousePressed);
	input.mouseInViewport = false;
	input.mouseButtons = 0;
	input.mouseReleased = SDL_BUTTON_LMASK;
	ASSERT_TRUE(graph.tick(Step, 4.0 * Step, 0, &input)) << graph.scriptError().c_str();
	EXPECT_EQ(0u, input.mouseReleased);
	ASSERT_TRUE(graph.tick(Step, 5.0 * Step, 0, &input)) << graph.scriptError().c_str();
}

TEST_F(SceneGraphScriptTest, testViewportRayDrivesSceneRaycast) {
	SceneGraph graph;
	const int id = addModelNode(graph);
	ASSERT_NE(InvalidNodeId, id);
	graph.node(id).volume()->setVoxel(0, 0, 0, voxel::createVoxel(voxel::VoxelType::Generic, 1));
	ASSERT_TRUE(graph.setScript(R"(
		local step = 0
		function tick()
			local origin, direction = g_input.viewportRay()
			step = step + 1
			if step == 2 then
				assert(origin.x == 0.5 and origin.y == 10 and origin.z == 0.5)
				assert(direction.x == 0 and direction.y == -1 and direction.z == 0)
				local endpoint = origin + direction * 20
				local hit = g_scenegraph.raycast(origin.x, origin.y, origin.z, endpoint.x, endpoint.y, endpoint.z)
				assert(hit == g_scenegraph.get():id())
			else
				assert(origin == nil and direction == nil)
			end
		end
	)"));
	graph.setScriptEnabled(true);
	graph.setSimulationEnabled(true);
	SceneScriptInput input;
	constexpr double Step = 1.0 / 60;
	ASSERT_TRUE(graph.tick(Step, Step, 0)) << graph.scriptError().c_str();
	input.mouseInViewport = true;
	input.hasViewportRay = true;
	input.viewportRay = math::Ray(math::Vec3f(0.5f, 10.0f, 0.5f), math::Vec3f(0.0f, -1.0f, 0.0f));
	ASSERT_TRUE(graph.tick(Step, 2.0 * Step, 0, &input)) << graph.scriptError().c_str();
	input.clearMouse();
	ASSERT_TRUE(graph.tick(Step, 3.0 * Step, 0, &input)) << graph.scriptError().c_str();
}

TEST_F(SceneGraphScriptTest, testSceneScriptHudPublishesOnlyTheLatestStep) {
	SceneGraph graph;
	ASSERT_TRUE(graph.setScript(R"(
		local step = 0
		function tick()
			step = step + 1
			local position = g_vec2.new(12, 24)
			local from = g_vec3.new(0, 1, 0)
			local to = g_vec3.new(step, 1, 0)
			if step == 1 then
				for i = 1, 32 do
					assert(g_hud.text(position, 'first step'))
				end
				assert(not g_hud.text(position, 'over budget'))
				for i = 1, 256 do
					assert(g_hud.worldLine(from, to))
				end
				assert(not g_hud.worldLine(from, to))
			elseif step == 2 then
				assert(g_hud.text(position, 'second step'))
				assert(g_hud.worldLine(from, to))
			elseif step == 4 then
				assert(g_hud.text(position, 'discarded'))
				g_hud.worldLine(from, g_vec3.new(math.huge, 1, 0))
			end
		end
	)"));
	graph.setScriptEnabled(true);
	graph.setSimulationEnabled(true);
	graph.markClean();

	constexpr double Step = 1.0 / 60.0;
	ASSERT_TRUE(graph.tick(2 * Step)) << graph.scriptError().c_str();
	const SceneScriptHud &hud = graph.scriptHud();
	ASSERT_EQ(1u, hud.texts.size());
	EXPECT_EQ("second step", hud.texts.front().text);
	EXPECT_EQ(math::Vec2f(12.0f, 24.0f), hud.texts.front().position);
	ASSERT_EQ(1u, hud.worldLines.size());
	EXPECT_EQ(math::Vec3f(2.0f, 1.0f, 0.0f), hud.worldLines.front().to);
	EXPECT_FALSE(graph.dirty());
	EXPECT_TRUE(graph.scriptChanges().empty());

	ASSERT_TRUE(graph.tick(0.5 * Step));
	EXPECT_EQ(1u, hud.texts.size());
	EXPECT_EQ(1u, hud.worldLines.size());
	ASSERT_TRUE(graph.tick(0.5 * Step));
	EXPECT_TRUE(hud.texts.empty());
	EXPECT_TRUE(hud.worldLines.empty());
	EXPECT_FALSE(graph.tick(Step));
	EXPECT_TRUE(hud.texts.empty());
	EXPECT_NE(core::String::npos, graph.scriptError().find("line endpoint is out of range"));

	ASSERT_TRUE(graph.setScript("function init() g_hud.text(g_vec2.new(0, 0), 'ready') end"));
	graph.setScriptEnabled(true);
	ASSERT_TRUE(graph.tick(Step));
	ASSERT_TRUE(graph.tick(Step));
	ASSERT_EQ(1u, hud.texts.size());
	EXPECT_EQ("ready", hud.texts.front().text);
	graph.setScriptEnabled(false);
	EXPECT_TRUE(hud.texts.empty());
}

TEST_F(SceneGraphScriptTest, testPhysicsRejectsInvalidImpulses) {
	SceneGraph sceneGraph;
	const int id = addModelNode(sceneGraph);
	ASSERT_NE(InvalidNodeId, id);
	ASSERT_TRUE(sceneGraph.setScript(R"(
		function init()
			local node = g_scenegraph.get()
			assert(node:physicsBodyType() == "none")
			assert(node:physicsBodyType("static") == "static")
			node:applyImpulse(1, 0, 0)
		end
	)"));
	sceneGraph.setScriptEnabled(true);
	sceneGraph.setSimulationEnabled(true);
	EXPECT_FALSE(sceneGraph.tick(1.0 / 60, 0, 0));
	EXPECT_EQ(nullptr, sceneGraph.physicsBody(id));

	sceneGraph.node(id).setPhysicsBodyType(PhysicsBodyType::Kinematic);
	ASSERT_TRUE(sceneGraph.setScript("function init() g_scenegraph.get():applyImpulse(0/0, 0, 0) end"));
	sceneGraph.setScriptEnabled(true);
	EXPECT_FALSE(sceneGraph.tick(1.0 / 60, 0, 0));
	ASSERT_NE(nullptr, sceneGraph.physicsBody(id));
	EXPECT_FLOAT_EQ(0.0f, sceneGraph.physicsBody(id)->velocity.x);
}

TEST_F(SceneGraphScriptTest, testRaycastUsesCurrentWorldTransformsAndModelReferences) {
	SceneGraph sceneGraph;
	const int sourceId = addModelNode(sceneGraph);
	ASSERT_NE(InvalidNodeId, sourceId);
	SceneGraphNode &source = sceneGraph.node(sourceId);
	source.volume()->setVoxel(0, 0, 0, voxel::createVoxel(voxel::VoxelType::Generic, 1));
	source.setVisible(false);

	SceneGraphNode far(SceneGraphNodeType::ModelReference);
	ASSERT_TRUE(far.setReference(source));
	far.transform().setLocalTranslation(math::Vec3f(16.0f, 0.0f, 1.0f));
	ASSERT_NE(InvalidNodeId, sceneGraph.emplace(core::move(far)));

	SceneGraphNode group(SceneGraphNodeType::Group);
	group.transform().setLocalTranslation(math::Vec3f(10.0f, 0.0f, 0.0f));
	SceneGraphTransform later;
	later.setLocalTranslation(math::Vec3f(12.0f, 0.0f, 0.0f));
	const KeyFrameIndex key = group.addKeyFrame(10);
	ASSERT_NE(InvalidKeyFrame, key);
	group.setTransform(key, later);
	const int groupId = sceneGraph.emplace(core::move(group));
	ASSERT_NE(InvalidNodeId, groupId);

	SceneGraphNode near(SceneGraphNodeType::ModelReference);
	ASSERT_TRUE(near.setReference(sceneGraph.node(sourceId)));
	near.setPivot(math::Vec3f(0.25f, 0.0f, 0.0f));
	near.transform().setLocalOrientation(math::angleAxis(math::radians(90.0f), math::Vec3f(0.0f, 1.0f, 0.0f)));
	near.transform().setLocalScale(math::Vec3f(2.0f, 1.0f, 1.0f));
	const int nearId = sceneGraph.emplace(core::move(near), groupId);
	ASSERT_NE(InvalidNodeId, nearId);
	sceneGraph.updateTransforms();

	ASSERT_TRUE(sceneGraph.setScript(R"(
		function tick(dt, now, frame)
			local id, fraction, x, y, z, nx, ny, nz = g_scenegraph.raycast(0, 0.5, 1.5, 20, 0.5, 1.5)
			local expected = frame == 0 and 10 or 12
			assert(id and math.abs(fraction - expected / 20) < 0.001)
			assert(math.abs(x - expected) < 0.001 and y == 0.5 and z == 1.5)
			assert(math.abs(nx + 1) < 0.001 and math.abs(ny) < 0.001 and math.abs(nz) < 0.001)
			local other, _, farX = g_scenegraph.raycast(0, 0.5, 1.5, 20, 0.5, 1.5, id)
			assert(other and other ~= id and math.abs(farX - 16) < 0.001)
			assert(g_scenegraph.raycast(0, 4, 1.5, 20, 4, 1.5) == nil)
			g_scenegraph.get(g_scenegraph.modelIds()[1]):setProperty('hit', tostring(id))
		end
	)"));
	sceneGraph.setScriptEnabled(true);
	ASSERT_TRUE(sceneGraph.tick(0.016, 0.016, 0)) << sceneGraph.scriptError().c_str();
	EXPECT_EQ(core::string::toString(nearId), sceneGraph.node(sourceId).property("hit"));
	ASSERT_TRUE(sceneGraph.tick(0.016, 0.032, 10)) << sceneGraph.scriptError().c_str();

	sceneGraph.node(nearId).setProperty("collision", "false");
	ASSERT_TRUE(sceneGraph.setScript(R"(
		function tick()
			local id, _, x = g_scenegraph.raycast(0, 0.5, 1.5, 20, 0.5, 1.5)
			assert(id and math.abs(x - 16) < 0.001)
			local _, fraction, _, _, _, nx = g_scenegraph.raycast(16.5, 0.5, 1.5, 20, 0.5, 1.5)
			assert(fraction == 0 and nx == 0)
		end
	)"));
	sceneGraph.setScriptEnabled(true);
	EXPECT_TRUE(sceneGraph.tick(0.016, 0.048, 10)) << sceneGraph.scriptError().c_str();
}

TEST_F(SceneGraphScriptTest, testRaycastBoundsInputAndWork) {
	SceneGraph sceneGraph;
	ASSERT_NE(InvalidNodeId, addModelNode(sceneGraph));
	ASSERT_TRUE(sceneGraph.setScript("function tick() g_scenegraph.raycast(0/0, 0, 0, 1, 0, 0) end"));
	sceneGraph.setScriptEnabled(true);
	EXPECT_FALSE(sceneGraph.tick(0.016, 0.016, 0));
	EXPECT_TRUE(sceneGraph.scriptError().contains("ray coordinate is out of range"));

	ASSERT_TRUE(sceneGraph.setScript(R"(
		function tick()
			for i = 1, 20000 do
				assert(g_scenegraph.raycast(-1, 0.5, 0.5, 5, 0.5, 0.5) == nil)
			end
		end
	)"));
	sceneGraph.setScriptEnabled(true);
	EXPECT_FALSE(sceneGraph.tick(0.016, 0.032, 0));
	EXPECT_TRUE(sceneGraph.scriptError().contains("Scene script query budget exceeded"));
}

TEST_F(SceneGraphScriptTest, testPhysicsBindingsForModelReference) {
	SceneGraph graph;
	const int sourceId = addModelNode(graph);
	ASSERT_NE(InvalidNodeId, sourceId);
	SceneGraphNode &source = graph.node(sourceId);
	source.volume()->setVoxel(0, 0, 0, voxel::createVoxel(voxel::VoxelType::Generic, 1));
	SceneGraphNode reference(SceneGraphNodeType::ModelReference);
	ASSERT_TRUE(reference.setReference(source));
	reference.setPhysicsBodyType(PhysicsBodyType::Kinematic);
	reference.transform().setLocalTranslation(math::Vec3f(5.0f, 4.0f, 0.0f));
	const int referenceId = graph.emplace(core::move(reference));
	ASSERT_NE(InvalidNodeId, referenceId);
	graph.updateTransforms();

	ASSERT_TRUE(graph.setScript(R"(
		function init()
			local models = g_scenegraph.modelIds()
			assert(#g_scenegraph.nodeIds() == 2)
			local instances = g_scenegraph.modelIds(true)
			assert(#models == 1 and #instances == 2 and models[1] == instances[1])
			local body = g_scenegraph.get(instances[2])
			assert(body:id() == instances[2] and body:physicsBodyType() == "kinematic")
			assert(body:volume() == nil and body:palette() == nil)
			assert(body:isReference() and body:referenceId() == models[1])
			assert(body:physicsState() == 5)
			assert(body:physicsMass(2) == 2)
			assert(body:physicsBounciness(0.5) == 0.5)
			body:applyImpulse(12, 0, 0)
		end
	)"));
	graph.setScriptEnabled(true);
	graph.setSimulationEnabled(true);
	ASSERT_TRUE(graph.tick(1.0 / 60.0)) << graph.scriptError().c_str();
	const KinematicBody *body = graph.physicsBody(referenceId);
	ASSERT_NE(nullptr, body);
	EXPECT_FLOAT_EQ(6.0f, body->velocity.x);
	EXPECT_EQ(nullptr, graph.physicsBody(sourceId));
	EXPECT_FLOAT_EQ(1.0f, graph.node(sourceId).physicsMass());
}

TEST_F(SceneGraphScriptTest, testSceneNodeLookup) {
	SceneGraph graph;
	SceneGraphNode group(SceneGraphNodeType::Group);
	group.setName("Actors");
	const int groupId = graph.emplace(core::move(group));
	ASSERT_NE(InvalidNodeId, groupId);
	SceneGraphNode subgroup(SceneGraphNodeType::Group);
	subgroup.setName("Route");
	const int subgroupId = graph.emplace(core::move(subgroup), groupId);
	ASSERT_NE(InvalidNodeId, subgroupId);
	SceneGraphNode point(SceneGraphNodeType::Point);
	point.setName("Start");
	point.setProperty(PropRole, "waypoint");
	ASSERT_NE(InvalidNodeId, graph.emplace(core::move(point), subgroupId));
	ASSERT_TRUE(graph.setScript(R"(
		function tick()
			local group = assert(g_scenegraph.getByName("Actors"))
			assert(g_scenegraph.removeAnimation == nil)
			assert(group.removeProperty == nil and group:isGroup() and group:referenceId() == nil)
			assert(g_scenegraph.get(group:id()):name() == "Actors")
			assert(g_scenegraph.getByUUID(group:uuid()):id() == group:id())
			assert(g_scenegraph.getByName("missing") == nil)
			assert(g_scenegraph.get(99999) == nil and g_scenegraph.get(-1) == nil)
			assert(group:property("missing") == nil)
			assert(g_scenegraph.getByUUID("invalid") == nil)
			local direct = group:childIds()
			assert(#direct == 1 and g_scenegraph.get(direct[1]):name() == "Route")
			assert(g_scenegraph.get(direct[1]):parentId() == group:id())
			assert(#group:childIds("waypoint") == 0)
			local descendants = group:childIds(nil, true)
			assert(#descendants == 2 and descendants[1] == direct[1])
			local waypoints = group:childIds("waypoint", true)
			assert(#waypoints == 1 and waypoints[1] == descendants[2])
			assert(g_scenegraph.get(waypoints[1]):name() == "Start")
		end
	)"));
	graph.setScriptEnabled(true);
	ASSERT_TRUE(graph.tick(0.016)) << graph.scriptError().c_str();
}

TEST_F(SceneGraphScriptTest, testPhysicsCollidesWithThinTransformedReference) {
	SceneGraph sceneGraph;
	const int modelId = addModelNode(sceneGraph);
	ASSERT_NE(InvalidNodeId, modelId);
	SceneGraphNode &model = sceneGraph.node(modelId);
	model.setPhysicsBodyType(PhysicsBodyType::Kinematic);
	model.volume()->setVoxel(0, 0, 0, voxel::createVoxel(voxel::VoxelType::Generic, 1));
	model.transform().setLocalTranslation(math::Vec3f(10.5f, 0.1f, 1.5f));
	model.transform().setLocalScale(math::Vec3f(2.0f, 1.0f, 1.0f));
	const int sourceId = addModelNode(sceneGraph, "wall source");
	ASSERT_NE(InvalidNodeId, sourceId);
	SceneGraphNode &source = sceneGraph.node(sourceId);
	source.volume()->setVoxel(0, 0, 0, voxel::createVoxel(voxel::VoxelType::Generic, 1));
	source.setVisible(false);

	SceneGraphNode wall(SceneGraphNodeType::ModelReference);
	ASSERT_TRUE(wall.setReference(source));
	wall.setPhysicsBodyType(PhysicsBodyType::Static);
	wall.transform().setLocalTranslation(math::Vec3f(13.22f, 0.0f, 2.0f));
	wall.transform().setLocalOrientation(math::angleAxis(math::radians(90.0f), math::Vec3f(0.0f, 1.0f, 0.0f)));
	wall.transform().setLocalScale(math::Vec3f(1.0f, 1.0f, 0.02f));
	ASSERT_NE(InvalidNodeId, sceneGraph.emplace(core::move(wall)));
	sceneGraph.updateTransforms();

	ASSERT_TRUE(sceneGraph.setScript(R"(
		function init()
			local model = g_scenegraph.get(g_scenegraph.modelIds()[1])
			assert(model:physicsBounciness(0.5) == 0.5)
			assert(model:physicsBounciness() == 0.5)
			model:applyImpulse(48, 0, 0)
		end
	)"));
	sceneGraph.setScriptEnabled(true);
	sceneGraph.setSimulationEnabled(true);
	for (int step = 0; step < 6; ++step) {
		ASSERT_TRUE(sceneGraph.tick(1.0 / 60, 0, 0)) << sceneGraph.scriptError().c_str();
	}
	const float x = sceneGraph.transformForFrame(sceneGraph.node(modelId), 0).worldTranslation().x;
	EXPECT_LT(x, 10.5f);
	const KinematicBody *body = sceneGraph.physicsBody(modelId);
	ASSERT_NE(nullptr, body);
	EXPECT_FLOAT_EQ(-24.0f, body->velocity.x);
}

TEST_F(SceneGraphScriptTest, testTickSandboxed) {
	SceneGraph sceneGraph;
	const int nodeId = addModelNode(sceneGraph);
	ASSERT_NE(InvalidNodeId, nodeId);

	const core::String script = R"(
		function tick(dt, now, frame)
			local blocked = (io == nil) and (os == nil) and (debug == nil) and (package == nil)
				and (g_cmd == nil) and (g_http == nil) and (g_io == nil) and (g_sys == nil)
				and (require == nil) and (ioloader == nil) and (load == nil)
				and (dofile == nil) and (loadfile == nil) and (coroutine == nil)
				and (pcall == nil)
				and (g_scenegraph.get():palette().save == nil)
			local node = g_scenegraph.get(g_scenegraph.modelIds()[1])
			local child = g_scenegraph.new("child", "Point", true, node:id())
			assert(g_scenegraph.getByName("child"):id() == child:id())
			node:setProperty("sandboxed", blocked and "true" or "false")
			assert(not node:setProperty("sandboxed", node:property("sandboxed")))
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
	settings.setProperty(scenegraph::PropMimetype, "application/octet-stream");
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

} // namespace scenegraph
