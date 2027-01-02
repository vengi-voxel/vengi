/**
 * @file
 */
#include "app/benchmark/AbstractBenchmark.h"
#include "core/MD5.h"
#include "core/StringUtil.h"
#include "core/UUID.h"
#include "io/ScopedTempFile.h"
#include "palette/FormatConfig.h"
#include "palette/Palette.h"
#include "scenegraph/SceneGraphNodeData.h"
#include "scenegraph/SceneGraphNodeProperties.h"
#include "scenegraph/ScenePhysics.h"
#include "sceneruntime/SceneGraphLUA.h"

namespace scenegraph {
namespace {

enum class Mode { Scene, Window, Generator };

struct Binding {
	const char *call;
	int batch = 64;
	const char *setup = "";
	const char *label = nullptr;
};

constexpr int FreshScene = 0;

const Binding sharedBindings[] = {
	{"local n = i", 64, "", "baseline"},
	{"local n = i", 1, "", "baseline/single"},
	{"local n = i", FreshScene, "", "baseline/fresh"},
	{"g_scenegraph.align(1)", FreshScene},
	{"g_scenegraph.identifyBodyPart('left_hand')"},
	{"g_scenegraph.detectBodyPartSide('left_hand')"},
	{"g_scenegraph.identifyBodyPartSkipMessage()"},
	{"g_scenegraph.new('point','Point',true,0)", FreshScene},
	{"g_scenegraph.addData('asset','application/octet-stream','bytes')", FreshScene},
	{"g_scenegraph.updateTransforms()"},
	{"g_scenegraph.addAnimation('walk')", FreshScene},
	{"g_scenegraph.setAnimation(i%2==0 and animation or 'walk')", 16, "g_scenegraph.addAnimation('walk')"},
	{"g_scenegraph.duplicateAnimation(animation,'walk')", FreshScene},
	{"g_scenegraph.hasAnimation(animation)"},
	{"g_scenegraph.activeAnimation()"},
	{"g_scenegraph.animations()"},
	{"g_scenegraph.get(id)"},
	{"g_scenegraph.getByName('model')"},
	{"g_scenegraph.getByUUID(uuid)"},
	{"g_scenegraph.nodeIds()"},
	{"g_scenegraph.modelIds()"},
	{"g_scenegraph.data('sound')"},
	{"g_scenegraph.module('rules')", 64, "assert(g_scenegraph.module('rules'))"},
	{"g_scenegraph.simulationEnabled()"},
	{"g_scenegraph.physicsTriggerEvents()"},
	{"g_scenegraph.raycast(5,6,5,5,-1,5)"},
	{"g_scenegraph.queryAABB(0,0,0,8,4,8)"},
	{"g_scenegraph.querySphere(5,6,5,8)"},
	{"node:id()"},
	{"node:name()"},
	{"node:hide()", FreshScene},
	{"node:show()", FreshScene, "node:hide()"},
	{"node:isVisible()"},
	{"node:setVisible(i%2==0)"},
	{"node:uuid()"},
	{"node:property('key')"},
	{"node:setProperty('key',i%2==0 and 'first' or 'second')"},
	{"node:isModel()"},
	{"node:isReference()"},
	{"node:isPoint()"},
	{"node:isCamera()"},
	{"node:isParticleEmitter()"},
	{"node:isGroup()"},
	{"node:childIds()"},
	{"node:parentId()"},
	{"reference:referenceId()"},
	{"reference:referenceUUID()"},
	{"node:localPosition()"},
	{"node:worldPosition()"},
	{"node:setLocalPosition(i%2,0,0)"},
	{"node:localScale()"},
	{"node:setLocalScale(1+i%2,1,1)"},
	{"node:localOrientation()"},
	{"node:worldOrientation()"},
	{"node:setLocalOrientation(rotation)"},
	{"node:volume()"},
	{"node:palette()"},
	{"body:applyImpulse(0.01,0,0)", FreshScene},
	{"body:physicsState()"},
	{"body:physicsRotation()"},
	{"body:physicsContacts()"},
	{"body:physicsTrajectory(1,2,0,16)", 4},
	{"body:physicsBodyType()"},
	{"body:physicsColliderBounds()"},
	{"body:physicsColliderShape()"},
	{"body:physicsMass()"},
	{"body:physicsBounciness()"},
	{"body:physicsFriction()"},
	{"body:physicsStepUp()"},
	{"body:physicsCollisionGroup()"},
	{"body:physicsCollisionLayers()"},
	{"body:physicsCollisionMask()"},
	{"body:resetPhysicsBody(pos)", FreshScene},
	{"volume:voxel(1,0,2)"},
	{"volume:setVoxel(1,0,2,1+i%2)"},
	{"palette:rgba(1)"},
	{"palette:setColor(1,i,128,0,255)"},
	{"g_region.new(0,0,0,7,7,7)"},
	{"region:width()"},
	{"region:height()"},
	{"region:depth()"},
	{"region:x()"},
	{"region:y()"},
	{"region:z()"},
	{"region:center()"},
	{"region:mins()"},
	{"region:maxs()"},
	{"region:size()"},
	{"region:isOnBorder(a)"},
	{"region:intersects(region)"},
	{"region:contains(region)"},
	{"region:setMins(a)"},
	{"region:setMaxs(b)"},
	{"tostring(region)", 64, "", "region:__tostring"},
	{"local same = region == other", 64, "local other = g_region.new(0,0,0,15,7,15)", "region:__eq"},
};

const Binding sceneBindings[] = {
	{"g_scenegraph.getSetting('test')", 1, "assert(g_scenegraph.setSetting('test','42'))"},
	{"g_scenegraph.setSetting('test','42')", 1},
	{"g_scenegraph.loadState()", 1, "assert(g_scenegraph.saveState('test'))"},
	{"g_scenegraph.saveState('test')", 1},
	{"node:metricGauge('value',i)"},
	{"node:metricCount('value',1)"},
	{"sound:playSound()"},
	{"emitter:emitParticles()"},
	{"roof:detachUnsupported()", FreshScene,
	 "local roof = g_scenegraph.new('roof',region,true,0) roof:physicsBodyType('static') roof:volume():setVoxel(1,4,2,1)"},
	{"node:sampleLocalTransform(animation,0)"},
	{"volume:trace(5,6,5,5,-1,5)"},
	{"volume:trace(0,4,0,16,4,16)", 64, "", "volume:trace/miss"},
	{"volume:walkPath(a,b,2,0,{},40,2)", 1},
	{"volume:walkPath(a,b,2,2,{},40,2)", 1, "", "volume:walkPath/wide"},
	{"g_input.down(g_input.KEY.SPACE)"},
	{"g_input.modifiers()"},
	{"g_input.mouseDown(g_input.MOUSE.LEFT)"},
	{"g_input.mousePosition()"},
	{"g_input.mousePressed(g_input.MOUSE.LEFT)"},
	{"g_input.mouseReleased(g_input.MOUSE.LEFT)"},
	{"g_input.pan()"},
	{"g_input.pinch()"},
	{"g_input.rotation()"},
	{"g_input.touch(1)"},
	{"g_input.touchMode()"},
	{"g_input.viewportRay()"},
	{"g_hud.text(p,'test')", 16, "local p = g_vec2.new(1,1)"},
	{"g_hud.worldLine(pos,scale)"},
	{"g_hud.worldPolygon(pos,scale,color,p,q,r)", 16,
	 "local color = g_vec4.new(1,0,0,1) local p,q,r = g_vec2.new(0,0),g_vec2.new(1,0),g_vec2.new(1,1)"},
	{"g_net.receive()"},
	{"g_net.send(0,'test')"},
	{"g_net.status()"},
	{"g_ui.size()"},
	{"g_ui.useGameMenu()", 1},
	{"g_ui.publishScore('test',10)", 1},
	{"g_ui.closeNetwork()", 1},
	{"g_ui.leaveGame()", 1},
	{"g_ui.pauseSimulation()", 1},
	{"g_ui.setViewport(0,0,320,200)", 1},
	{"g_ui.frameCamera(node)", 1},
	{"g_ui.beginWindow('test',0,0,320,200) g_ui.endWindow()", 1, "", "g_ui.beginWindow+endWindow"},
	{"g_ui.pushStyleVar('WindowPadding',4,4) g_ui.popStyleVar()", 32, "", "g_ui.pushStyleVar+popStyleVar"},
	{"g_ui.pushStyleColor('Button',1,0,0) g_ui.popStyleColor()", 32, "", "g_ui.pushStyleColor+popStyleColor"},
};

const Binding windowBindings[] = {
	{"local n = i", 1, "", "g_ui.windowBaseline"},
	{"g_ui.metricsSettings()", 1},
	{"g_ui.leaderboard('test')", 1},
	{"g_ui.networkSetup()", 1},
	{"g_ui.text('hello')"},
	{"g_ui.thumbnail(node,32,32)", 8},
	{"g_ui.button(ids[i],'Play',80,20)", 16, "local ids = {} for i=1,16 do ids[i]='id'..i end"},
	{"g_ui.checkbox(ids[i],'Toggle',true)", 16, "local ids = {} for i=1,16 do ids[i]='id'..i end"},
	{"g_ui.slider(ids[i],'Value',1,0,5)", 16, "local ids = {} for i=1,16 do ids[i]='id'..i end"},
	{"g_ui.sameLine()"},
	{"g_ui.separator()"},
};

const Binding generatorBindings[] = {
	{"g_scenegraph.removeAnimation('walk')", FreshScene, "g_scenegraph.addAnimation('walk')"},
	{"node:clone()", FreshScene},
	{"node:createReference(0)", FreshScene},
	{"node:normalPalette()"},
	{"node:setNormalPalette(normals)", FreshScene},
	{"node:hasNormalPalette()"},
	{"node:setName(i%2==0 and 'first' or 'second')"},
	{"node:setPalette(other,false)", FreshScene, "local other = g_palette.new() other:load('built-in:nippon')"},
	{"node:removeUnusedColors(true)", FreshScene},
	{"node:setPivot(pos,false)", FreshScene},
	{"node:setIKConstraint({anchor=true})", FreshScene},
	{"node:ikConstraint()", 64, "node:setIKConstraint({anchor=true})"},
	{"node:removeIKConstraint()", FreshScene, "node:setIKConstraint({anchor=true})"},
	{"node:pivot()"},
	{"node:numKeyFrames()"},
	{"node:region()"},
	{"node:bounds(0)"},
	{"node:clearSelection()", FreshScene, "volume:setSelected(0,0,0,true)"},
	{"node:lock()", FreshScene},
	{"node:unlock()", FreshScene, "node:lock()"},
	{"node:isLocked()"},
	{"node:removeProperty('key')", FreshScene},
	{"node:keyFrame(0)"},
	{"node:keyFrameForFrame(0)"},
	{"node:addKeyFrame(10,'Linear')", FreshScene},
	{"node:hasKeyFrameForFrame(0)"},
	{"node:removeKeyFrameForFrame(10)", FreshScene, "node:addKeyFrame(10)"},
	{"node:removeKeyFrame(1)", FreshScene, "node:addKeyFrame(10)"},
	{"key:index()"},
	{"key:frame()"},
	{"key:interpolation()"},
	{"key:setInterpolation('Linear')"},
	{"key:setVisible(i%2==0)"},
	{"key:eventEnabled()", 64, "key = emitter:keyFrame(0)"},
	{"key:setEventEnabled(i%2==0)", 64, "key = emitter:keyFrame(0)"},
	{"key:localScale()"},
	{"key:setLocalScale(scale)"},
	{"key:localOrientation()"},
	{"key:setLocalOrientation(rotation)"},
	{"key:localTranslation()"},
	{"key:setLocalTranslation(pos)"},
	{"key:worldScale()"},
	{"key:setWorldScale(scale)"},
	{"key:worldOrientation()"},
	{"key:setWorldOrientation(rotation)"},
	{"key:worldTranslation()"},
	{"key:setWorldTranslation(pos)"},
	{"g_sparsevolume.new(0,0,0,15,7,15)"},
	{"sparse:voxel(1,0,2)", 64, "sparse:copyFromVolume(volume)"},
	{"sparse:setVoxel(1,0,2,1+i%2)"},
	{"sparse:empty()"},
	{"sparse:size()"},
	{"sparse:clear()", FreshScene, "sparse:copyFromVolume(volume)"},
	{"sparse:region()"},
	{"sparse:copyToVolume(volume)", FreshScene, "sparse:copyFromVolume(volume)"},
	{"sparse:copyFromVolume(volume)", FreshScene},
	{"volume:region()"},
	{"volume:translate(1,1,1)", FreshScene},
	{"volume:move(1,1,1)", FreshScene},
	{"volume:resize(18,9,18)", FreshScene},
	{"volume:crop()", FreshScene},
	{"volume:fillHollow(2)", FreshScene},
	{"volume:hollow()", FreshScene, "volume:fill(1,true)"},
	{"volume:importHeightmap(file,1,2)", FreshScene, "assert(palette:save(file))"},
	{"volume:importColoredHeightmap(file,1)", FreshScene, "assert(palette:save(file))"},
	{"volume:importImageAsVolume(file,file,palette,3)", FreshScene, "assert(palette:save(file))"},
	{"volume:mirrorAxis('x')", FreshScene},
	{"volume:rotateAxis('y')", FreshScene},
	{"volume:setNormal(0,0,0,i%2)"},
	{"volume:normal(0,0,0)"},
	{"volume:flags(0,0,0)"},
	{"volume:isSelected(0,0,0)"},
	{"volume:setSelected(0,0,0,i%2==0)"},
	{"volume:visitSlopeSurface(0,0,0,'up',1,1,visit)", 4},
	{"volume:lassoContains(path,4,4,0,2)", 64, "local path = {a,b,{x=2,y=1,z=12}}"},
	{"volume:lineDrapeSurface(0,0,0,15,0,15,'up',1,visit)", 4},
	{"volume:lineMarkSolid(0,0,0,15,0,15,1,visit)", 4},
	{"volume:findSurfaceNear(2,2,0,2,'up')"},
	{"volume:fill(2,true)", FreshScene},
	{"volume:clear()", FreshScene},
	{"volume:isEmpty(0,1,0,15,7,15)"},
	{"volume:isTouching(2,1,2,'6')"},
	{"volume:visitSurface(visit)", 4},
	{"volume:isSurface(2,0,2)"},
	{"volume:isAir(2,1,2)"},
	{"volume:containsPoint(2,1,2)"},
	{"volume:pathfinder(2,1,2,12,1,12,'18',1,2048)", 1},
	{"volume:erasePlane(0,0,0,'up',1,1)", FreshScene},
	{"volume:extrudePlane(0,0,0,'up',1,2,1)", FreshScene},
	{"volume:overridePlane(0,0,0,'up',2,1)", FreshScene},
	{"volume:paintPlane(0,0,0,'up',1,2)", FreshScene},
	{"volume:merge(other)", FreshScene, "local other = body:volume()"},
	{"volume:rotateDegrees(0,45,0)", FreshScene},
	{"volume:scaleUp()", FreshScene},
	{"volume:scaleDown()", FreshScene},
	{"volume:downsampleOpaque(1)", FreshScene},
	{"volume:scale(1.2,1,1.2)", FreshScene},
	{"volume:remapToPalette(palette,other)", FreshScene, "local other = g_palette.new() other:load('built-in:nippon')"},
	{"volume:fillPlane(img,1,0,0,0,'up')", FreshScene, "local img = volume:renderToImage('up')"},
	{"volume:renderToImage('up')", 1},
	{"volume:renderIsometricImage('front')", 1},
	{"g_palette.new()"},
	{"palette:colors()"},
	{"palette:color(1)"},
	{"palette:size()"},
	{"palette:load('built-in:nippon')", FreshScene},
	{"palette:save(file)", FreshScene},
	{"palette:hasColor(255,255,255)"},
	{"palette:tryAdd(123,34,56,255,false)", FreshScene, "palette:setSize(16)"},
	{"palette:removeColor(2)", FreshScene},
	{"palette:duplicateColor(1)", FreshScene, "palette:setSize(16)"},
	{"palette:match(123,34,56)"},
	{"palette:similar(1,4)"},
	{"palette:setMaterial(1,'roughness',0.5)"},
	{"palette:setMaterialType(1,'Glass')"},
	{"palette:material(1,'roughness')"},
	{"palette:materialType(1)"},
	{"palette:deltaE(1,2)"},
	{"palette:colorString(1)"},
	{"palette:colorName(1)"},
	{"palette:setColorName(1,'red')"},
	{"palette:name()"},
	{"palette:setName('test')"},
	{"palette:hash()"},
	{"palette:hasFreeSlot()"},
	{"palette:hasAlpha(1)"},
	{"palette:hasEmit(1)"},
	{"palette:hasMaterials()"},
	{"palette:changeIntensity(0.1)", FreshScene},
	{"palette:brighter(0.1)", FreshScene},
	{"palette:darker(0.1)", FreshScene},
	{"palette:warmer(1)", FreshScene},
	{"palette:colder(1)", FreshScene},
	{"palette:reduce(16)", FreshScene},
	{"palette:fill()", FreshScene, "palette:setSize(16)"},
	{"palette:setSize(16)", FreshScene},
	{"palette:exchange(1,2)"},
	{"palette:copy(1,2)"},
	{"palette:contrastStretching()", FreshScene},
	{"palette:whiteBalance()", FreshScene},
	{"g_normalpalette.new()"},
	{"normals:size()"},
	{"normals:normal(1)"},
	{"normals:setNormal(1,0,1,0)"},
	{"normals:match(0,1,0)"},
	{"normals:load('built-in:redalert2')", FreshScene},
	{"normals:save(file)", FreshScene},
	{"normals:name()"},
	{"normals:setName('test')"},
	{"normals:hash()"},
	{"tostring(node)", 64, "", "node:__tostring"},
	{"tostring(sparse)", 64, "", "sparse:__tostring"},
	{"tostring(key)", 64, "", "key:__tostring"},
	{"tostring(palette)", 64, "", "palette:__tostring"},
	{"tostring(normals)", 64, "", "normals:__tostring"},
	{"local same = palette == other", 64, "local other = g_palette.new()", "palette:__eq"},
	{"local same = normals == other", 64, "local other = g_normalpalette.new()", "normals:__eq"},
};

class LuaScene {
private:
	SceneGraph _graph;
	SceneGraphNodeBlobData _blob;
	LuaDirtyRegions _dirty;
	SceneRuntime _runtime;
	SceneGraphScript _script{_runtime};
	core::ScopedPtr<lua::LUA> _generator;
	core::ScopedPtr<io::ScopedTempFile> _file;

