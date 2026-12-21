/**
 * @file
 */

#include "voxelgenerator/LUAApi.h"
#include "app/tests/AbstractTest.h"
#include "core/collection/DynamicArray.h"
#include "io/BufferedReadWriteStream.h"
#include "io/FormatDescription.h"
#include "json/JSON.h"
#include "math/Bezier.h"
#include "noise/Simplex.h"
#include "palette/Palette.h"
#include "voxel/RawVolume.h"
#include "voxel/Voxel.h"
#include "scenegraph/SceneGraph.h"
#include "scenegraph/SceneGraphNode.h"
#include "scenegraph/SceneGraphNodeData.h"
#include "voxelformat/FormatConfig.h"
#include "math/Quatf.h"
#include "math/Vec3i.h"
#include "math/Vec3f.h"

namespace voxelgenerator {

const size_t InitialSceneGraphModelSize = 2u;

class LUAApiTest : public app::AbstractTest {
protected:
	const voxel::Region _region{0, 0, 0, 7, 7, 7};
	const math::Vec3i voxels[6] {
		math::Vec3i(0, 0, 0),
		math::Vec3i(0, 1, 0),
		math::Vec3i(0, 2, 0),
		math::Vec3i(2, 0, 0),
		math::Vec3i(2, 1, 0),
		math::Vec3i(2, 2, 0)
	};

	virtual bool onInitApp() {
		app::AbstractTest::onInitApp();
		return _testApp->filesystem()->registerPath("scripts/");
	}

	void runFile(scenegraph::SceneGraph &sceneGraph, const core::String &filename,
				 const core::DynamicArray<core::String> &args = {}, bool validateDirtyRegion = false) {
		const core::String &content = fileToString(filename);
		ASSERT_FALSE(content.empty()) << "Could not load " << filename.c_str();
		run(sceneGraph, content, args, validateDirtyRegion);
	}

	void run(scenegraph::SceneGraph &sceneGraph, const core::String &script,
			 const core::DynamicArray<core::String> &args = {}, bool validateDirtyRegion = false) {
		const voxel::Voxel voxel = voxel::createVoxel(voxel::VoxelType::Generic, 42);
		int nodeId;
		{
			voxel::RawVolume *volume = new voxel::RawVolume(_region);
			for (int i = 0; i < lengthof(voxels); ++i) {
				volume->setVoxel(voxels[i], voxel);
			}
			scenegraph::SceneGraphNode node(scenegraph::SceneGraphNodeType::Model);
			node.setVolume(volume);
			node.setName("belt");
			nodeId = sceneGraph.emplace(core::move(node));
		}
		ASSERT_NE(nodeId, InvalidNodeId);
		{
			scenegraph::SceneGraphNode node(scenegraph::SceneGraphNodeType::Model);
			node.createVolume(_region);
			node.setName("head");
			sceneGraph.emplace(core::move(node), nodeId);
		}

		LUAApi g(_testApp->filesystem());
		ASSERT_TRUE(g.init());
		EXPECT_TRUE(g.exec(script, sceneGraph, nodeId, _region, voxel, args));
		while (g.scriptStillRunning()) {
			_testApp->onFrame();
			if (_testApp->shouldQuit()) {
				break;
			}
			const ScriptState state = g.update(0.0001);
			EXPECT_NE(ScriptState::Error, state);
			EXPECT_NE(ScriptState::Inactive, state);
		}
		if (validateDirtyRegion) {
			const LuaDirtyRegions &dirtyRegions = g.dirtyRegions();
			EXPECT_FALSE(dirtyRegions.empty());
		}
		g.shutdown();
	}
};

TEST_F(LUAApiTest, testMinigolfWindmillGenerator) {
	const core::String source = fileToString("windmill.lua");
	ASSERT_FALSE(source.empty());
	scenegraph::SceneGraph graph;
	run(graph, source + R"(
		local generate = main
		function main(node, region, color)
			generate(node, region, color, 0.25)
			local tower = assert(g_scenegraph.getByName("Tower"))
			local roof = assert(g_scenegraph.getByName("Roof"))
			local sails = assert(g_scenegraph.getByName("Sails"))
			assert(tower:volume():voxel(0, 0, 0) >= 0)
			assert(tower:physicsBodyType() == "static")
			local _, minY, _, _, maxY = tower:physicsColliderBounds()
			assert(minY == 0 and maxY == 24)
			assert(roof:property("collision") == "false" and sails:property("collision") == "false")
			for _, tip in ipairs({{0, 17}, {0, -17}, {17, 0}, {-17, 0}}) do
				assert(sails:volume():voxel(tip[1], tip[2], 0) >= 0)
			end
		end
	)");
}

TEST_F(LUAApiTest, testMinigolfScenery) {
	scenegraph::SceneGraph graph;
	run(graph, "local courses = (function()\n" + fileToString("courses.lua") + "\nend)()\n"
			   "local scenery = (function()\n" + fileToString("scenery.lua") + R"(
		end)()
		function main()
			scenery.buildShared(1)
			local placed = assert(g_scenegraph.getByName("Golf Placed Bumper 1"))
			assert(placed:property("collision") == "false")
			assert(placed:volume():voxel(0, 0, 0) >= 0)
			for index, course in ipairs(courses) do
				local group = g_scenegraph.new(course.name, "Group", true, 0)
				scenery.build(group, index, course, courses)
				local island = assert(g_scenegraph.getByName("Miniature " .. index .. ".1"))
				assert(island:property("golf_decoration_hole") == tostring(index))
				assert(island:property("collision") == "false")
				if course.setting == "alpine" or course.setting == "airfield" then
					local plane = assert(g_scenegraph.getByName("Barnstormer " .. index .. ".2"))
					local altitude = plane:keyFrame(0):localTranslation().y
					if course.setting == "alpine" then
						assert(altitude - 1.25 - 0.31 * 19 * math.sin(0.44) > 20, "Wing must clear the peaks")
					else
						assert(altitude == 14)
					end
				end
			end
		end
	)");
}

TEST_F(LUAApiTest, testMinigolfBumpers) {
	scenegraph::SceneGraph graph;
	run(graph, "local courses = (function()\n" + fileToString("courses.lua") + "\nend)()\n"
			   "local hazards = (function()\n" + fileToString("hazards.lua") + R"(
		end)()
		function main()
			local dx, dy, dz
			local player = {contacts = {}, node = {
				physicsMass = function() return 2 end,
				applyImpulse = function(_, x, y, z) dx, dy, dz = x/2, y/2, z/2 end,
			}}
			local origin = {x = 90, y = 0, z = 76}
			local course = {cushions = {}}
			local field = {course = course, origin = origin, catalog = courses}
			local function step(x, y, z, vx, vz, powers)
				return hazards.step(field, player, 1/120, 0, x+90, y+courses.surfaceOffset, z+76,
					vx, vz, true, false, powers)
			end
			local rail = {x=10, y=3, z=10, radius=0.56, impulse=13, angle=math.pi/4, length=8}
			course.cushions[1] = rail
			local hit, index = step(11, 3.51, 12, 6, -2)
			assert(hit and index == 1 and dx < -6 and math.abs(dx+dz) < 0.001)
			assert(not step(11, 3.51, 12, 6, -2))
			assert(not step(11, 5, 12, 6, -2))
			assert(not step(11, 3.51, 12, -6, 2))
			assert(not step(16, 3.51, 17, 6, -2))
			local powers = {bumpers = {{x=112, y=5, z=96, radius=1.5, impulse=18}}}
			hit, index = step(20.1, 3.51, 20, 10, 4, powers)
			assert(hit and index == 2 and dx < -28 and dz == 0)
			local velocity
			player.node.resetPhysicsBody = function(_, pos, rotation, v)
				velocity = v
				return true
			end
			local tested = {}
			for _, c in ipairs(courses) do
				for _, pad in ipairs(c.speeders or {}) do
					field.course = {cushions = {}, speeders = {pad}}
					local sx, sz = math.sin(pad.angle), math.cos(pad.angle)
					for _, speed in ipairs({5, 45}) do
						local function crossPad(x)
							return step(x, pad.y + 0.51, pad.z, speed * sx, speed * sz)
						end
						assert(crossPad(pad.x), c.name)
						local exit = speed + dx * sx + dz * sz
						if pad.jump then
							assert(math.abs(exit - pad.speed) < 0.001 and dy == pad.jump, c.name)
						else
							assert(exit >= pad.speed - 0.001 and exit > speed and dy == 0, c.name)
						end
						assert(not crossPad(pad.x) and not crossPad(pad.x + 20), c.name)
					end
				end
				field.course = c
				if c.wheel then
					local w = c.wheel
					assert(not step(w.x, 8, w.z, 15, 0))
					assert(step(w.x, 8, w.z + 7, 15, 0) and dx < -15)
					assert(not step(w.x, 8, w.z + 7, 15, 0))
					tested.wheel = true
				elseif c.karts then
					local k = c.karts[1]
					local z, speed = hazards.kartPose(k, 0)
					local _, reverse = hazards.kartPose(k, math.pi/k.rate)
					assert(speed > 0 and reverse < 0)
					assert(not step(k.x, 7, z, 0, 0))
					assert(step(k.x, 3.51, z+2.5, 0, 0) and dz > speed)
					tested.karts = true
				elseif c.loop or c.scoop then
					local gate = c.loop or c.scoop
					local function launch(speed)
						local pos, released
						for i = 1, 1200 do
							pos, released = hazards.guide(field, player, 1/120, gate.x + 90, 5.52, gate.z + 76, speed, 0)
							if released then return pos.x - 90 end
						end
						error("Ball stuck in " .. c.name)
					end
					if c.loop then
						assert(launch(24) == gate.x + gate.span and velocity.x > 0)
						assert(launch(6) == gate.x and velocity.x < 0)
						tested.loop = true
					else
						assert(launch(4) == gate.x and velocity.x > 0 and velocity.y > 0)
						tested.scoop = true
					end
				elseif c.cup.funnel then
					local hit, _, rolling = step(c.cup.x - 5, 2.51, c.cup.z, 0, 0)
					assert(rolling and not hit and dx > 0)
					tested.funnel = true
				end
			end
			assert(tested.loop and tested.scoop and tested.funnel and tested.wheel and tested.karts)
		end
	)");
}

TEST_F(LUAApiTest, testMinigolfCourseFootprints) {
	const core::String source = fileToString("courses.lua");
	ASSERT_FALSE(source.empty());
	scenegraph::SceneGraph graph;
	run(graph, "local courses = (function()\n" + source + R"(
		end)()
		function main()
			local names, settings = {}, {}
			for _, hole in ipairs(courses) do
				assert(not settings[hole.setting], hole.setting)
				assert(hole.open_edges or hole.outline, hole.name)
				if hole.outline then
					local previous, diagonal = hole.outline[#hole.outline], false
					for _, point in ipairs(hole.outline) do
						local dx, dz = point[1] - previous[1], point[2] - previous[2]
						assert(dx ~= 0 or dz ~= 0, hole.name)
						diagonal = diagonal or (dx ~= 0 and dz ~= 0)
						previous = point
					end
					assert(diagonal, hole.name)
				end
				assert(hole.par >= 2 and hole.par <= 3 and #hole.pickups > 0, hole.name)
				if hole.ramp then
					local r = hole.ramp
					assert(courses.height(hole,r.x,r.z) == 3+r.drop)
					assert(courses.height(hole,r.x+r.run,r.z) == 3)
				end
				settings[hole.setting] = true
				for _, list in ipairs({hole.cushions, hole.rotors or {}, hole.pickups or {}, hole.speeders or {}}) do
					for _, object in ipairs(list) do
						assert(courses.contains(hole, object.x, object.z), hole.name)
					end
				end
				assert(not names[hole.name], hole.name)
				names[hole.name] = hole
				for _, dx in ipairs({0, 1.2}) do
					for _, dz in ipairs({0, 1.2}) do
						assert(courses.height(hole, hole.tee.x + dx, hole.tee.z + dz), hole.name .. " tee")
					end
				end
				for z = hole.cup.z - 2, hole.cup.z + 1 do
					for x = hole.cup.x - 2, hole.cup.x + 1 do
						assert(courses.height(hole, x, z), hole.name .. " cup")
					end
				end
			end
			local sluice = assert(names["SLUICE HOP"])
			assert(not courses.contains(sluice, sluice.wheel.x, sluice.wheel.z))
			assert(courses.contains(sluice, sluice.wheel.x, sluice.routes[1][3][2]))
			local copper = names["COPPER BILLIARDS"]
			assert(courses.contains(copper, 9, 9) and not courses.contains(copper, 7, 9))
			assert(courses.contains(copper, 68, 9) and not courses.contains(copper, 71, 9))
			local clock = names["CLOCKWORK GATE"]
			assert(clock.outline and not clock.routes)
			for _, z in ipairs({8, 44}) do
				assert(courses.contains(clock, 64, z) and not courses.contains(clock, 68, z))
			end
			local fort = names["ARCHWAY RUN"]
			assert(not courses.contains(fort, 22, 27) and courses.contains(fort, 51, 36))
			local shield = names["SPLIT SHIELD"]
			assert(#shield.islands == 1 and #shield.walls == 0, "Split Shield pond needs only its perimeter rail")
			local collar = assert(names["TIDE COLLAR"])
			assert(not courses.contains(collar, collar.gaps[1].x, collar.gaps[1].z) and not courses.contains(collar, 5, 5))
			assert(courses.contains(collar, 39, 12))
		end
	)");
}

TEST_F(LUAApiTest, testMinigolfCheckpoint) {
	const core::String source = fileToString("checkpoints.lua");
	ASSERT_FALSE(source.empty());
	scenegraph::SceneGraph graph;
	run(graph, "local checkpoints = (function()\n" + source + R"(
		end)()
		function main()
			local holes = {{powers = {pickups = {{}}}}}
			local powers = {capacity = 3, items = {"boost"}, maxBumpers = 4, aim = {split = 2}}
			local ball = {x = 2, y = 3, z = 4}
			local state = {
				selected = 1, hole = 1, round = {1}, playTime = 27.5,
				players = {{strokes = 2, club = 1, penaltyUntil = 0, boostUntil = 30, nextPower = 0,
					aimEffect = 2, wildAim = true,
					position = ball, velocity = ball, orientation = {x = 0, y = 0, z = 1, w = 0},
					angularVelocity = ball, checkpoint = ball, items = {1}, scores = {}}},
				field = {iceUntil = 32, windUntil = 0, windX = 0, windZ = 0, pickups = {34}, bumpers = {}},
			}
			local data = checkpoints.encode(state)
			local loaded = assert(checkpoints.decode(data, holes, 3, 12, powers))
			assert(loaded.playTime == 27.5 and loaded.players[1].velocity.z == 4 and loaded.field.pickups[1] == 34)
			assert(loaded.players[1].orientation.z == 1 and loaded.players[1].angularVelocity.y == 3)
			assert(loaded.players[1].aimEffect == 2 and loaded.players[1].wildAim)
			assert(checkpoints.encode(loaded) == data and not loaded.restartHole)
			state.field.pickups = {34, 0, 0, 0, 0}
			for _, version in ipairs({"clover-5", "clover-6"}) do
				local old = checkpoints.decode(checkpoints.encode(state):gsub("^clover%-7", version), holes, 3, 12, powers)
				assert(old and old.restartHole)
			end
			state.field.pickups = {34}
			assert(checkpoints.decode(data:sub(1, -3), holes, 3, 12, powers) == nil)
			assert(checkpoints.decode(data .. " invalid", holes, 3, 12, powers) == nil)
			state.players[1].angularVelocity = {x = 20, y = 20, z = 20}
			assert(checkpoints.decode(checkpoints.encode(state), holes, 3, 12, powers) == nil)
		end
	)");
}

TEST_F(LUAApiTest, testMinigolfShotPower) {
	scenegraph::SceneGraph graph;
	run(graph, fileToString("putt.lua") + R"(
		function main()
			local direction = g_vec3.new(1, 0, 0)
			for i, speed in ipairs({26, 45, 20}) do
				local shot = shotVelocity({}, clubs[i], direction, 1)
				assert(shot.x == speed and shot.z == 0)
				assert(shotVelocity({}, clubs[i], direction, 0.5).x == speed / 2)
			end
			assert(shotVelocity({}, clubs[3], direction, 1).y == 6.5)
		end
	)");
}

TEST_F(LUAApiTest, testMinigolfOverlappingLanding) {
	const core::String source = fileToString("putt.lua");
	ASSERT_FALSE(source.empty());
	scenegraph::SceneGraph graph;
	run(graph, source + R"(
		function main()
			local function ball(x)
				local node = {x = x}
				function node:physicsState() return self.x, 5.51, 0, 0, 0, 0, true end
				function node:physicsContacts() return false, true, false, false end
				function node:physicsCollisionMask(mask) self.mask = mask end
				return {node = node, strokes = 1, teeProtected = true, verticalSpeed = 0}
			end
			phase, playTime, activeHole = "playing", 0, {cup = g_vec3.new(50, 5, 0)}
			players, playerCount = {ball(26.4), ball(26.5)}, 2
			selected, turnTaken = 1, true
			setBallCollisions(true)
			fixedTick(1/120)
			assert(selected == 2 and players[2].ready)
			assert(players[1].node.mask == terrainLayer and players[2].node.mask == terrainLayer)
			players[2].node.x = 28
			fixedTick(1/120)
			assert(players[1].node.mask == terrainLayer + ballLayer)
			assert(players[2].node.mask == terrainLayer + ballLayer)
			local hits = 0
			sounds = {ball = {playSound = function() hits = hits + 1 end}}
			for i = 1, 60 do playContactSound(players[1], i/120, true, true, false, true) end
			assert(hits == 1)
			playContactSound(players[1], 1, true, true, false, true)
			assert(hits == 2)
		end
	)");
}

TEST_F(LUAApiTest, testMinigolfAimPowers) {
	const core::String source = fileToString("powerups.lua");
	ASSERT_FALSE(source.empty());
	scenegraph::SceneGraph graph;
	run(graph, "local powers = (function()\n" + source + R"(
		end)()
		function main()
			local direction = g_vec3.new(1, 0, 0)
			local player = {ready = true, position = direction}
			local opponent = {}
			powers.resetPlayer(player)
			powers.resetPlayer(opponent)
			local aim = powers.aim
			local players = {player, opponent}
			local hole = {powers = {}}
			assert(powers.aimDirections(player, direction, math.pi / 2)[1].z > 0.1)
			player.items = {8, 7, 9}
			assert(powers.use(hole, player, 8, 0, 0, 2, players, 2, 1) == "scramble")
			assert(opponent.aimEffect == aim.split)
			local split = powers.aimDirections(opponent, direction, math.pi / 2)
			assert(#split == 3 and split[1].z < split[2].z and split[2].z < split[3].z)
			player.aimEffect = aim.split
			assert(powers.use(hole, player, 7, 0, 0, 0, players, 2, 2) == "focus")
			assert(player.aimEffect == aim.focus)
			assert(powers.aimDirections(player, direction, math.pi / 2)[1] == direction)
			assert(powers.use(hole, player, 9, 0, 0, 2, players, 2, 3) == "wild")
			assert(opponent.wildAim and powers.aimDirections(opponent, direction, math.pi / 2)[2].z > 0.8)
			opponent.aimEffect = aim.focus
			assert(powers.aimDirections(opponent, direction, math.pi / 2)[1] == direction)
		end
	)");
}

TEST_F(LUAApiTest, testRemoveSparseKeyFrame) {
	scenegraph::SceneGraph graph;
	run(graph, R"(
		function main(node, region, color)
			node:addKeyFrame(10)
			assert(not pcall(node.removeKeyFrame, node, -1))
			assert(not pcall(node.removeKeyFrame, node, 2))
			node:removeKeyFrameForFrame(10)
			assert(node:numKeyFrames() == 1 and node:hasKeyFrameForFrame(0))
		end
	)");
}

TEST_F(LUAApiTest, testInsertFirstKeyFrame) {
	scenegraph::SceneGraph graph;
	run(graph, R"(
		function main(node, region, color)
			assert(not pcall(node.addKeyFrame, node, -1))
			assert(not pcall(node.addKeyFrame, node, 10, 999))
			assert(node:numKeyFrames() == 1)
			node:addKeyFrame(10)
			node:removeKeyFrame(0)
			assert(node:addKeyFrame(0):index() == 0)
			assert(node:keyFrame(1):frame() == 10)
		end
	)");
}

TEST_F(LUAApiTest, testKeyFrameHandle) {
	scenegraph::SceneGraph graph;
	run(graph, R"(
		function main(node, region, color)
			local key = node:addKeyFrame(10)
			node:addKeyFrame(5)
			assert(key:index() == 2 and key:frame() == 10)
			local original = g_scenegraph.activeAnimation()
			assert(g_scenegraph.addAnimation("other"))
			assert(g_scenegraph.setAnimation("other"))
			assert(not pcall(key.frame, key))
			assert(g_scenegraph.setAnimation(original))
			node:removeKeyFrameForFrame(10)
			assert(not pcall(key.frame, key))
			assert(node:numKeyFrames() == 2)
		end
	)");
}

TEST_F(LUAApiTest, testVisitorError) {
	scenegraph::SceneGraph graph;
	run(graph, R"(
		function main(node, region, color)
			local v = node:volume()
			local calls = 0
			local marker = {}
			local function fail()
				calls = calls + 1
				error(marker)
			end
			local ok, err = pcall(v.visitSurface, v, fail)
			assert(not ok and err == marker and calls == 1)
			assert(v:visitSurface(function() end) > 1)
			ok, err = pcall(v.lineMarkSolid, v, 0, 0, 0, 0, 2, 0, 1, fail)
			assert(not ok and err == marker and calls == 2)
		end
	)");
}

TEST_F(LUAApiTest, testOwnedUserdata) {
	scenegraph::SceneGraph graph;
	run(graph, R"(
		function main(node, region, color)
			local p = g_palette.new()
			assert(p.__gc == nil and node.__gc == nil and region.__gc == nil)
			local gc = getmetatable(p).__gc
			assert(not pcall(gc, node:palette()))
			gc(p)
			gc(p)
			assert(not pcall(p.size, p))
			assert(node:palette():size() > 0)
		end
	)");
}

TEST_F(LUAApiTest, testSimilarBounds) {
	scenegraph::SceneGraph graph;
	run(graph, R"(
		function main(node, region, color)
			local p = node:palette()
			assert(not pcall(p.similar, p, 0, -1))
			assert(not pcall(p.similar, p, 0, p:size()))
			assert(not pcall(p.similar, p, nil, 1))
			assert(p:similar(0, 0) == nil)
		end
	)");
}

TEST_F(LUAApiTest, testLassoBounds) {
	scenegraph::SceneGraph graph;
	run(graph, R"(
		function main(node, region, color)
			local v = node:volume()
			local path = {{x=0,y=0,z=0}, {x=2,y=0,z=0}, {x=0,y=2,z=0}}
			assert(v:lassoContains(path, 0, 0, 0, 1))
			assert(not pcall(v.lassoContains, v, path, 0, 0, 3, 1))
			path[2].x = nil
			local ok, err = pcall(v.lassoContains, v, path, 0, 0, 0, 1)
			assert(not ok and err:find("path[2]", 1, true))
		end
	)");
}

TEST_F(LUAApiTest, testScriptIsolation) {
	scenegraph::SceneGraph graph;
	scenegraph::SceneGraphNode node(scenegraph::SceneGraphNodeType::Model);
	node.createVolume(_region);
	const int id = graph.emplace(core::move(node));
	LUAApi api(_testApp->filesystem());
	ASSERT_TRUE(api.init());
	ASSERT_TRUE(api.exec("function main(n) saved = n:volume() saved:setVoxel(0,0,0,3) end", graph, id, _region, {}));
	EXPECT_EQ(ScriptState::Finished, api.update(0));
	EXPECT_FALSE(api.dirtyRegions().empty());
	EXPECT_FALSE(api.exec("assert(saved == nil)", graph, id, _region, {}));
	LUAScript script;
	ASSERT_TRUE(api.reloadScriptParameters(script, "function arguments() return {{name='a',type='int'}} end"));
	ASSERT_EQ(1u, script.parameters.size());
	ASSERT_TRUE(api.reloadScriptParameters(script, "function main() end"));
	EXPECT_TRUE(script.parameters.empty());
	api.shutdown();
}

TEST_F(LUAApiTest, testSingleScriptLoad) {
	scenegraph::SceneGraph graph;
	run(graph, R"(
		local r = g_region.new(0,0,0,2,2,2)
		local calls = 0
		function arguments()
			calls = calls + 1
			return {{name="width", type="int", default=r:width()}}
		end
		function main(node, region, color, width)
			assert(calls == 1 and width == 3)
		end
	)");
}

TEST_F(LUAApiTest, testArgumentStackRollback) {
	lua::LUA state;
	palette::Palette palette;
	core::DynamicArray<LUAParameterDescription> params;
	params.emplace_back("count", "", "2", "", 0, 10, LUAParameterType::Integer);
	params.emplace_back("color", "", "invalid", "", 0, 0, LUAParameterType::HexColor);
	lua_pushinteger(state, 42);
	const int base = lua_gettop(state);
	for (int i = 0; i < 3; ++i) {
		EXPECT_FALSE(luaVoxel_pushargs(state, {}, params, palette));
		ASSERT_EQ(base, lua_gettop(state));
		EXPECT_EQ(42, lua_tointeger(state, -1));
	}
	lua_pop(state, 1);
}

TEST_F(LUAApiTest, testGeneratorDiagnostics) {
	scenegraph::SceneGraph graph;
	scenegraph::SceneGraphNode node(scenegraph::SceneGraphNodeType::Model);
	node.createVolume(_region);
	const int id = graph.emplace(core::move(node));
	LUAApi api(_testApp->filesystem());
	ASSERT_TRUE(api.init());
	LUAScript script;
	EXPECT_FALSE(api.reloadScriptParameters(script, "function arguments() error('metadata') end"));
	EXPECT_TRUE(api.error().contains("metadata"));
	EXPECT_FALSE(api.exec("function main(", graph, id, _region, {}));
	EXPECT_FALSE(api.error().empty());
	ASSERT_TRUE(api.exec("local function inner() error('boom') end function main() inner() end", graph, id, _region, {}));
	EXPECT_EQ(ScriptState::Error, api.update(0));
	EXPECT_TRUE(api.error().contains("boom"));
	EXPECT_TRUE(api.error().contains("stack traceback"));
	ASSERT_TRUE(api.exec("function main() error({}) end", graph, id, _region, {}));
	EXPECT_EQ(ScriptState::Error, api.update(0));
	EXPECT_TRUE(api.error().contains("Non-string"));
	ASSERT_TRUE(api.exec("function main() end", graph, id, _region, {}));
	EXPECT_EQ(ScriptState::Finished, api.update(0));
	EXPECT_TRUE(api.error().empty());
	api.shutdown();
}

TEST_F(LUAApiTest, testParameterValidation) {
	LUAApi api(_testApp->filesystem());
	ASSERT_TRUE(api.init());
	LUAScript script;
	EXPECT_FALSE(api.reloadScriptParameters(script, "function arguments() return {{name='k', type='interval'}} end"));
	EXPECT_TRUE(api.error().contains("Argument 1 ('k')"));
	EXPECT_FALSE(api.reloadScriptParameters(script, "function arguments() return {{name='k',type='int',min=5,max=4}} end"));
	EXPECT_TRUE(api.error().contains("min/max"));
	EXPECT_FALSE(api.reloadScriptParameters(script, "function arguments() return {{name='k',type='int',max=1e20}} end"));
	EXPECT_FALSE(api.reloadScriptParameters(script, "function arguments() return {{name='k',type='int',default=1.5}} end"));
	api.shutdown();
	scenegraph::SceneGraph graph;
	run(graph, R"(
		function arguments() return {{name='k',type='float',default=0.0000001}} end
		function main(node, region, color, k) assert(math.abs(k - 1e-7) < 1e-14) end
	)");
}

TEST_F(LUAApiTest, testEnumSelectionValidation) {
	lua::LUA state;
	palette::Palette palette;
	core::DynamicArray<LUAParameterDescription> params;
	params.emplace_back("mode", "", "a", "a,b", 0, 0, LUAParameterType::Enum);
	params.emplace_back("tags", "", "", "x;y", 0, 0, LUAParameterType::EnumMulti);
	core::String error;
	const int base = lua_gettop(state);
	EXPECT_FALSE(luaVoxel_pushargs(state, {"ab"}, params, palette, &error));
	EXPECT_TRUE(error.contains("Argument 1 ('mode')"));
	EXPECT_FALSE(luaVoxel_pushargs(state, {"b", "x,z"}, params, palette, &error));
	EXPECT_TRUE(error.contains("Argument 2 ('tags')"));
	EXPECT_TRUE(error.contains("'z'"));
	EXPECT_EQ(base, lua_gettop(state));
}

TEST_F(LUAApiTest, testNoiseCoordinates) {
	scenegraph::SceneGraph graph;
	const float expected = noise::fBm(math::Vec3f(0.25f, 0.5f, 0.75f), 3, 1.5f, 0.25f);
	run(graph, core::String::format(R"(
		function main()
			local n = g_noise
			local p = g_vec3.new(0.25, 0.5, 0.75)
			local f = n.fBm3(p, 3, 1.5, 0.25)
			assert(math.abs(f - (%.9f)) < 0.000001)
			assert(f == n.fBm3(0.25, 0.5, 0.75, 3, 1.5, 0.25))
			assert(n.voronoi(p, 1.5, 7, false) == n.voronoi(0.25, 0.5, 0.75, 1.5, 7, false))
			assert(n.ridgedMF3(p, 0.75, 3) == n.ridgedMF3(0.25, 0.5, 0.75, 0.75, 3))
			assert(n.swissTurbulence(g_vec2.new(0.25, 0.5), 0.8, 2) == n.swissTurbulence(0.25, 0.5, 0.8, 2))
			assert(not pcall(n.noise2, {}))
			assert(not pcall(n.fBm3, p, -1))
		end
	)", expected));
}

TEST_F(LUAApiTest, testColorBounds) {
	scenegraph::SceneGraph graph;
	run(graph, R"(
		function main(node, region, color)
			local p, v = node:palette(), node:volume()
			p:setColor(255, 255, 0, 0, 255)
			v:setVoxel(0, 0, 0, 255)
			assert(v:voxel(0, 0, 0) == 255)
			assert(not pcall(v.setVoxel, v, 0, 0, 0, 256))
			assert(not pcall(v.setVoxel, v, 0, 0, 0, -2))
			assert(not pcall(p.setColor, p, 0, -1, 0, 0))
			assert(not pcall(p.setColor, p, 0, 0, 0, 0, 256))
			assert(not pcall(p.rgba, p, 256))
			v:setVoxel(0, 0, 0, -1)
			assert(v:voxel(0, 0, 0) == -1)
			local args = {[23]=256}
			assert(not pcall(g_algorithm.genland, table.unpack(args, 1, 23)))
		end
	)");
}

TEST_F(LUAApiTest, testRequiredStrings) {
	scenegraph::SceneGraph graph;
	run(graph, R"(
		function main(node, region, color)
			local v = node:volume()
			assert(not pcall(node.setName, node, nil))
			assert(node:name() == "belt")
			assert(not pcall(v.importHeightmap, v, {}))
			assert(not pcall(v.importColoredHeightmap, v, nil))
		end
	)");
}

TEST_F(LUAApiTest, testTextRendering) {
	scenegraph::SceneGraph graph;
	run(graph, R"(
		function main(node, region, color)
			local v = node:volume()
			assert(not pcall(v.text, v, nil, "A"))
			assert(not pcall(v.text, v, "font.ttf", {}))
			local font = g_font.new("font.ttf")
			assert(not pcall(font.dimensions, font, "A", 256))
			local r = g_region.new(0,0,0,63,31,1)
			local a = g_scenegraph.new("a", r):volume()
			local b = g_scenegraph.new("b", r):volume()
			a:text("font.ttf", "AB", 0, 0, 0, 16, 1, 2)
			local advance = font:render(b, "AB", 0, 0, 0, 16, 1, 0, 2)
			assert(advance > 4)
			assert(advance == font:render(v, "AB", 0, 0, 0, 16, 1, 0, 0) + 4)
			local count = a:visitSurface(function(x,y,z) assert(a:voxel(x,y,z) == b:voxel(x,y,z)) end)
			assert(count > 0 and count == b:visitSurface(function() end))
		end
	)");
}

TEST_F(LUAApiTest, testOwnedAndBorrowedMethods) {
	lua::LUA state;
	luaVoxel_prepareState(state);
	using namespace scenegraph;
	const struct {
		const char *borrowed;
		const char *owned;
		const char *method;
	} types[] = {
		{luaVoxel_metaregion(), luaVoxel_metaregion_gc(), "width"},
		{luaVoxel_metapalette(), luaVoxel_metapalette_gc(), "setColor"},
		{luaVoxel_metanormalpalette(), luaVoxel_metanormalpalette_gc(), "normal"}
	};
	for (int i = 0; i < lengthof(types); ++i) {
		const lua_CFunction help = clua_getjsonhelp(state, types[i].borrowed, types[i].method);
		EXPECT_NE(nullptr, help);
		EXPECT_EQ(help, clua_getjsonhelp(state, types[i].owned, types[i].method));
	}
	EXPECT_EQ(nullptr, clua_getjsonhelp(state, luaVoxel_metaregion(), "setMins"));
	EXPECT_NE(nullptr, clua_getjsonhelp(state, luaVoxel_metaregion_gc(), "setMins"));
}

TEST_F(LUAApiTest, testReferenceTarget) {
	scenegraph::SceneGraph graph;
	run(graph, R"(
		function main(node, region, color)
			assert(node:referenceUUID() == nil and node:referenceId() == nil)
			local ref = node:createReference()
			assert(ref:isReference() and ref:referenceUUID() == node:uuid())
			assert(ref:referenceId() == node:id())
			assert(#g_scenegraph.modelIds() == 2)
			assert(#g_scenegraph.modelIds(true) == 4)
			assert(#g_scenegraph.nodeIds() == 4)
			assert(not pcall(g_scenegraph.nodeIds, true))
			assert(g_scenegraph.getByUUID(ref:referenceUUID()):id() == node:id())
		end
	)");
}

TEST_F(LUAApiTest, testRemoveNodeProperty) {
	scenegraph::SceneGraph graph;
	run(graph, R"(
		function main(node, region, color)
			assert(not node:removeProperty("custom"))
			assert(node:setProperty("custom", "value"))
			assert(not node:setProperty("custom", "value"))
			assert(not pcall(node.setProperty, node, "", "bad"))
			assert(not pcall(node.property, node, "custom\0key"))
			assert(not pcall(node.setProperty, node, "custom", "bad\0value"))
			assert(node:property("custom") == "value")
			assert(node:removeProperty("custom"))
			assert(node:property("custom") == nil)
			assert(not node:removeProperty("custom"))
			assert(not pcall(node.removeProperty, node, ""))
		end
	)");
}

TEST_F(LUAApiTest, testRemoveAnimation) {
	scenegraph::SceneGraph graph;
	run(graph, R"(
		function main(node, region, color)
			local g = g_scenegraph
			local original = g.activeAnimation()
			local key = node:keyFrame(0)
			assert(not g.removeAnimation("missing"))
			assert(g.addAnimation("walk") and g.setAnimation("walk"))
			local walk = node:keyFrame(0)
			assert(g.removeAnimation("walk") and g.activeAnimation() == original)
			assert(not pcall(walk.frame, walk))
			assert(key:frame() == 0)
			assert(g.removeAnimation(original))
			assert(#g.animations() == 1 and g.hasAnimation(g.activeAnimation()))
			assert(not pcall(key.frame, key))
			assert(node:keyFrame(0):frame() == 0)
		end
	)");
}

TEST_F(LUAApiTest, testMetadataFailures) {
	LUAApi api(_testApp->filesystem());
	ASSERT_TRUE(api.init());
	LUAScript script;
	ASSERT_TRUE(api.reloadScriptParameters(script, "function description() return 'old' end"));
	EXPECT_FALSE(api.reloadScriptParameters(script, "arguments = 42"));
	EXPECT_TRUE(api.error().contains("arguments"));
	EXPECT_TRUE(script.desc.empty());
	EXPECT_FALSE(script.cached);
	EXPECT_FALSE(api.reloadScriptParameters(script, "function description() error('bad description') end"));
	EXPECT_TRUE(api.error().contains("bad description"));
	EXPECT_FALSE(api.reloadScriptParameters(script, "function description() return {} end"));
	EXPECT_TRUE(api.error().contains("string"));
	EXPECT_TRUE(api.reloadScriptParameters(script, "function main() end"));
	EXPECT_TRUE(api.error().empty());
	api.shutdown();
}

TEST_F(LUAApiTest, testGeneratorExample) {
	scenegraph::SceneGraph graph;
	run(graph, R"(
		function main(node, region, color)
			local p = region:mins()
			local detail = g_noise.fBm3(p.x, p.y, p.z, 3, 1.5, 0.25)
			local size = detail > 0 and 2 or 1
			g_shape.cube(node:volume(), p, size, size, size, color)
			assert(node:volume():voxel(p.x, p.y, p.z) == color)
		end
	)");
}

TEST_F(LUAApiTest, testMissingLookups) {
	scenegraph::SceneGraph graph;
	run(graph, R"(
		function main(node, region, color)
			assert(g_scenegraph.get(-1) == nil and g_scenegraph.get(99999) == nil)
			assert(g_scenegraph.getByName("missing") == nil)
			assert(node:property("missing") == nil)
			node:setProperty("empty", "")
			assert(node:property("empty") == "")
			local ref = node:createReference()
			assert(ref:palette() == nil and ref:volume() == nil and ref:region() == nil)
			assert(not pcall(g_scenegraph.get, {}))
		end
	)");
}

TEST_F(LUAApiTest, testExactKeyFrameLookup) {
	scenegraph::SceneGraph graph;
	run(graph, R"(
		function main(node, region, color)
			node:addKeyFrame(10)
			assert(node:keyFrame(-1) == nil and node:keyFrame(2) == nil)
			assert(node:keyFrameForFrame(5) == nil and not node:hasKeyFrameForFrame(5))
			assert(node:keyFrameForFrame(10):index() == 1)
		end
	)");
}

TEST_F(LUAApiTest, testNamedInterpolation) {
	scenegraph::SceneGraph graph;
	run(graph, R"(
		function main(node, region, color)
			assert(not pcall(node.addKeyFrame, node, 10, 1))
			assert(not pcall(node.addKeyFrame, node, 10, "bad"))
			local key = node:addKeyFrame(10, "Instant")
			assert(key:interpolation() == "Instant")
			assert(not pcall(key.setInterpolation, key, 1))
			key:setInterpolation("Linear")
			assert(key:interpolation() == node:addKeyFrame(20):interpolation())
		end
	)");
}

TEST_F(LUAApiTest, testVoxelWriteResult) {
	scenegraph::SceneGraph graph;
	run(graph, R"(
		function main(node, region, color)
			local volume = node:volume()
			for _, v in ipairs({volume, g_sparsevolume.new()}) do
				assert(v:setVoxel(0, 0, 0, 5))
				assert(not v:setVoxel(0, 0, 0, 5))
				assert(v:setVoxel(0, 0, 0, 5, 2))
				assert(not v:setVoxel(0, 0, 0, 5, 2))
				assert(not pcall(v.setVoxel, v, 4294967296, 0, 0, 1))
			end
			assert(volume:setNormal(0, 0, 0, 4))
			assert(not volume:setNormal(0, 0, 0, 4))
			assert(volume:setSelected(0, 0, 0))
			assert(not volume:setSelected(0, 0, 0))
		end
	)");
}

TEST_F(LUAApiTest, testPaletteWriteResult) {
	scenegraph::SceneGraph graph;
	run(graph, R"(
		function main(node, region, color)
			local p = node:palette()
			assert(p:setColor(1, 10, 20, 30))
			assert(not p:setColor(1, 10, 20, 30, 255))
			assert(p:setColor(1, 10, 20, 30, 0))
		end
	)");
}

TEST_F(LUAApiTest, testPivotTranslationOption) {
	scenegraph::SceneGraph graph;
	run(graph, R"(
		function main(node, region, color)
			node:setPivot(0.5, 0.5, 0.5, false)
			assert(node:pivot().x == 0.5 and node:keyFrame(0):localTranslation().x == 0)
			node:setPivot(g_vec3.new(0, 0, 0), false)
			assert(node:pivot().x == 0 and node:keyFrame(0):localTranslation().x == 0)
		end
	)");
}

TEST_F(LUAApiTest, testOptionalBooleanArguments) {
	scenegraph::SceneGraph graph;
	run(graph, R"(
		function main(node, region, color)
			local v = node:volume()
			assert(not pcall(v.setSelected, v, 0, 0, 0, "false"))
			assert(not pcall(node.setPivot, node, 0, 0, 0, 1))
			assert(not pcall(g_noise.voronoi, 0, 0, 0, 1, 0, "true"))
			assert(g_noise.voronoi(0, 0, 0, 1, 0, nil) == g_noise.voronoi(0, 0, 0, 1, 0, true))
			assert(v:setSelected(0, 0, 0, nil))
			assert(v:setSelected(0, 0, 0, false))
		end
	)");
}

TEST_F(LUAApiTest, testInit) {
	LUAApi g(_testApp->filesystem());
	ASSERT_TRUE(g.init());
	g.shutdown();
}

TEST_F(LUAApiTest, testAddDataEmbedsSceneModule) {
	scenegraph::SceneGraph graph;
	const core::String luaMime = io::format::lua()->mimeType();
	run(graph, core::String::format(R"(
		function main()
			local data = g_scenegraph.addData("rules", "%s", "return { steps = 2 }", "scene-module")
			assert(data:name() == "rules")
			local asset = g_scenegraph.addData("asset", "application/octet-stream", "a\0b")
			assert(asset:name() == "asset")
		end
	)", luaMime.c_str()));
	const scenegraph::SceneGraphNodeData *module = graph.rootDataNode("rules");
	ASSERT_NE(nullptr, module);
	EXPECT_TRUE(module->isDataNode());
	EXPECT_EQ("scene-module", module->property(scenegraph::PropRole));
	EXPECT_EQ(luaMime, module->property(scenegraph::PropMimetype));
	const scenegraph::SceneGraphNodeData *asset = graph.rootDataNode("asset");
	ASSERT_NE(nullptr, asset);
	ASSERT_TRUE(asset->hasBlobData());
	ASSERT_EQ(3u, asset->blobData()->size());
	EXPECT_EQ(0u, asset->blobData()->data()[1]);
}

TEST_F(LUAApiTest, testPhysicsBodyProperties) {
	scenegraph::SceneGraph graph;
	run(graph, R"(
		function main(node)
			assert(node:physicsBodyType() == "none")
			assert(node:physicsBodyType("kinematic") == "kinematic")
			assert(not pcall(node.physicsMass, node, -1))
			assert(not pcall(node.physicsBounciness, node, 2))
			assert(node:physicsMass(2.5) == 2.5)
			assert(node:physicsBounciness(0.75) == 0.75)
			assert(node:physicsFriction(0.625) == 0.625)
		end
	)");
	const scenegraph::SceneGraphNode *node = graph.firstModelNode();
	ASSERT_NE(nullptr, node);
	EXPECT_EQ(scenegraph::PhysicsBodyType::Kinematic, node->physicsBodyType());
	EXPECT_FLOAT_EQ(2.5f, node->physicsMass());
	EXPECT_FLOAT_EQ(0.75f, node->physicsBounciness());
	EXPECT_FLOAT_EQ(0.625f, node->physicsFriction());
}

TEST_F(LUAApiTest, testExecute) {
	const core::String script = R"(
		function main(node, region, color)
			local w = region:width()
			local h = region:height()
			local d = region:depth()
			local x = region:x()
			local y = region:y()
			local z = region:z()
			local mins = region:mins()
			local maxs = region:maxs()
			local dim = maxs - mins
			node:volume():setVoxel(0, 0, 0, color)
			local hit = g_scenegraph.raycast(-1, 0.5, 0.5, 3, 0.5, 0.5)
			assert(hit == node:id())
			local match = node:palette():match(255, 0, 0)
			-- red matches palette index 37
			if match == 37 then
				node:volume():setVoxel(1, 0, 0, match)
			end
			local colors = node:palette():colors()
			local newpal = g_palette.new()
			newpal:load("built-in:minecraft")
			node:setPalette(newpal)
		end
	)";

	scenegraph::SceneGraph sceneGraph;
	run(sceneGraph, script);
	ASSERT_EQ(InitialSceneGraphModelSize, sceneGraph.size());
	voxel::RawVolume *volume = sceneGraph.node(sceneGraph.activeNodeUUID()).volume();
	EXPECT_EQ(42u, volume->voxel(0, 0, 0).getColor());
	EXPECT_NE(0u, volume->voxel(1, 0, 0).getColor());
}

TEST_F(LUAApiTest, testYield) {
	const core::String script = R"(
		function main(node, region, color)
			for i = 1, 5 do
				g_log.debug("Lua: Running step " .. i)
				assert(select("#", coroutine.yield(i, "ignored")) == 0)
			end
			return 1, 2
		end
		return "chunk result"
	)";

	scenegraph::SceneGraph sceneGraph;
	run(sceneGraph, script);
}

TEST_F(LUAApiTest, testArgumentInfo) {
	const core::String script = R"(
		function arguments()
			return {
					{ name = 'name', desc = 'desc', type = 'int' },
					{ name = 'name2', desc = 'desc2', type = 'float' }
				}
		end
	)";

	LUAApi g(_testApp->filesystem());
	ASSERT_TRUE(g.init());

	core::DynamicArray<LUAParameterDescription> params;
	EXPECT_TRUE(g.argumentInfo(script, params));
	ASSERT_EQ(2u, params.size());
	EXPECT_STREQ("name", params[0].name.c_str());
	EXPECT_STREQ("desc", params[0].description.c_str());
	EXPECT_EQ(LUAParameterType::Integer, params[0].type);
	EXPECT_STREQ("name2", params[1].name.c_str());
	EXPECT_STREQ("desc2", params[1].description.c_str());
	EXPECT_EQ(LUAParameterType::Float, params[1].type);
	g.shutdown();
}

TEST_F(LUAApiTest, testArgumentInfoEnumMulti) {
	const core::String script = R"(
		function arguments()
			return {
					{ name = 'tags', desc = 'tags', type = 'enummulti', enum = 'a,b,c', default = 'a,c' }
				}
		end
	)";

	LUAApi g(_testApp->filesystem());
	ASSERT_TRUE(g.init());

	core::DynamicArray<LUAParameterDescription> params;
	EXPECT_TRUE(g.argumentInfo(script, params));
	ASSERT_EQ(1u, params.size());
	EXPECT_STREQ("tags", params[0].name.c_str());
	EXPECT_EQ(LUAParameterType::EnumMulti, params[0].type);
	EXPECT_STREQ("a,b,c", params[0].enumValues.c_str());
	EXPECT_STREQ("a,c", params[0].defaultValue.c_str());
	g.shutdown();
}

TEST_F(LUAApiTest, testArgumentsEnumMulti) {
	const core::String script = R"(
		function arguments()
			return {
					{ name = 'tags', desc = 'tags', type = 'enummulti', enum = 'a,b,c' }
				}
		end

		function main(node, region, color, tags)
			if type(tags) ~= 'table' then
				error('Expected tags to be a table')
			end
			if #tags ~= 2 then
				error('Expected 2 tags')
			end
			if tags[1] ~= 'a' or tags[2] ~= 'c' then
				error('Unexpected tag values')
			end
		end
	)";

	core::DynamicArray<core::String> args;
	args.push_back("a,c");
	scenegraph::SceneGraph sceneGraph;
	run(sceneGraph, script, args);
}

TEST_F(LUAApiTest, testInvalidScalarArguments) {
	lua::LUA state;
	palette::Palette palette;
	core::DynamicArray<LUAParameterDescription> params;
	params.emplace_back("count", "", "2", "", 0, 10, LUAParameterType::Integer);
	params.emplace_back("ratio", "", "0.5", "", 0, 1, LUAParameterType::Float);
	params.emplace_back("flag", "", "false", "", 0, 1, LUAParameterType::Boolean);
	const int base = lua_gettop(state);
	EXPECT_FALSE(luaVoxel_pushargs(state, {"param1"}, params, palette));
	EXPECT_FALSE(luaVoxel_pushargs(state, {"0.5"}, params, palette));
	EXPECT_FALSE(luaVoxel_pushargs(state, {"2147483648"}, params, palette));
	EXPECT_FALSE(luaVoxel_pushargs(state, {"1", "param2"}, params, palette));
	EXPECT_FALSE(luaVoxel_pushargs(state, {"1", "0.2", "maybe"}, params, palette));
	EXPECT_EQ(base, lua_gettop(state));
}

TEST_F(LUAApiTest, testArguments) {
	const core::String script = R"(
		function arguments()
			return {
					{ name = 'name', desc = 'desc', type = 'int' },
					{ name = 'name2', desc = 'desc2', type = 'float' }
				}
		end

		function main(node, region, color, name, name2)
			assert(name == 12 and math.type(name) == "integer")
			assert(name2 == 3.5)
		end
	)";

	core::DynamicArray<core::String> args;
	args.push_back("12");
	args.push_back("3.5");
	scenegraph::SceneGraph sceneGraph;
	run(sceneGraph, script, args);
}

TEST_F(LUAApiTest, testSceneGraph) {
	const core::String script = R"(
		function main(node, region, color)
			local model = g_scenegraph.get()
			model:setName("foobar")
			model:volume():setVoxel(0, 0, 0, color)
		end
	)";
	scenegraph::SceneGraph sceneGraph;
	run(sceneGraph, script);
}