	void addData(const char *name, const char *mime, const char *bytes, const char *role) {
		SceneGraphNodeData data;
		data.setName(name);
		data.setProperty(PropMimetype, mime);
		data.setProperty(PropRole, role);
		data.setBlobData(bytes, core::string::len(bytes));
		_graph.emplace(core::move(data));
	}

public:
	bool prepare(const Binding &binding, Mode mode) {
		const bool generator = mode == Mode::Generator;
		const bool window = mode == Mode::Window;
		const core::String call = binding.call;
		SceneGraphNode model(SceneGraphNodeType::Model);
		model.setName("model");
		model.createVolume(voxel::Region(0, 0, 0, 15, 7, 15));
		model.palette().load("built-in:magicavoxel");
		model.setProperty("key", "value");
		for (int x = 0; x < 16; ++x) {
			for (int z = 0; z < 16; ++z) {
				model.volume()->setVoxel(x, 0, z, voxel::createVoxel(voxel::VoxelType::Generic, 1));
			}
		}
		const int id = _graph.emplace(core::move(model));
		SceneGraphNode reference(SceneGraphNodeType::ModelReference);
		reference.setName("reference");
		reference.setReference(_graph.node(id));
		reference.setVisible(false);
		_graph.emplace(core::move(reference));
		SceneGraphNode body(SceneGraphNodeType::Model);
		body.setName("body");
		body.createVolume(voxel::Region(0, 0));
		body.volume()->setVoxel(0, 0, 0, voxel::createVoxel(voxel::VoxelType::Generic, 1));
		body.setPhysicsBodyType(PhysicsBodyType::Kinematic);
		body.setTranslation(math::Vec3f(2, 2, 2));
		_graph.emplace(core::move(body));
		SceneGraphNode emitter(SceneGraphNodeType::ParticleEmitter);
		emitter.setName("emitter");
		_graph.emplace(core::move(emitter));
		addData("sound", "audio/wav", "sound", "");
		addData("rules", "application/x-lua", "return { speed = 1 }", "scene-module");
		_graph.updateTransforms();
		_graph.physics().setEnabled(true);
		_graph.physics().syncBodies(0);

		core::String source = R"(
			local node = assert(g_scenegraph.getByName("model"))
			local reference = assert(g_scenegraph.getByName("reference"))
			local body = assert(g_scenegraph.getByName("body"))
			local emitter = assert(g_scenegraph.getByName("emitter"))
			local sound = assert(g_scenegraph.getByName("sound"))
			local id, uuid = node:id(), node:uuid()
			local volume, palette = node:volume(), node:palette()
			local animation = g_scenegraph.activeAnimation()
			local a, b = {x=2,y=1,z=2}, {x=12,y=1,z=12}
			local pos, scale, rotation = g_vec3.new(1,2,3), g_vec3.new(1,1,1), g_quat.new()
			local region = g_region.new(0,0,0,15,7,15)
		)";
		if (generator) {
			source += R"(
				local key = node:keyFrame(0)
				local sparse = g_sparsevolume.new(0,0,0,15,7,15)
				local normals = g_normalpalette.new()
				normals:load("built-in:slab6")
				local function visit() return true end
			)";
		}
		source += binding.setup;
		source += core::String::format(
			"\nfunction tick(_, now)\n if now == 0 then return end\n%s\n for i=1,%d do\n%s\nend\n%s\nend",
			window ? "g_ui.beginWindow('test',0,0,320,200)" : "", core_max(1, binding.batch), binding.call,
			window ? "g_ui.endWindow()" : "");
		if (generator) {
			_generator = new lua::LUA();
			lua_State *s = _generator->state();
			registerLuaBindings(s);
			clua_mathregister(s);
			clua_imageregister(s);
			luaVoxel_setGlobalData(s, luaVoxel_globalscenegraph(), &_graph);
			luaVoxel_setGlobalData(s, luaVoxel_globaldirtyregions(), &_dirty);
			lua_pushinteger(s, id);
			lua_setglobal(s, luaVoxel_globalnodeid());
			if (call.contains("file")) {
				_file = new io::ScopedTempFile(io::filesystem()->homeWritePath(core::UUID::generate().str() + ".png"));
				if (!_file->valid()) {
					return false;
				}
				lua_pushstring(s, _file->path().c_str());
				lua_setglobal(s, "file");
			}
			return _generator->load(source);
		}
		if (!_graph.setScript(source)) {
			return false;
		}
		const core::String identity = core::UUID::generate().str();
		_runtime.setScriptEnabled(_graph, true, identity);
		_blob = _graph.scriptNode()->blobData();
		if (call.contains("Setting(") || call.contains("loadState(") || call.contains("saveState(")) {
			core::String slot = io::filesystem()->homeWritePath(
				"scene-state/" + core::md5sum((const uint8_t *)identity.c_str(), (uint32_t)identity.size()) + ".dat");
			if (call.contains("Setting(")) {
				slot += ".settings";
			}
			_file = new io::ScopedTempFile(slot);
			if (!_file->valid()) {
				return false;
			}
		}
		return run(0.0);
	}