TEST_F(LUAApiTest, testImageAsPlane) {
	const core::String script = R"(
		function main(node, region, color)
			local pal = g_palette.new()
			pal:load("built-in:minecraft")
			local stream = g_io.sysopen("test-heightmap.png")
			local image = g_import.image("test-heightmap.png", stream)
			g_import.imageAsPlane(image, pal)
		end
	)";
	scenegraph::SceneGraph sceneGraph;
	run(sceneGraph, script);
}

TEST_F(LUAApiTest, testImagePixelAccess) {
	const core::String script = R"(
		function main(node, region, color)
			local stream = g_io.sysopen("test-heightmap.png")
			local image = g_import.image("test-heightmap.png", stream)
			local w = image:width()
			local h = image:height()
			if w <= 0 then
				error('Expected width > 0, got ' .. w)
			end
			if h <= 0 then
				error('Expected height > 0, got ' .. h)
			end
			local r, g, b, a = image:rgba(0, 0)
			if r < 0 or r > 255 then
				error('Invalid red value: ' .. r)
			end
			if g < 0 or g > 255 then
				error('Invalid green value: ' .. g)
			end
			if b < 0 or b > 255 then
				error('Invalid blue value: ' .. b)
			end
			if a < 0 or a > 255 then
				error('Invalid alpha value: ' .. a)
			end
		end
	)";
	scenegraph::SceneGraph sceneGraph;
	run(sceneGraph, script);
}

TEST_F(LUAApiTest, testShapeBezierHelpers) {
	const core::String script = R"(
		function main(node, region, color)
			local volume = node:volume()
			g_shape.stippledLine(volume, g_ivec3.new(3, 6, 7), g_ivec3.new(7, 6, 7), color, '10')
			g_shape.bezierSegment(volume, g_ivec3.new(1, 7, 1), g_ivec3.new(7, 7, 1), g_ivec3.new(4, 5, 1), color, '1')
		end
	)";

	scenegraph::SceneGraph sceneGraph;
	run(sceneGraph, script);
	voxel::RawVolume *volume = sceneGraph.node(sceneGraph.activeNodeUUID()).volume();
	ASSERT_NE(nullptr, volume);
	EXPECT_EQ(42u, volume->voxel(3, 6, 7).getColor());
	EXPECT_EQ(42u, volume->voxel(5, 6, 7).getColor());
	EXPECT_EQ(42u, volume->voxel(7, 6, 7).getColor());
	EXPECT_FALSE(voxel::isBlocked(volume->voxel(4, 6, 7).getMaterial()));

	const math::Bezier<int> bezier(math::Vec3i(1, 7, 1), math::Vec3i(7, 7, 1), math::Vec3i(4, 5, 1));
	const math::Vec3i bezierMid = bezier.getPoint(0.5f);
	EXPECT_EQ(42u, volume->voxel(bezierMid).getColor());
}

TEST_F(LUAApiTest, testKeyFrames) {
	const core::String script = R"(
		function main(node, region, color)
			local kf = node:keyFrame(0)
			if kf:frame() ~= 0 then
				error('Expected frame 0')
			end
			kf:setVisible(false)
			node:addKeyFrame(2):setVisible(true)
			node:addKeyFrame(3):setVisible(false)
			if not g_scenegraph.addAnimation("test") then
				error('Failed to add animation')
			end
			if not g_scenegraph.setAnimation("test") then
				error('Failed to activate animation')
			end
		end
	)";
	scenegraph::SceneGraph sceneGraph;
	run(sceneGraph, script);
	ASSERT_TRUE(sceneGraph.setAnimation("Default"));
	const scenegraph::SceneGraphNode &node = sceneGraph.node(sceneGraph.activeNode());
	EXPECT_FALSE(sceneGraph.visibleForFrame(node, 0));
	EXPECT_TRUE(sceneGraph.visibleForFrame(node, 2));
	EXPECT_FALSE(sceneGraph.visibleForFrame(node, 3));
}

TEST_F(LUAApiTest, testAnimationEvents) {
	scenegraph::SceneGraph graph;
	run(graph, R"(
		function main(node)
			assert(not pcall(function() node:keyFrame(0):setEventEnabled(true) end))
			local emitter = g_scenegraph.new("Emitter", "ParticleEmitter")
			local key = emitter:addKeyFrame(6)
			assert(not key:eventEnabled())
			key:setEventEnabled(true)
			assert(key:eventEnabled())
			assert(not emitter:addKeyFrame(7):eventEnabled())
		end
	)");
	const scenegraph::AnimationEvents events = graph.animationEvents(0, 7);
	ASSERT_EQ(1u, events.size());
	EXPECT_EQ(6, events.front().frame);
}

TEST_F(LUAApiTest, testNodePivot) {
	const core::String script = R"(
		function main(node, region, color)
			node:setPivot(0.5, 0.5, 0.5)
			local p = node:pivot()
			if math.abs(p.x - 0.5) > 0.001 then error('pivot x') end
			if math.abs(p.y - 0.5) > 0.001 then error('pivot y') end
			if math.abs(p.z - 0.5) > 0.001 then error('pivot z') end
		end
	)";
	scenegraph::SceneGraph sceneGraph;
	run(sceneGraph, script);
}

TEST_F(LUAApiTest, testNodeSetPivotCompensation) {
	const core::String script = R"(
		function main(node, region, color)
			-- initial pivot is (0,0,0), local translation is (0,0,0)
			local kf = node:keyFrameForFrame(0)
			local t0 = kf:localTranslation()
			if math.abs(t0.x) > 0.001 or math.abs(t0.y) > 0.001 or math.abs(t0.z) > 0.001 then
				error('initial translation should be 0,0,0')
			end

			-- set pivot to center: (0.5, 0.5, 0.5)
			-- region is 8x8x8 so delta * size = (0.5*8, 0.5*8, 0.5*8) = (4, 4, 4)
			node:setPivot(0.5, 0.5, 0.5)

			-- translation should be compensated by (4, 4, 4)
			local kf2 = node:keyFrameForFrame(0)
			local t1 = kf2:localTranslation()
			if math.abs(t1.x - 4.0) > 0.001 then error('compensated x: ' .. t1.x) end
			if math.abs(t1.y - 4.0) > 0.001 then error('compensated y: ' .. t1.y) end
			if math.abs(t1.z - 4.0) > 0.001 then error('compensated z: ' .. t1.z) end
		end
	)";
	scenegraph::SceneGraph sceneGraph;
	run(sceneGraph, script);
}

TEST_F(LUAApiTest, testNodeNumKeyFrames) {
	const core::String script = R"(
		function main(node, region, color)
			local n = node:numKeyFrames()
			if n ~= 1 then error('expected 1 keyframe, got ' .. n) end
			node:addKeyFrame(10)
			n = node:numKeyFrames()
			if n ~= 2 then error('expected 2 keyframes, got ' .. n) end
		end
	)";
	scenegraph::SceneGraph sceneGraph;
	run(sceneGraph, script);
}

TEST_F(LUAApiTest, testNodeChildren) {
	const core::String script = R"(
		function main(node, region, color)
			local children = node:childIds()
			-- belt node has head as child (see test setup)
			if #children ~= 1 then error('expected 1 child, got ' .. #children) end
			local child = g_scenegraph.get(children[1])
			if child == nil then error('child ID did not resolve') end
			assert(node:id() == child:parentId())
			assert(g_scenegraph.get(0):parentId() == nil)
		end
	)";
	scenegraph::SceneGraph sceneGraph;
	run(sceneGraph, script);
}