	bool run(double now = 1.0) {
		if (_generator) {
			return _generator->execute("tick");
		}
		_script.beginUpdate();
		return _script.tick(_graph, _blob, 0.016, now, 0, &_runtime.input(), nullptr);
	}

	const core::String &error() const {
		return _generator ? _generator->error() : _script.error();
	}
};

class SceneGraphLUABenchmark : public app::AbstractBenchmark {
private:
	const Binding &_binding;
	Mode _mode;

	void BenchmarkCase(benchmark::State &state) override {
		palette::FormatConfig::init();
		core::ScopedPtr<LuaScene> scene;
		// Amortize the Lua entry point over a batch. Destructive calls get a fresh scene outside the timer.
		while (state.KeepRunningBatch(core_max(1, _binding.batch))) {
			if (!scene || _binding.batch == FreshScene) {
				state.PauseTiming();
				scene = new LuaScene();
				const bool ready = scene->prepare(_binding, _mode);
				state.ResumeTiming();
				if (!ready) {
					state.SkipWithError(scene->error().empty() ? "Failed to prepare Lua scene"
															   : scene->error().c_str());
					break;
				}
			}
			if (!scene->run()) {
				state.SkipWithError(scene->error().c_str());
				break;
			}
		}
	}

public:
	SceneGraphLUABenchmark(const Binding &binding, Mode mode) : _binding(binding), _mode(mode) {
	}
};

template<size_t N>
void registerCases(const Binding (&bindings)[N], Mode mode) {
	for (const Binding &binding : bindings) {
		const core::String call = binding.call;
		const core::String label = binding.label ? core::String(binding.label) : call.substr(0, call.find("("));
		const core::String name =
			core::String("SceneGraphLUABenchmark/") + (mode == Mode::Generator ? "Generator/" : "Scene/") + label;
		const auto run = [&binding, mode](benchmark::State &state) {
			SceneGraphLUABenchmark(binding, mode).Run(state);
		};
		if (binding.batch == FreshScene) {
			benchmark::RegisterBenchmark(name.c_str(), run)->Iterations(32);
		} else {
			benchmark::RegisterBenchmark(name.c_str(), run);
		}
	}
}

const bool registered = []() {
	registerCases(sharedBindings, Mode::Scene);
	registerCases(sharedBindings, Mode::Generator);
	registerCases(sceneBindings, Mode::Scene);
	registerCases(windowBindings, Mode::Window);
	registerCases(generatorBindings, Mode::Generator);
	return true;
}();

} // namespace
} // namespace scenegraph

BENCHMARK_MAIN();