TEST_F(LUAApiTest, testNodeRegion) {
	const core::String script = R"(
		function main(node, region, color)
			local r = node:region()
			if r:width() ~= 8 then error('expected width 8, got ' .. r:width()) end
			if r:height() ~= 8 then error('expected height 8, got ' .. r:height()) end
			if r:depth() ~= 8 then error('expected depth 8, got ' .. r:depth()) end
		end
	)";
	scenegraph::SceneGraph sceneGraph;
	run(sceneGraph, script);
}

TEST_F(LUAApiTest, testSceneGraphAnimations) {
	const core::String script = R"(
		function main(node, region, color)
			local anims = g_scenegraph.animations()
			if #anims < 1 then error('expected at least 1 animation') end
			g_scenegraph.addAnimation("extra")
			anims = g_scenegraph.animations()
			local found = false
			for _, name in ipairs(anims) do
				if name == "extra" then found = true end
			end
			if not found then error('animation extra not found') end
		end
	)";
	scenegraph::SceneGraph sceneGraph;
	run(sceneGraph, script);
}

TEST_F(LUAApiTest, testQuatSlerp) {
	const core::String script = R"(
		function main(node, region, color)
			local a = g_quat.new()
			local b = g_quat.rotateX(1.0)
			local mid = g_quat.slerp(a, b, 0.5)
			if mid.w == nil then error('slerp failed') end
		end
	)";
	scenegraph::SceneGraph sceneGraph;
	run(sceneGraph, script);
}

TEST_F(LUAApiTest, testQuatConjugate) {
	const core::String script = R"(
		function main(node, region, color)
			local q = g_quat.rotateY(1.0)
			local c = g_quat.conjugate(q)
			-- conjugate negates xyz, keeps w
			if math.abs(c.w - q.w) > 0.001 then error('conjugate w differs') end
			if math.abs(c.y + q.y) > 0.001 then error('conjugate y not negated') end
		end
	)";
	scenegraph::SceneGraph sceneGraph;
	run(sceneGraph, script);
}

TEST_F(LUAApiTest, testQuatFromAxisAngle) {
	const core::String script = R"(
		function main(node, region, color)
			local axis = g_ivec3.new(0, 1, 0)
			local q = g_quat.fromAxisAngle(axis, math.pi / 2.0)
			if q.w == nil then error('fromAxisAngle failed') end
			-- 90 degree rotation around Y: w should be ~0.707
			if math.abs(q.w - 0.707) > 0.01 then error('unexpected w: ' .. q.w) end
		end
	)";
	scenegraph::SceneGraph sceneGraph;
	run(sceneGraph, script);
}

TEST_F(LUAApiTest, testSceneGraphNewNode) {
	const core::String script = R"(
		function main(node, region, color)
			local region = g_region.new(0, 0, 0, 1, 1, 1)
			local model = g_scenegraph.new("test", region, false)
			model:setName("foobar")
			model:volume():setVoxel(0, 0, 0, color)
		end
	)";
	scenegraph::SceneGraph sceneGraph;
	run(sceneGraph, script);
}

TEST_F(LUAApiTest, DISABLED_testDownloadAndImport) {
	voxelformat::FormatConfig::init();
	scenegraph::SceneGraph sceneGraph;
	const core::String script = R"(
		function main(node, region, color)
			local stream = g_http.get('https://raw.githubusercontent.com/vengi-voxel/vengi/master/data/tests/rgb.qb')
			if stream == nil then
				error('Failed to download')
			end
			g_import.scene('test.qb', stream)
		end
	)";
	run(sceneGraph, script);
}

TEST_F(LUAApiTest, testSceneImportPreservesHierarchyWithParent) {
	voxelformat::FormatConfig::init();
	scenegraph::SceneGraph graph;
	run(graph, R"(
		function main()
			local holder = g_scenegraph.new('asset-anchor', 'Group', true)
			local before = {}
			for _, id in ipairs(g_scenegraph.nodeIds()) do
				before[id] = true
			end
			assert(not pcall(g_import.scene, 'cube.qb', nil, 999999))
			g_import.scene('cube.qb', nil, holder:id())
			local found = false
			for _, id in ipairs(g_scenegraph.nodeIds()) do
				if not before[id] then
					local child = g_scenegraph.get(id)
					if child:parentId() == holder:id() then
						found = true
					end
				end
				before[id] = true
			end
			assert(found, 'explicit import parent was ignored')
			g_import.scene('cube.qb')
			found = false
			for _,id in ipairs(g_scenegraph.nodeIds()) do
				if not before[id] and g_scenegraph.get(id):parentId() == g_scenegraph.get(0):id() then
					found = true
				end
			end
			assert(found, 'default imports must remain root-relative')
		end
	)");
}

TEST_F(LUAApiTest, testScriptCompaction) {
	scenegraph::SceneGraph sceneGraph;
	runFile(sceneGraph, "compaction.lua");
}

TEST_F(LUAApiTest, testScriptCover) {
	scenegraph::SceneGraph sceneGraph;
	runFile(sceneGraph, "cover.lua");
}

TEST_F(LUAApiTest, testScriptDeleteRGB) {
	scenegraph::SceneGraph sceneGraph;
	runFile(sceneGraph, "delete-rgb.lua");
}

TEST_F(LUAApiTest, testScriptErode) {
	scenegraph::SceneGraph sceneGraph;
	runFile(sceneGraph, "erode.lua");
}

TEST_F(LUAApiTest, testScriptFillHollow) {
	scenegraph::SceneGraph sceneGraph;
	runFile(sceneGraph, "fillhollow.lua");
}

TEST_F(LUAApiTest, testScriptFillz) {
	scenegraph::SceneGraph sceneGraph;
	runFile(sceneGraph, "fillz.lua");
}

TEST_F(LUAApiTest, testScriptGradient) {
	scenegraph::SceneGraph sceneGraph;
	runFile(sceneGraph, "gradient.lua");
}

TEST_F(LUAApiTest, testScriptGrass) {
	scenegraph::SceneGraph sceneGraph;
	runFile(sceneGraph, "grass.lua");
}

TEST_F(LUAApiTest, testScriptGrid) {
	scenegraph::SceneGraph sceneGraph;
	runFile(sceneGraph, "grid.lua");
}

TEST_F(LUAApiTest, testScriptLegoStuds) {
	scenegraph::SceneGraph sceneGraph;
	runFile(sceneGraph, "lego_studs.lua");
}

TEST_F(LUAApiTest, testScriptMaze) {
	scenegraph::SceneGraph sceneGraph;
	runFile(sceneGraph, "maze.lua");
}

TEST_F(LUAApiTest, testScriptMove) {
	scenegraph::SceneGraph sceneGraph;
	runFile(sceneGraph, "move.lua", {"1", "1", "1"});
	scenegraph::SceneGraphNode *model = sceneGraph.firstModelNode();
	ASSERT_NE(nullptr, model);
	for (int i = 0; i < lengthof(voxels); ++i) {
		EXPECT_TRUE(voxel::isBlocked(model->volume()->voxel(voxels[i] + 1).getMaterial()));
		EXPECT_TRUE(voxel::isAir(model->volume()->voxel(voxels[i]).getMaterial()));
	}
}

TEST_F(LUAApiTest, testScriptNoiseBuiltin) {
	scenegraph::SceneGraph sceneGraph;
	runFile(sceneGraph, "noise-builtin.lua", {}, true);
}

// requires a meshy api key https://www.meshy.ai/
TEST_F(LUAApiTest, DISABLED_testScriptMeshy) {
	voxelformat::FormatConfig::init();
	scenegraph::SceneGraph sceneGraph;
	runFile(sceneGraph, "meshy.lua", {}, false);
}

TEST_F(LUAApiTest, testScriptNoise) {
	scenegraph::SceneGraph sceneGraph;
	runFile(sceneGraph, "noise.lua", {}, true);
}

TEST_F(LUAApiTest, testScriptPlanet) {
	scenegraph::SceneGraph sceneGraph;
	runFile(sceneGraph, "planet.lua", {}, true);
}

TEST_F(LUAApiTest, testScriptPyramid) {
	scenegraph::SceneGraph sceneGraph;
	runFile(sceneGraph, "pyramid.lua", {}, true);
}

TEST_F(LUAApiTest, testScriptReplaceColor) {
	scenegraph::SceneGraph sceneGraph;
	runFile(sceneGraph, "replacecolor.lua");
}

TEST_F(LUAApiTest, testScriptFlatten) {
	scenegraph::SceneGraph sceneGraph;
	runFile(sceneGraph, "flatten.lua");
}

TEST_F(LUAApiTest, testScriptReplacePalette) {
	scenegraph::SceneGraph sceneGraph;
	runFile(sceneGraph, "replacepalette.lua", {"built-in:minecraft"});
}

TEST_F(LUAApiTest, testScriptResize) {
	scenegraph::SceneGraph sceneGraph;
	runFile(sceneGraph, "resize.lua");
	scenegraph::SceneGraphNode *model = sceneGraph.firstModelNode();
	ASSERT_NE(nullptr, model);
	const voxel::Region &region = model->region();
	EXPECT_EQ(region.getLowerCorner(), _region.getLowerCorner());
	EXPECT_EQ(region.getUpperCorner(), _region.getUpperCorner() + 1);
}

TEST_F(LUAApiTest, MultipleVolumeViewsFollowReplacementsAndCannotRestoreFreedStorageOnGC) {
	scenegraph::SceneGraph sceneGraph;
	run(sceneGraph,R"(
function main(node,region,color)
    local first=node:volume()
    local second=node:volume()
    second:resize(2,1,1)
    first:setVoxel(9,0,0,7)
    assert(second:voxel(9,0,0)==7)
    first:resize(1,0,0)
    second:setVoxel(10,0,0,8)
    assert(first:voxel(10,0,0)==8)
    first=nil
    collectgarbage('collect')
    assert(second:voxel(10,0,0)==8)
    second=nil
    collectgarbage('collect')
    assert(node:volume():voxel(10,0,0)==8)
end
)",{},true);
	const auto *model=sceneGraph.firstModelNode();ASSERT_NE(nullptr,model);
	EXPECT_EQ(11,model->region().getWidthInVoxels());
	EXPECT_EQ(8,model->volume()->voxel(10,0,0).getColor());
}

TEST_F(LUAApiTest, testScriptSimilarColor) {
	scenegraph::SceneGraph sceneGraph;
	runFile(sceneGraph, "similarcolor.lua");
}

TEST_F(LUAApiTest, testScriptSlice) {
	scenegraph::SceneGraph sceneGraph;
	runFile(sceneGraph, "slice.lua", {"1", "1", "1"});
	const uint32_t slices = _region.getWidthInVoxels() * _region.getHeightInVoxels() * _region.getDepthInVoxels();
	EXPECT_EQ(slices + InitialSceneGraphModelSize, sceneGraph.size(scenegraph::SceneGraphNodeType::Model));
}

TEST_F(LUAApiTest, testScriptSplitColor) {
	scenegraph::SceneGraph sceneGraph;
	runFile(sceneGraph, "splitcolor.lua");
	EXPECT_EQ(InitialSceneGraphModelSize + 2u, sceneGraph.nodeSize());
}

TEST_F(LUAApiTest, testScriptSplitObjects) {
	scenegraph::SceneGraph sceneGraph;
	runFile(sceneGraph, "splitobjects.lua");
}

TEST_F(LUAApiTest, testScriptAnimate) {
	scenegraph::SceneGraph sceneGraph;
	runFile(sceneGraph, "animate.lua");
}

TEST_F(LUAApiTest, testScriptRopeIK) {
	scenegraph::SceneGraph graph;
	runFile(graph, "rope.lua", {"8", "3", "2", "40", "20"});
	graph.updateTransforms();
	const scenegraph::SceneGraphNode *anchor = graph.findNodeByName("Rope Link 1");
	const scenegraph::SceneGraphNode *tip = graph.findNodeByName("Rope Tip");
	const scenegraph::SceneGraphNode *target = graph.findNodeByName("Rope Target");
	ASSERT_NE(nullptr, anchor);
	ASSERT_NE(nullptr, tip);
	ASSERT_NE(nullptr, target);
	ASSERT_TRUE(anchor->isIKAnchor());
	ASSERT_TRUE(tip->hasIKConstraint());
	EXPECT_EQ(target->uuid(), tip->ikConstraint()->effectorUUID);
	EXPECT_EQ(3u, target->keyFrames().size());
	EXPECT_EQ(42, anchor->volume()->voxel(0,0,0).getColor());
	for (int frame : {0, 5, 10, 20}) {
		graph.buildFrameTransforms(frame);
		const math::Vec3f end = graph.transformForFrame(*tip, frame).worldTranslation();
		const math::Vec3f goal = graph.transformForFrame(*target, frame).worldTranslation();
		EXPECT_LT(math::distance(end, goal), 0.3f) << frame;
	}
}

TEST_F(LUAApiTest, testIKConstraint) {
	scenegraph::SceneGraph sceneGraph;
	run(sceneGraph, R"(
		function main(node)
			local target = g_scenegraph.new("IK target", "Point", true, 0)
			assert(node:ikConstraint() == nil)
			node:setIKConstraint({effector=target:id(), anchor=true, visible=false, rollMin=0, rollMax=1,
				swingLimits={{yaw=0.1,pitch=0.2,radius=0.3},{yaw=0.2,pitch=0.3,radius=0.4}}})
			local constraint = node:ikConstraint()
			assert(constraint.effector==target:id() and constraint.anchor and not constraint.visible)
			assert(constraint.rollMin==0 and constraint.rollMax==1 and #constraint.swingLimits==2)
			assert(math.abs(constraint.swingLimits[2].radius-0.4)<0.001)
			assert(not pcall(function() node:setIKConstraint({effector=node:id()}) end))
			assert(not pcall(function() node:setIKConstraint({swingLimits={{radius=0.3},{radius=-1}}}) end))
			assert(node:ikConstraint().effector==target:id())
			node:removeIKConstraint()
			assert(node:ikConstraint()==nil)
		end
	)");
}

TEST_F(LUAApiTest, testScriptAnimExportImport) {
	const core::String &exportScript = fileToString("anim_export.lua");
	ASSERT_FALSE(exportScript.empty()) << "Could not load anim_export.lua";
	const core::String &importScript = fileToString("anim_import.lua");
	ASSERT_FALSE(importScript.empty()) << "Could not load anim_import.lua";

	const voxel::Voxel voxel = voxel::createVoxel(voxel::VoxelType::Generic, 42);
	const math::Vec3f expectedTranslation0(1.0f, 2.0f, 3.0f);
	const math::Quatf expectedOrientation0 = math::Quatf::wxyz(0.707f, 0.0f, 0.707f, 0.0f);
	const math::Vec3f expectedTranslation1(4.0f, 5.0f, 6.0f);
	const math::Quatf expectedOrientation1 = math::Quatf::wxyz(0.707f, 0.0f, 0.0f, 0.707f);

	// Step 1: build a scene graph with animation keyframes from C++
	scenegraph::SceneGraph exportGraph;
	int beltNodeId;
	{
		scenegraph::SceneGraphNode node(scenegraph::SceneGraphNodeType::Model);
		node.createVolume(_region);
		node.setName("belt");
		beltNodeId = exportGraph.emplace(core::move(node));
		ASSERT_NE(beltNodeId, InvalidNodeId);
	}
	int headNodeId;
	{
		scenegraph::SceneGraphNode node(scenegraph::SceneGraphNodeType::Model);
		node.createVolume(_region);
		node.setName("head");
		headNodeId = exportGraph.emplace(core::move(node), beltNodeId);
		ASSERT_NE(headNodeId, InvalidNodeId);
	}

	// Add keyframes to belt node
	{
		scenegraph::SceneGraphNode &belt = exportGraph.node(beltNodeId);
		scenegraph::SceneGraphKeyFrame &kf0 = belt.keyFrame(0);
		kf0.transform().setLocalTranslation(expectedTranslation0);
		kf0.transform().setLocalOrientation(expectedOrientation0);
		scenegraph::KeyFrameIndex kf1Idx = belt.addKeyFrame(10);
		ASSERT_NE(kf1Idx, InvalidKeyFrame);
		scenegraph::SceneGraphKeyFrame &kf1 = belt.keyFrame(kf1Idx);
		kf1.transform().setLocalTranslation(expectedTranslation1);
		kf1.transform().setLocalOrientation(expectedOrientation1);
	}

	// Add a keyframe to head node
	{
		scenegraph::SceneGraphNode &head = exportGraph.node(headNodeId);
		scenegraph::SceneGraphKeyFrame &kf0 = head.keyFrame(0);
		kf0.transform().setLocalTranslation(math::Vec3f(7.0f, 8.0f, 9.0f));
	}

	exportGraph.updateTransforms();

	// Step 2: run the export script
	{
		LUAApi g(_testApp->filesystem());
		ASSERT_TRUE(g.init());
		EXPECT_TRUE(g.exec(exportScript, exportGraph, beltNodeId, _region, voxel, {"test_anim_roundtrip.json"}));
		while (g.scriptStillRunning()) {
			_testApp->onFrame();
			if (_testApp->shouldQuit()) {
				break;
			}
			const ScriptState state = g.update(0.0001);
			EXPECT_NE(ScriptState::Error, state);
			EXPECT_NE(ScriptState::Inactive, state);
		}
		g.shutdown();
	}

	// Step 3: build a new scene graph with same node names but no animation
	scenegraph::SceneGraph importGraph;
	int importBeltId;
	{
		scenegraph::SceneGraphNode node(scenegraph::SceneGraphNodeType::Model);
		node.createVolume(_region);
		node.setName("belt");
		importBeltId = importGraph.emplace(core::move(node));
		ASSERT_NE(importBeltId, InvalidNodeId);
	}
	{
		scenegraph::SceneGraphNode node(scenegraph::SceneGraphNodeType::Model);
		node.createVolume(_region);
		node.setName("head");
		importGraph.emplace(core::move(node), importBeltId);
	}

	// Step 4: run the import script
	{
		LUAApi g(_testApp->filesystem());
		ASSERT_TRUE(g.init());
		EXPECT_TRUE(g.exec(importScript, importGraph, importBeltId, _region, voxel, {"test_anim_roundtrip.json"}));
		while (g.scriptStillRunning()) {
			_testApp->onFrame();
			if (_testApp->shouldQuit()) {
				break;
			}
			const ScriptState state = g.update(0.0001);
			EXPECT_NE(ScriptState::Error, state);
			EXPECT_NE(ScriptState::Inactive, state);
		}
		g.shutdown();
	}

	// Step 5: verify the imported keyframes
	{
		scenegraph::SceneGraphNode &belt = importGraph.node(importBeltId);
		ASSERT_GE(belt.keyFrames()->size(), 2u) << "Expected at least 2 keyframes after import";
		const scenegraph::SceneGraphKeyFrame &kf0 = belt.keyFrame(0);
		const math::Vec3f &t0 = kf0.transform().localTranslation();
		EXPECT_NEAR(t0.x, expectedTranslation0.x, 0.01f);
		EXPECT_NEAR(t0.y, expectedTranslation0.y, 0.01f);
		EXPECT_NEAR(t0.z, expectedTranslation0.z, 0.01f);
		const math::Quatf &o0 = kf0.transform().localOrientation();
		EXPECT_NEAR(o0.x, expectedOrientation0.x, 0.01f);
		EXPECT_NEAR(o0.y, expectedOrientation0.y, 0.01f);
		EXPECT_NEAR(o0.z, expectedOrientation0.z, 0.01f);
		EXPECT_NEAR(o0.w, expectedOrientation0.w, 0.01f);
		const scenegraph::SceneGraphKeyFrame &kf1 = belt.keyFrame(1);
		const math::Vec3f &t1 = kf1.transform().localTranslation();
		EXPECT_NEAR(t1.x, expectedTranslation1.x, 0.01f);
		EXPECT_NEAR(t1.y, expectedTranslation1.y, 0.01f);
		EXPECT_NEAR(t1.z, expectedTranslation1.z, 0.01f);
	}
}

TEST_F(LUAApiTest, testScriptThicken) {
	scenegraph::SceneGraph sceneGraph;
	runFile(sceneGraph, "thicken.lua");
}

TEST_F(LUAApiTest, testScriptAlign) {
	scenegraph::SceneGraph sceneGraph;
	runFile(sceneGraph, "align.lua");
}

TEST_F(LUAApiTest, testIdentifyBodyPart) {
	const core::String script = R"(
		function main(node, region, color)
			if g_scenegraph.identifyBodyPart("K_Arm_Left") ~= "left_arm" then
				error("identifyBodyPart failed")
			end
			if g_scenegraph.detectBodyPartSide("shoulder_r") ~= "right" then
				error("detectBodyPartSide failed")
			end
			if g_scenegraph.identifyBodyPart("nope") ~= nil then
				error("unknown name should be nil")
			end
		end
	)";
	scenegraph::SceneGraph sceneGraph;
	run(sceneGraph, script);
}

TEST_F(LUAApiTest, testScriptMandelbulb) {
	scenegraph::SceneGraph sceneGraph;
	runFile(sceneGraph, "mandelbulb.lua");
}

TEST_F(LUAApiTest, testScriptSmooth) {
	scenegraph::SceneGraph sceneGraph;
	runFile(sceneGraph, "smooth.lua");
}

TEST_F(LUAApiTest, testScriptRemapColors) {
	scenegraph::SceneGraph sceneGraph;
	runFile(sceneGraph, "remapcolors.lua");
}

TEST_F(LUAApiTest, testScriptGameoflife) {
	scenegraph::SceneGraph sceneGraph;
	runFile(sceneGraph, "gameoflife.lua");
}

TEST_F(LUAApiTest, testScriptNewelStair) {
	scenegraph::SceneGraph sceneGraph;
	runFile(sceneGraph, "newelstair.lua");
}

TEST_F(LUAApiTest, testScriptGenland) {
	scenegraph::SceneGraph sceneGraph;
	runFile(sceneGraph, "genland.lua", {"0", "64"});
}

TEST_F(LUAApiTest, testScriptShadow) {
	scenegraph::SceneGraph sceneGraph;
	runFile(sceneGraph, "shadow.lua");
}

TEST_F(LUAApiTest, testScriptClouds) {
	scenegraph::SceneGraph sceneGraph;
	runFile(sceneGraph, "clouds.lua");
}

TEST_F(LUAApiTest, testScriptHouse) {
	scenegraph::SceneGraph sceneGraph;
	runFile(sceneGraph, "house.lua", {"6", "6", "1", "3", "gable", "0", "1", "1", "2", "1", "2", "false", "1", "#C8B496", "#8B2500", "#8B7355", "#6B4226", "#87CEEB", "#8B8682", "#DEB887", "42"});
}

TEST_F(LUAApiTest, testSetVoxelUsesTransparentTypeForAlpha) {
	const core::String script = R"(
		function main(node, region, color)
			local r = g_region.new(0, 0, 0, 3, 3, 3)
			local n = g_scenegraph.new("AlphaTest", r)
			local pal = n:palette()
			local _, idx = pal:tryAdd(100, 180, 220, 120, false)
			pal:setColor(idx, 100, 180, 220, 120)
			n:volume():setVoxel(1, 1, 1, idx)
		end
	)";
	scenegraph::SceneGraph sceneGraph;
	run(sceneGraph, script);
	scenegraph::SceneGraphNode *n = sceneGraph.findNodeByName("AlphaTest");
	ASSERT_NE(nullptr, n);
	const voxel::Voxel &v = n->volume()->voxel(1, 1, 1);
	EXPECT_TRUE(voxel::isTransparent(v.getMaterial()));
	EXPECT_TRUE(n->palette().hasAlpha(v.getColor()));
}

TEST_F(LUAApiTest, testScriptPaletteBrighten) {
	scenegraph::SceneGraph sceneGraph;
	runFile(sceneGraph, "palette-brighten.lua");
}

// long runtime - thus disabled
TEST_F(LUAApiTest, DISABLED_testScriptAceOfSpadesRainbowTowers) {
	scenegraph::SceneGraph sceneGraph;
	runFile(sceneGraph, "aos_rainbow-towers.lua");
}

// long runtime - thus disabled
TEST_F(LUAApiTest, DISABLED_testScriptAceOfSpadesForestRiver) {
	scenegraph::SceneGraph sceneGraph;
	runFile(sceneGraph, "aos_forest-river.lua");
}

// long runtime - thus disabled
TEST_F(LUAApiTest, DISABLED_testScriptAceOfSpadesIncompleteFortress) {
	scenegraph::SceneGraph sceneGraph;
	runFile(sceneGraph, "aos_incomplete-fortress.lua");
}

// long runtime - thus disabled
TEST_F(LUAApiTest, DISABLED_testScriptAceOfSpadesSlope) {
	scenegraph::SceneGraph sceneGraph;
	runFile(sceneGraph, "aos_slope.lua");
}

// long runtime - thus disabled
TEST_F(LUAApiTest, DISABLED_testScriptAceOfSpadesCaves) {
	scenegraph::SceneGraph sceneGraph;
	runFile(sceneGraph, "aos_caves.lua");
}

TEST_F(LUAApiTest, testScriptImageAsVolume) {
	{
		scenegraph::SceneGraph sceneGraph;
		runFile(sceneGraph, "imageasvolume.lua", {"test-heightmap.png"});
	}
	{
		scenegraph::SceneGraph sceneGraph;
		runFile(sceneGraph, "imageasvolume.lua", {"test-heightmap.png", "test-heightmap-dm.png"});
	}
}

TEST_F(LUAApiTest, testTreeCube) {
	scenegraph::SceneGraph sceneGraph;
	runFile(sceneGraph, "tree_cube.lua", {"10", "2", "10", "10", "10", "#8B4513", "#2E6B14"});
}

TEST_F(LUAApiTest, testTreeCubeSideCubes) {
	scenegraph::SceneGraph sceneGraph;
	runFile(sceneGraph, "tree_cubesidecubes.lua", {"10", "2", "10", "10", "10", "#8B4513", "#2E6B14"});
}

TEST_F(LUAApiTest, testTreeDome) {
	scenegraph::SceneGraph sceneGraph;
	runFile(sceneGraph, "tree_dome.lua", {"10", "2", "10", "10", "10", "#8B4513", "#2E6B14"});
}

TEST_F(LUAApiTest, testTreeDomeHanging) {
	scenegraph::SceneGraph sceneGraph;
	runFile(sceneGraph, "tree_domehanging.lua", {"10", "2", "10", "10", "10", "10", "5", "10", "1", "#8B4513", "#2E6B14"});
}

TEST_F(LUAApiTest, testTreeCone) {
	scenegraph::SceneGraph sceneGraph;
	runFile(sceneGraph, "tree_cone.lua", {"10", "2", "10", "10", "10", "#8B4513", "#2E6B14"});
}

TEST_F(LUAApiTest, testTreeEllipsis) {
	scenegraph::SceneGraph sceneGraph;
	runFile(sceneGraph, "tree_ellipsis.lua", {"10", "2", "10", "10", "10", "#8B4513", "#2E6B14"});
}

TEST_F(LUAApiTest, testTreeBranchEllipsis) {
	scenegraph::SceneGraph sceneGraph;
	runFile(sceneGraph, "tree_branchellipsis.lua", {"10", "2", "10", "10", "10", "5", "5", "#8B4513", "#2E6B14"});
}

TEST_F(LUAApiTest, testTreePalm) {
	scenegraph::SceneGraph sceneGraph;
	runFile(sceneGraph, "tree_palm.lua");
}

TEST_F(LUAApiTest, testTreePalmRoyal) {
	scenegraph::SceneGraph sceneGraph;
	runFile(sceneGraph, "tree_palm.lua", {"royal"});
}

TEST_F(LUAApiTest, testTreePalmFan) {
	scenegraph::SceneGraph sceneGraph;
	runFile(sceneGraph, "tree_palm.lua", {"fan"});
}

TEST_F(LUAApiTest, testTreePalmDate) {
	scenegraph::SceneGraph sceneGraph;
	runFile(sceneGraph, "tree_palm.lua", {"date"});
}

TEST_F(LUAApiTest, testTreeFir) {
	scenegraph::SceneGraph sceneGraph;
	runFile(sceneGraph, "tree_fir.lua");
}

TEST_F(LUAApiTest, testTreeHawthorn) {
	scenegraph::SceneGraph sceneGraph;
	runFile(sceneGraph, "tree_hawthorn.lua");
}

TEST_F(LUAApiTest, testTreeBonsai) {
	scenegraph::SceneGraph sceneGraph;
	runFile(sceneGraph, "tree_bonsai.lua");
}

TEST_F(LUAApiTest, testMushroom) {
	scenegraph::SceneGraph sceneGraph;
	runFile(sceneGraph, "mushroom.lua");
}

TEST_F(LUAApiTest, testMushroomShelf) {
	scenegraph::SceneGraph sceneGraph;
	runFile(sceneGraph, "mushroom.lua", {"shelf"});
}

TEST_F(LUAApiTest, testMushroomTall) {
	scenegraph::SceneGraph sceneGraph;
	runFile(sceneGraph, "mushroom.lua", {"tall"});
}

TEST_F(LUAApiTest, testMushroomPuffball) {
	scenegraph::SceneGraph sceneGraph;
	runFile(sceneGraph, "mushroom.lua", {"puffball"});
}

TEST_F(LUAApiTest, testMushroomMorel) {
	scenegraph::SceneGraph sceneGraph;
	runFile(sceneGraph, "mushroom.lua", {"morel"});
}

TEST_F(LUAApiTest, testTreeAraucaria) {
	scenegraph::SceneGraph sceneGraph;
	runFile(sceneGraph, "tree_araucaria.lua");
}

TEST_F(LUAApiTest, testTreeBaobab) {
	scenegraph::SceneGraph sceneGraph;
	runFile(sceneGraph, "tree_baobab.lua");
}

TEST_F(LUAApiTest, testDesertRocks) {
	scenegraph::SceneGraph sceneGraph;
	runFile(sceneGraph, "desertrocks.lua");
}

TEST_F(LUAApiTest, testPotPlant) {
	scenegraph::SceneGraph sceneGraph;
	runFile(sceneGraph, "potplant.lua");
}

TEST_F(LUAApiTest, testPotPlantFern) {
	scenegraph::SceneGraph sceneGraph;
	runFile(sceneGraph, "potplant.lua", {"fern", "12", "10", "3", "round", "4", "6", "5", "#2E6B14", "#E91E63", "#A0522D", "#5C4033", "42"});
}

TEST_F(LUAApiTest, testPotPlantCactus) {
	scenegraph::SceneGraph sceneGraph;
	runFile(sceneGraph, "potplant.lua", {"cactus", "15", "8", "4", "square", "4", "6", "3", "#2E6B14", "#E91E63", "#A0522D", "#5C4033", "42"});
}

TEST_F(LUAApiTest, testPotPlantFlower) {
	scenegraph::SceneGraph sceneGraph;
	runFile(sceneGraph, "potplant.lua", {"flower", "10", "8", "3", "tall", "4", "6", "7", "#2E6B14", "#E91E63", "#A0522D", "#5C4033", "42"});
}

TEST_F(LUAApiTest, testPotPlantBush) {
	scenegraph::SceneGraph sceneGraph;
	runFile(sceneGraph, "potplant.lua", {"bush", "10", "10", "4", "bowl", "4", "6", "5", "#2E6B14", "#E91E63", "#A0522D", "#5C4033", "42"});
}

TEST_F(LUAApiTest, testTreePine) {
	scenegraph::SceneGraph sceneGraph;
	runFile(sceneGraph, "tree_pine.lua");
}

TEST_F(LUAApiTest, testTreeBlackWillow) {
	scenegraph::SceneGraph sceneGraph;
	runFile(sceneGraph, "tree_blackwillow.lua");
}

TEST_F(LUAApiTest, testTreeRedMaple) {
	scenegraph::SceneGraph sceneGraph;
	runFile(sceneGraph, "tree_redmaple.lua");
}

TEST_F(LUAApiTest, testTreeTulip) {
	scenegraph::SceneGraph sceneGraph;
	runFile(sceneGraph, "tree_tulip.lua");
}

TEST_F(LUAApiTest, testTreeButternut) {
	scenegraph::SceneGraph sceneGraph;
	runFile(sceneGraph, "tree_butternut.lua");
}

TEST_F(LUAApiTest, testTreeBalsamFir) {
	scenegraph::SceneGraph sceneGraph;
	runFile(sceneGraph, "tree_balsamfir.lua");
}

TEST_F(LUAApiTest, testTreeAmericanElm) {
	scenegraph::SceneGraph sceneGraph;
	runFile(sceneGraph, "tree_americanelm.lua");
}

TEST_F(LUAApiTest, testTreeAmericanBeech) {
	scenegraph::SceneGraph sceneGraph;
	runFile(sceneGraph, "tree_americanbeech.lua");
}

TEST_F(LUAApiTest, testTreeCherry) {
	scenegraph::SceneGraph sceneGraph;
	runFile(sceneGraph, "tree_cherry.lua");
}

TEST_F(LUAApiTest, testTreeBirch) {
	scenegraph::SceneGraph sceneGraph;
	runFile(sceneGraph, "tree_birch.lua");
}

TEST_F(LUAApiTest, testColosseum) {
	scenegraph::SceneGraph sceneGraph;
	runFile(sceneGraph, "colosseum.lua");
}

TEST_F(LUAApiTest, testPaletteExtendedBindings) {
	const core::String script = R"(
		function main(node, region, color)
			local pal = node:palette()
			local name = pal:name()
			local hash = pal:hash()
			local size = pal:size()
			assert(size > 0, "palette size should be > 0")

			-- test hasColor, tryAdd, colorName, setColorName
			pal:setColor(0, 255, 0, 0, 255)
			local hasRed = pal:hasColor(255, 0, 0)
			assert(hasRed, "palette should have red")

			pal:setColorName(0, "MyRed")
			local cname = pal:colorName(0)
			assert(cname == "MyRed", "color name should be MyRed")

			-- test palette name
			pal:setName("TestPalette")
			assert(pal:name() == "TestPalette", "palette name should be TestPalette")

			-- test hasAlpha, hasEmit, hasMaterials
			local alpha = pal:hasAlpha(0)
			local emit = pal:hasEmit(0)
			local mats = pal:hasMaterials()
			local freeSlot = pal:hasFreeSlot()

			pal:setMaterialType(0, "Glass")
			assert(pal:materialType(0) == "Glass", "material type should be Glass")
			assert(pal:material(0, "indexOfRefraction") > 1.4, "glass should default ior to 1.5")
			pal:setMaterialType(0, 1)
			assert(pal:materialType(0) == "Metal", "material type should be Metal")

			-- test exchange and copy
			pal:setColor(1, 0, 255, 0, 255)
			pal:exchange(0, 1)
			local r, g, b, a = pal:rgba(0)
			assert(r == 0 and g == 255 and b == 0, "exchange should swap colors")
			pal:copy(0, 2)

			-- test brighter/darker/warmer/colder
			pal:brighter(0.1)
			pal:darker(0.1)
			pal:warmer(5)
			pal:colder(5)
			pal:changeIntensity(1.0)

			-- test contrastStretching and whiteBalance
			pal:contrastStretching()
			pal:whiteBalance()

			-- test setSize and fill
			pal:setSize(10)
			assert(pal:size() == 10, "size should be 10")
			pal:fill()

			-- test new palette
			local newpal = g_palette.new()
			newpal:setSize(4)
			newpal:setColor(0, 255, 0, 0, 255)
			newpal:setColor(1, 0, 255, 0, 255)
			newpal:setColor(2, 0, 0, 255, 255)
			newpal:setColor(3, 128, 128, 128, 255)
			local added, idx = newpal:tryAdd(64, 64, 64)
		end
	)";
	scenegraph::SceneGraph sceneGraph;
	run(sceneGraph, script);
}

TEST_F(LUAApiTest, testNormalPaletteBindings) {
	const core::String script = R"(
		function main(node, region, color)
			-- test creation
			local npal = g_normalpalette.new()
			npal:load("built-in:tiberiansun")
			assert(npal:size() > 0, "size should be > 0")

			-- test name
			npal:setName("TestNormals")
			assert(npal:name() == "TestNormals", "name should be TestNormals")

			-- test hash
			local hash = npal:hash()

			-- test set/get normal
			npal:setNormal(0, 0.0, 1.0, 0.0)
			local n = npal:normal(0)
			-- check that it's roughly (0, 1, 0)
			assert(n.y > 0.9, "normal y should be close to 1.0")

			-- test closest match
			local idx = npal:match(0.0, 1.0, 0.0)

			-- test tostring
			local str = tostring(npal)

			-- test node normal palette
			node:setNormalPalette(npal)
			assert(node:hasNormalPalette(), "node should have normal palette")
			local npal2 = node:normalPalette()
			assert(npal2:size() > 0, "node normal palette size should be > 0")
		end
	)";
	scenegraph::SceneGraph sceneGraph;
	run(sceneGraph, script);
}

TEST_F(LUAApiTest, testVolumeWrapperNormals) {
	const core::String script = R"(
		function main(node, region, color)
			local volume = node:volume()
			local mins = region:mins()
			local x = mins.x
			local y = mins.y
			local z = mins.z

			-- setVoxel with normal parameter
			volume:setVoxel(x, y, z, 1, 5)
			local c = volume:voxel(x, y, z)
			assert(c == 1, "color should be 1, got " .. tostring(c))
			local n = volume:normal(x, y, z)
			assert(n == 5, "normal should be 5, got " .. tostring(n))

			-- setNormal on existing voxel
			volume:setNormal(x, y, z, 10)
			n = volume:normal(x, y, z)
			assert(n == 10, "normal should be 10 after setNormal, got " .. tostring(n))

			-- setNormal on air voxel should return false
			local airx = x + 100
			local result = volume:setNormal(airx, y, z, 1)
			assert(not result, "setNormal on air should return false")

			-- normal of air voxel should be 0 (NO_NORMAL)
			n = volume:normal(airx, y, z)
			assert(n == 0, "normal of air should be 0, got " .. tostring(n))
		end
	)";
	scenegraph::SceneGraph sceneGraph;
	run(sceneGraph, script);
}

TEST_F(LUAApiTest, testVoxelUtilBindings) {
	const core::String script = R"(
		function main(node, region, color)
			local volume = node:volume()
			local mins = region:mins()
			local maxs = region:maxs()
			local x = mins.x
			local y = mins.y
			local z = mins.z

			-- test fill
			volume:fill(5)
			local c = volume:voxel(x, y, z)
			assert(c == 5, "fill color should be 5, got " .. tostring(c))

			-- test isEmpty after fill
			assert(not volume:isEmpty(), "volume should not be empty after fill")

			-- test clear
			volume:clear()
			c = volume:voxel(x, y, z)
			assert(c == -1, "voxel should be air (-1) after clear, got " .. tostring(c))

			-- test isEmpty after clear
			assert(volume:isEmpty(), "volume should be empty after clear")

			-- test isTouching
			volume:setVoxel(x, y, z, 1)
			local touching = volume:isTouching(x + 1, y, z)
			assert(touching, "position adjacent to voxel should be touching")

			-- test fill with overwrite=false
			volume:fill(10, false)
			c = volume:voxel(x, y, z)
			assert(c == 1, "fill with overwrite=false should not overwrite existing voxel, got " .. tostring(c))
		end
	)";
	scenegraph::SceneGraph sceneGraph;
	run(sceneGraph, script);
}

TEST_F(LUAApiTest, testVolumeMergeBinding) {
	const core::String script = R"(
		function main(node, region, color)
			local volume = node:volume()
			local mins = region:mins()
			local x = mins.x
			local y = mins.y
			local z = mins.z

			-- set a voxel in the source
			volume:setVoxel(x, y, z, 3)

			-- create a second node and merge into it
			local newNode = g_scenegraph.new("merge_target", region)
			local newVolume = newNode:volume()

			-- merge source into dest
			local count = newVolume:merge(volume)
			assert(count > 0, "merge should have copied at least 1 voxel, got " .. tostring(count))
			local c = newVolume:voxel(x, y, z)
			assert(c == 3, "merged voxel color should be 3, got " .. tostring(c))
		end
	)";
	scenegraph::SceneGraph sceneGraph;
	run(sceneGraph, script);
}

TEST_F(LUAApiTest, testVolumeRotateDegrees) {
	const core::String script = R"(
		function main(node, region, color)
			local volume = node:volume()
			local mins = region:mins()
			volume:setVoxel(mins.x, mins.y, mins.z, 1)
			volume:rotateDegrees(90, 0, 0)
		end
	)";
	scenegraph::SceneGraph sceneGraph;
	run(sceneGraph, script);
}

TEST_F(LUAApiTest, testVolumeScaleUp) {
	const core::String script = R"(
		function main(node, region, color)
			local volume = node:volume()
			local mins = region:mins()
			volume:setVoxel(mins.x, mins.y, mins.z, 1)
			volume:scaleUp()
			local r = volume:region()
			local s = r:size()
			-- after scaling up, the dimensions should be doubled
			assert(s.x > 0, "scaleUp should produce a valid volume")
		end
	)";
	scenegraph::SceneGraph sceneGraph;
	run(sceneGraph, script);
}

TEST_F(LUAApiTest, testVolumeScaleDown) {
	const core::String script = R"(
		function main(node, region, color)
			local volume = node:volume()
			-- fill a 2x2x2 area
			local mins = region:mins()
			volume:setVoxel(mins.x, mins.y, mins.z, 1)
			volume:setVoxel(mins.x + 1, mins.y, mins.z, 1)
			volume:setVoxel(mins.x, mins.y + 1, mins.z, 1)
			volume:setVoxel(mins.x + 1, mins.y + 1, mins.z, 1)
			volume:setVoxel(mins.x, mins.y, mins.z + 1, 1)
			volume:setVoxel(mins.x + 1, mins.y, mins.z + 1, 1)
			volume:setVoxel(mins.x, mins.y + 1, mins.z + 1, 1)
			volume:setVoxel(mins.x + 1, mins.y + 1, mins.z + 1, 1)
			volume:scaleDown()
		end
	)";
	scenegraph::SceneGraph sceneGraph;
	run(sceneGraph, script);
}

TEST_F(LUAApiTest, testVolumeDownsampleOpaque) {
	const core::String script = R"lua(
		function main(node, region, color)
			local pal = node:palette()
			pal:setColor(1, 255, 0, 0, 255)
			pal:setColor(2, 0, 255, 0, 128)
			local volume = node:volume()
			volume:clear()
			volume:setVoxel(2, 4, 6, 1)
			volume:setVoxel(6, 6, 6, 2)
			volume:downsampleOpaque()
			local r1 = volume:region()
			local s1 = r1:size()
			assert(s1.x == 4 and s1.y == 4 and s1.z == 4, "expected 4x4x4 region after lod 1")
			assert(volume:voxel(1, 2, 3) == 1, "expected opaque voxel at (1, 2, 3)")
			assert(volume:voxel(3, 3, 3) == -1, "expected transparent voxel to be skipped")
			volume:downsampleOpaque(2)
			local r2 = volume:region()
			local s2 = r2:size()
			assert(s2.x == 1 and s2.y == 1 and s2.z == 1, "expected 1x1x1 region after lod 2")
			assert(volume:voxel(0, 0, 0) == 1, "expected opaque voxel at (0, 0, 0)")
			local okNeg = pcall(function() volume:downsampleOpaque(-1) end)
			assert(not okNeg, "negative lod must fail")
			local okLarge = pcall(function() volume:downsampleOpaque(31) end)
			assert(not okLarge, "lod >= 31 must fail")
		end
	)lua";
	scenegraph::SceneGraph sceneGraph;
	run(sceneGraph, script);
}

TEST_F(LUAApiTest, testVolumeScale) {
	const core::String script = R"(
		function main(node, region, color)
			local volume = node:volume()
			local mins = region:mins()
			volume:setVoxel(mins.x, mins.y, mins.z, 1)
			volume:scale(2.0)
			local r = volume:region()
			local s = r:size()
			assert(s.x > 0, "scale should produce a valid volume")
		end
	)";
	scenegraph::SceneGraph sceneGraph;
	run(sceneGraph, script);
}

TEST_F(LUAApiTest, testVolumeRemapToPalette) {
	const core::String script = R"(
		function main(node, region, color)
			local volume = node:volume()
			local mins = region:mins()
			volume:setVoxel(mins.x, mins.y, mins.z, 1)
			local oldPal = node:palette()
			local newPal = g_palette.new()
			newPal:load("built-in:nippon")
			volume:remapToPalette(oldPal, newPal)
		end
	)";
	scenegraph::SceneGraph sceneGraph;
	run(sceneGraph, script);
}

TEST_F(LUAApiTest, testVolumeRenderToImage) {
	const core::String script = R"(
		function main(node, region, color)
			local volume = node:volume()
			local mins = region:mins()
			volume:setVoxel(mins.x, mins.y, mins.z, 1)
			local img = volume:renderToImage("front")
			assert(img ~= nil, "renderToImage should return an image")
			local w = img:width()
			local h = img:height()
			assert(w > 0, "image width should be > 0, got " .. tostring(w))
			assert(h > 0, "image height should be > 0, got " .. tostring(h))
		end
	)";
	scenegraph::SceneGraph sceneGraph;
	run(sceneGraph, script);
}

TEST_F(LUAApiTest, testVolumeRenderIsometricImage) {
	const core::String script = R"(
		function main(node, region, color)
			local volume = node:volume()
			local mins = region:mins()
			volume:setVoxel(mins.x, mins.y, mins.z, 1)
			local img = volume:renderIsometricImage("front")
			assert(img ~= nil, "renderIsometricImage should return an image")
			local w = img:width()
			local h = img:height()
			assert(w > 0, "image width should be > 0, got " .. tostring(w))
			assert(h > 0, "image height should be > 0, got " .. tostring(h))
		end
	)";
	scenegraph::SceneGraph sceneGraph;
	run(sceneGraph, script);
}

TEST_F(LUAApiTest, testLSystemGenerate) {
	const core::String script = R"(
		function main(node, region, color)
			local volume = node:volume()
			g_lsystem.generate(volume, "F", "{ F FF[+F][-F] }", color, 25.0, 1.0, 1.0, 0.5, 2, 4.0, 0, 0, 0)
		end
	)";
	scenegraph::SceneGraph sceneGraph;
	run(sceneGraph, script);
}

TEST_F(LUAApiTest, testLSystemOptions) {
	const core::String script = R"(
		function main(node, region, color)
			local volume = node:volume()
			g_lsystem.generate(volume, "FFF", "", 1, 25, 3, 1, 0.5, 0, 1, 0, 0, 0,
				{lengthScale = 0.5, minLength = 1, angleVariation = 0, seed = 42, leafColor = 2})
			assert(volume:voxel(0, 6, 0) == 1, "Expected decaying segment endpoint")
			assert(volume:voxel(0, 7, 0) == -1, "Expected length decay to stop before 7")
			g_lsystem.generate(volume, "L", "", 1, 25, 1, 1, 0.5, 0, 1, 5, 5, 5,
				{leafColor = 2})
			assert(volume:voxel(5, 5, 5) == 2, "Expected separate leaf color")
		end
	)";
	scenegraph::SceneGraph sceneGraph;
	run(sceneGraph, script);
}

TEST_F(LUAApiTest, testLSystemTemplates) {
	const core::String script = R"(
		function main(node, region, color)
			local templates = g_lsystem.templates()
			assert(#templates > 0, "Expected at least one template")
			local t = templates[1]
			assert(t.name ~= nil, "Expected template name")
			assert(t.axiom ~= nil, "Expected template axiom")
			assert(t.rules ~= nil, "Expected template rules")
			assert(t.angle ~= nil, "Expected template angle")
			assert(t.iterations ~= nil, "Expected template iterations")
			assert(t.lengthScale == 1, "Expected constant default length")
			assert(t.seed == 1, "Expected reproducible default seed")
			assert(t.leafColor == -1, "Expected current voxel for leaves")
			assert(t.angleVariation == 0, "Expected no default variation")
		end
	)";
	scenegraph::SceneGraph sceneGraph;
	run(sceneGraph, script);
}

TEST_F(LUAApiTest, testLSystemCommands) {
	const core::String script = R"(
		function main(node, region, color)
			local commands = g_lsystem.commands()
			assert(#commands > 0, "Expected at least one command")
			local c = commands[1]
			assert(c.command ~= nil, "Expected command character")
			assert(c.description ~= nil, "Expected command description")
		end
	)";
	scenegraph::SceneGraph sceneGraph;
	run(sceneGraph, script);
}

TEST_F(LUAApiTest, testLSystemTemplateGenerate) {
	const core::String script = R"(
		function main(node, region, color)
			local volume = node:volume()
			local templates = g_lsystem.templates()
			local t = templates[1]
			g_lsystem.generate(volume, t.axiom, t.rules, color, t.angle, t.length, t.width, t.widthIncrement, t.iterations, t.leafRadius, 0, 0, 0, t)
		end
	)";
	scenegraph::SceneGraph sceneGraph;
	run(sceneGraph, script);
}

TEST_F(LUAApiTest, testSparseVolume) {
	const core::String script = R"(
		function main(node, region, color)
			local sv = g_sparsevolume.new()
			if not sv:empty() then
				error('Expected empty sparse volume')
			end

			sv:setVoxel(1, 2, 3, color)
			if sv:empty() then
				error('Expected non-empty sparse volume')
			end
			if sv:size() ~= 1 then
				error('Expected size 1, got ' .. sv:size())
			end

			local c = sv:voxel(1, 2, 3)
			if c ~= color then
				error('Expected color ' .. color .. ', got ' .. c)
			end

			local empty = sv:voxel(0, 0, 0)
			if empty ~= -1 then
				error('Expected -1 for air voxel, got ' .. empty)
			end

			local r = sv:region()
			if r:width() ~= 1 or r:height() ~= 1 or r:depth() ~= 1 then
				error('Unexpected region size')
			end

			sv:clear()
			if not sv:empty() then
				error('Expected empty after clear')
			end
		end
	)";
	scenegraph::SceneGraph sceneGraph;
	run(sceneGraph, script);
}

TEST_F(LUAApiTest, testSparseVolumeCopyToVolume) {
	const core::String script = R"(
		function main(node, region, color)
			local sv = g_sparsevolume.new()
			sv:setVoxel(0, 0, 0, color)
			sv:setVoxel(1, 0, 0, color)
			local volume = node:volume()
			sv:copyToVolume(volume)
			local c1 = volume:voxel(0, 0, 0)
			local c2 = volume:voxel(1, 0, 0)
			if c1 ~= color then
				error('Expected color after copy at 0,0,0')
			end
			if c2 ~= color then
				error('Expected color after copy at 1,0,0')
			end
		end
	)";
	scenegraph::SceneGraph sceneGraph;
	run(sceneGraph, script, {}, true);
}

TEST_F(LUAApiTest, testSparseVolumeCopyFromVolume) {
	const core::String script = R"(
		function main(node, region, color)
			local volume = node:volume()
			local sv = g_sparsevolume.new()
			sv:copyFromVolume(volume)
			-- the test volume has 6 voxels pre-set
			if sv:size() < 1 then
				error('Expected copied voxels, got size ' .. sv:size())
			end
		end
	)";
	scenegraph::SceneGraph sceneGraph;
	run(sceneGraph, script);
}

TEST_F(LUAApiTest, testSparseVolumeWithVolumeModule) {
	const core::String script = R"(
		local vol = require("modules.volume")

		function main(node, region, color)
			local sv = g_sparsevolume.new()
			sv:setVoxel(0, 0, 0, color)
			sv:setVoxel(1, 0, 0, color)
			sv:setVoxel(2, 0, 0, color)
			local r = sv:region()
			local count = 0
			local visitor = function(volume, x, y, z)
				count = count + 1
			end
			local condition = function(volume, x, y, z)
				return volume:voxel(x, y, z) ~= -1
			end
			vol.conditionYXZ(sv, r, visitor, condition)
			if count ~= 3 then
				error('Expected 3 voxels visited, got ' .. count)
			end
		end
	)";
	scenegraph::SceneGraph sceneGraph;
	run(sceneGraph, script);
}

TEST_F(LUAApiTest, testScriptTerrainColoring) {
	scenegraph::SceneGraph sceneGraph;
	runFile(sceneGraph, "terrain-coloring.lua");
}

TEST_F(LUAApiTest, testRemoveUnusedColors) {
	const core::String script = R"(
		function main(node, region, color)
			local ok = node:removeUnusedColors(true)
			assert(ok, "removeUnusedColors should succeed")
			local size = node:palette():size()
			assert(size >= 1, "palette should keep used colors, got " .. tostring(size))
			assert(size < 256, "palette should be compacted, got " .. tostring(size))
		end
	)";
	scenegraph::SceneGraph sceneGraph;
	run(sceneGraph, script);
	scenegraph::SceneGraphNode &node = sceneGraph.node(sceneGraph.activeNode());
	EXPECT_LT(node.palette().colorCount(), palette::PaletteMaxColors);
	EXPECT_GE(node.palette().colorCount(), 1);
}

TEST_F(LUAApiTest, testLuaParameterEnumValues) {
	core::DynamicArray<core::String> tokens;
	luaParameterEnumValues("32, 64;128", tokens);
	ASSERT_EQ(3u, tokens.size());
	EXPECT_STREQ("32", tokens[0].c_str());
	EXPECT_STREQ("64", tokens[1].c_str());
	EXPECT_STREQ("128", tokens[2].c_str());
	luaParameterEnumValues("", tokens);
	EXPECT_TRUE(tokens.empty());
}

TEST_F(LUAApiTest, testScriptsJsonToStream) {
	LUAApi g(_testApp->filesystem());
	ASSERT_TRUE(g.init());
	io::BufferedReadWriteStream stream;
	ASSERT_TRUE(g.scriptsJsonToStream(stream));
	ASSERT_TRUE(stream.writeUInt8('\0'));
	ASSERT_NE(stream.getBuffer(), nullptr);
	const core::String json((const char *)stream.getBuffer());
	json::Json parsed = json::Json::parse(json);
	ASSERT_TRUE(parsed.isValid()) << json.substr(0, 200).c_str();
	ASSERT_TRUE(parsed.get("scripts").isArray());
	EXPECT_TRUE(json.contains("\"name\":\"cover.lua\"")) << json.substr(0, 400).c_str();
	EXPECT_TRUE(json.contains("\"valid\":true"));
	EXPECT_TRUE(json.contains("\"name\":\"genland.lua\""));
	EXPECT_TRUE(json.contains("\"enum\":[\"32\",\"64\",\"128\",\"256\",\"512\",\"1024\"]"));
	EXPECT_TRUE(json.contains("\"type\":\"hexcolor\""));
	g.shutdown();
}

TEST_F(LUAApiTest, testParticleEmitterNode) {
	scenegraph::SceneGraph graph;
	run(graph, R"(
		function main()
			local emitter = g_scenegraph.new('fx', 'ParticleEmitter', true)
			assert(emitter:isParticleEmitter(), 'expected particle emitter node')
			local found = false
			for _, id in ipairs(g_scenegraph.nodeIds()) do
				if id == emitter:id() then
					found = true
				end
			end
			assert(found, 'particle emitter missing from nodeIds')
		end
	)");
	EXPECT_EQ(1u, graph.size(scenegraph::SceneGraphNodeType::ParticleEmitter));
}

TEST_F(LUAApiTest, testCreateNodeWithExplicitParent) {
	scenegraph::SceneGraph sceneGraph;
	run(sceneGraph, R"(
		function main(node)
			local root = g_scenegraph.new("Lua group", "Group", false, node:id())
			assert(root:parentId() == node:id() and not root:isVisible())
			local child = g_scenegraph.new("Lua child", g_region.new(0, 0, 0, 1, 1, 1), true, root:id())
			assert(child:parentId() == root:id())
			assert(not pcall(g_scenegraph.new, "bad", true, "Group"))
			assert(not pcall(g_scenegraph.new, "bad", "All"))
			assert(not pcall(g_scenegraph.new, "bad", "Group", 1))
			local ok = pcall(g_scenegraph.new, "Invalid child", "Group", true, -999)
			assert(not ok)
		end
	)");
	const scenegraph::SceneGraphNode *group = sceneGraph.findNodeByName("Lua group");
	const scenegraph::SceneGraphNode *child = sceneGraph.findNodeByName("Lua child");
	ASSERT_NE(nullptr, group);
	ASSERT_NE(nullptr, child);
	EXPECT_EQ(group->uuid(), child->parentUUID());
	EXPECT_EQ(nullptr, sceneGraph.findNodeByName("Invalid child"));
}

} // namespace voxelgenerator
