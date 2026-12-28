/**
 * @file
 */

#include "app/benchmark/AbstractBenchmark.h"
#include "scenegraph/Physics.h"
#include "scenegraph/SceneGraph.h"
#include "scenegraph/SceneGraphNode.h"
#include "scenegraph/SceneUtil.h"
#include "voxel/RawVolume.h"
#include "voxel/Voxel.h"
#include "math/Vec3f.h"

class PhysicsBenchmark : public app::AbstractBenchmark {
protected:
	scenegraph::SceneGraph _sceneGraph;
	scenegraph::Physics _physics;
	scenegraph::CollisionNodes _nodes;
	voxel::RawVolume *_volume = nullptr;

	int createVoxelBodies(int count) {
		const voxel::Voxel solid = voxel::createVoxel(voxel::VoxelType::Generic, 1);
		scenegraph::SceneGraphNode floor(scenegraph::SceneGraphNodeType::Model);
		floor.createVolume(voxel::Region(-3, 0, -3, 75, 0, 3 * ((count + 24) / 25)));
		floor.volume()->fill(solid);
		floor.setPhysicsBodyType(scenegraph::PhysicsBodyType::Static);
		_sceneGraph.emplace(core::move(floor));
		int id = InvalidNodeId;
		for (int i = 0; i < count; ++i) {
			scenegraph::SceneGraphNode node(scenegraph::SceneGraphNodeType::Model);
			node.createVolume(voxel::Region(0, 0));
			node.volume()->setVoxel(0, 0, 0, solid);
			node.setPhysicsBodyType(scenegraph::PhysicsBodyType::Kinematic);
			node.setTranslation({3.0f * (i % 25), 2.0f + i % 13, 3.0f * (i / 25)});
			id = _sceneGraph.emplace(core::move(node));
		}
		_sceneGraph.updateTransforms();
		return id;
	}

	void createGroundPlane() {
		_volume = new voxel::RawVolume(voxel::Region(0, 0, 0, 31, 31, 31));
		const voxel::Voxel solidVoxel = voxel::createVoxel(voxel::VoxelType::Generic, 1);

		for (int x = 0; x <= 31; ++x) {
			for (int z = 0; z <= 31; ++z) {
				_volume->setVoxel(x, 0, z, solidVoxel);
				_volume->setVoxel(x, 1, z, solidVoxel);
			}
		}

		scenegraph::SceneGraphNode modelNode(scenegraph::SceneGraphNodeType::Model);
		modelNode.setName("ground");
		modelNode.setUnownedVolume(_volume);
		_sceneGraph.emplace(core::move(modelNode));
		_sceneGraph.getCollisionNodes(_nodes, 0, scenegraph::toAABB(_volume->region()));
	}

	void createComplexScene() {
		_volume = new voxel::RawVolume(voxel::Region(0, 0, 0, 31, 31, 31));
		const voxel::Voxel solidVoxel = voxel::createVoxel(voxel::VoxelType::Generic, 1);

		for (int x = 0; x <= 31; ++x) {
			for (int z = 0; z <= 31; ++z) {
				_volume->setVoxel(x, 0, z, solidVoxel);
			}
		}

		for (int y = 1; y <= 10; ++y) {
			for (int x = 0; x <= 31; ++x) {
				_volume->setVoxel(x, y, 0, solidVoxel);
				_volume->setVoxel(x, y, 31, solidVoxel);
			}
			for (int z = 0; z <= 31; ++z) {
				_volume->setVoxel(0, y, z, solidVoxel);
				_volume->setVoxel(31, y, z, solidVoxel);
			}
		}

		for (int step = 0; step < 10; ++step) {
			for (int x = 10; x <= 12; ++x) {
				for (int z = 10 + step; z <= 10 + step; ++z) {
					for (int y = 0; y <= step; ++y) {
						_volume->setVoxel(x, y, z, solidVoxel);
					}
				}
			}
		}

		scenegraph::SceneGraphNode modelNode(scenegraph::SceneGraphNodeType::Model);
		modelNode.setName("complex");
		modelNode.setUnownedVolume(_volume);
		_sceneGraph.emplace(core::move(modelNode));
		_sceneGraph.getCollisionNodes(_nodes, 0, scenegraph::toAABB(_volume->region()));
	}

	void createPillarField() {
		_volume = new voxel::RawVolume(voxel::Region(0, 0, 0, 63, 31, 63));
		const voxel::Voxel solidVoxel = voxel::createVoxel(voxel::VoxelType::Generic, 1);

		for (int x = 0; x <= 63; ++x) {
			for (int z = 0; z <= 63; ++z) {
				_volume->setVoxel(x, 0, z, solidVoxel);
			}
		}
		// Dense pillar field - stresses AABB voxel sampling while moving
		for (int x = 2; x <= 60; x += 3) {
			for (int z = 2; z <= 60; z += 3) {
				for (int y = 1; y <= 8; ++y) {
					_volume->setVoxel(x, y, z, solidVoxel);
				}
			}
		}

		scenegraph::SceneGraphNode modelNode(scenegraph::SceneGraphNodeType::Model);
		modelNode.setName("pillars");
		modelNode.setUnownedVolume(_volume);
		_sceneGraph.emplace(core::move(modelNode));
		_sceneGraph.getCollisionNodes(_nodes, 0, scenegraph::toAABB(_volume->region()));
	}

public:
	void SetUp(::benchmark::State &state) override {
		app::AbstractBenchmark::SetUp(state);
		_sceneGraph = scenegraph::SceneGraph();
	}

	void TearDown(::benchmark::State &state) override {
		delete _volume;
		_volume = nullptr;
		app::AbstractBenchmark::TearDown(state);
	}
};

BENCHMARK_DEFINE_F(PhysicsBenchmark, UpdateGravityOnly)(benchmark::State &state) {
	createGroundPlane();

	scenegraph::KinematicBody body;
	body.position = math::Vec3f(15.0f, 10.0f, 15.0f);
	body.velocity = math::Vec3f(0.0f, 0.0f, 0.0f);
	body.extents = math::Vec3f(0.4f, 0.8f, 0.4f);

	const float gravity = 9.81f;
	const double deltaTime = 0.016;

	for (auto _ : state) {
		_physics.update(deltaTime, _nodes, body, gravity);
		benchmark::DoNotOptimize(body.position);
	}
}

BENCHMARK_DEFINE_F(PhysicsBenchmark, UpdateWithHorizontalMovement)(benchmark::State &state) {
	createGroundPlane();

	scenegraph::KinematicBody body;
	body.position = math::Vec3f(15.0f, 3.0f, 15.0f);
	body.velocity = math::Vec3f(5.0f, 0.0f, 3.0f);
	body.extents = math::Vec3f(0.4f, 0.8f, 0.4f);

	const float gravity = 9.81f;
	const double deltaTime = 0.016;

	for (auto _ : state) {
		_physics.update(deltaTime, _nodes, body, gravity);
		benchmark::DoNotOptimize(body.position);
		benchmark::DoNotOptimize(body.velocity);
	}
}

BENCHMARK_DEFINE_F(PhysicsBenchmark, UpdateWithStairClimbing)(benchmark::State &state) {
	createComplexScene();

	scenegraph::KinematicBody body;
	body.position = math::Vec3f(11.0f, 3.0f, 8.0f);
	body.velocity = math::Vec3f(0.0f, 0.0f, 2.0f);
	body.extents = math::Vec3f(0.2f, 1.0f, 0.2f);

	const float gravity = 9.81f;
	const double deltaTime = 0.016;

	for (auto _ : state) {
		if (body.position.z > 20.0f) {
			body.position.z = 8.0f;
		}
		body.velocity.z = 2.0f;
		_physics.update(deltaTime, _nodes, body, gravity);
		benchmark::DoNotOptimize(body.position);
	}
}

BENCHMARK_DEFINE_F(PhysicsBenchmark, UpdateWithFriction)(benchmark::State &state) {
	createGroundPlane();

	scenegraph::KinematicBody body;
	body.position = math::Vec3f(15.0f, 3.0f, 15.0f);
	body.velocity = math::Vec3f(5.0f, 0.0f, 0.0f);
	body.extents = math::Vec3f(0.4f, 0.8f, 0.4f);
	body.frictionDecay = 0.1f;

	const float gravity = 9.81f;
	const double deltaTime = 0.016;

	for (auto _ : state) {
		_physics.update(deltaTime, _nodes, body, gravity);
		benchmark::DoNotOptimize(body.velocity);
	}
}

// Sustained falling: reset each iteration so we always measure mid-air + impact work
BENCHMARK_DEFINE_F(PhysicsBenchmark, RepeatedFall)(benchmark::State &state) {
	createGroundPlane();

	scenegraph::KinematicBody body;
	body.extents = math::Vec3f(0.4f, 0.8f, 0.4f);
	const float gravity = 9.81f;
	const double deltaTime = 0.016;

	for (auto _ : state) {
		body.position = math::Vec3f(15.0f, 4.0f, 15.0f);
		body.velocity = math::Vec3f(0.0f, 0.0f, 0.0f);
		body.collidedX = body.collidedY = body.collidedZ = false;
		for (int i = 0; i < 45; ++i) {
			_physics.update(deltaTime, _nodes, body, gravity);
		}
		benchmark::DoNotOptimize(body.position);
	}
	if (!body.isGrounded()) {
		state.SkipWithError("Fall did not reach the ground");
	}
}

// Continuous slide along a wall while grounded - keeps X binary search hot
BENCHMARK_DEFINE_F(PhysicsBenchmark, WallSlide)(benchmark::State &state) {
	createComplexScene();

	scenegraph::KinematicBody body;
	body.position = math::Vec3f(2.0f, 3.0f, 15.0f);
	body.velocity = math::Vec3f(-5.0f, 0.0f, 4.0f);
	body.extents = math::Vec3f(0.4f, 0.8f, 0.4f);
	const float gravity = 9.81f;
	const double deltaTime = 0.016;

	for (auto _ : state) {
		if (body.position.z > 28.0f || body.position.z < 2.0f) {
			body.position.z = 15.0f;
			body.velocity.z = 4.0f;
		}
		body.velocity.x = -5.0f;
		_physics.update(deltaTime, _nodes, body, gravity);
		benchmark::DoNotOptimize(body.position);
	}
}

// Move through a dense pillar field - stresses per-voxel sampling in checkCollision
BENCHMARK_DEFINE_F(PhysicsBenchmark, PillarFieldTraverse)(benchmark::State &state) {
	createPillarField();

	scenegraph::KinematicBody body;
	body.position = math::Vec3f(4.0f, 3.0f, 4.0f);
	body.velocity = math::Vec3f(6.0f, 0.0f, 5.0f);
	body.extents = math::Vec3f(0.4f, 0.8f, 0.4f);
	const float gravity = 9.81f;
	const double deltaTime = 0.016;

	for (auto _ : state) {
		if (body.position.x > 58.0f || body.position.z > 58.0f) {
			body.position = math::Vec3f(4.0f, 3.0f, 4.0f);
			body.velocity = math::Vec3f(6.0f, 0.0f, 5.0f);
			body.collidedX = body.collidedY = body.collidedZ = false;
		}
		_physics.update(deltaTime, _nodes, body, gravity);
		benchmark::DoNotOptimize(body.position);
	}
}

BENCHMARK_DEFINE_F(PhysicsBenchmark, StepVoxelBodies)(benchmark::State &state) {
	createVoxelBodies((int)state.range(0));
	scenegraph::ScenePhysics &physics = _sceneGraph.physics();
	physics.setEnabled(true);
	physics.syncBodies(0);
	int frame = 0;
	for (auto _ : state) {
		// Replay the fall and impacts before the whole scene goes to sleep.
		if (frame == 120) {
			state.PauseTiming();
			physics.reset();
			physics.syncBodies(0);
			frame = 0;
			state.ResumeTiming();
		}
		if (!physics.step(0, 1.0 / 60.0)) {
			state.SkipWithError("Physics work budget exceeded");
			break;
		}
		++frame;
	}
}

BENCHMARK_DEFINE_F(PhysicsBenchmark, ColliderBodiesForFrame)(benchmark::State &state) {
	createVoxelBodies((int)state.range(0));
	scenegraph::ScenePhysics &physics = _sceneGraph.physics();
	if (state.range(1)) {
		physics.setEnabled(true);
		physics.syncBodies(0);
	}
	_sceneGraph.buildFrameTransforms(0);
	for (auto _ : state) {
		for (const auto *entry : _sceneGraph.nodes()) {
			if (entry->value.physicsBodyType() != scenegraph::PhysicsBodyType::Kinematic) {
				continue;
			}
			scenegraph::KinematicBody body;
			if (!physics.bodyForFrame(entry->value, 0, body)) {
				state.SkipWithError("Missing collider");
				return;
			}
			benchmark::DoNotOptimize(body);
		}
	}
}

BENCHMARK_DEFINE_F(PhysicsBenchmark, SphereTrajectory)(benchmark::State &state) {
	const int id = createVoxelBodies(1);
	_sceneGraph.node(id).setProperty(scenegraph::PropPhysicsColliderShape, "sphere");
	scenegraph::ScenePhysics &physics = _sceneGraph.physics();
	physics.setEnabled(true);
	physics.syncBodies(0);
	core::DynamicArray<math::Vec3f> points;
	for (auto _ : state) {
		points.clear();
		size_t work = 65536;
		if (!physics.traceImpulse(id, 0, {20.0f, 6.5f, 0.0f}, (int)state.range(0), points, work) || points.size() < 3) {
			state.SkipWithError("Incomplete trajectory");
			break;
		}
		benchmark::DoNotOptimize(points.back());
	}
}

BENCHMARK_REGISTER_F(PhysicsBenchmark, StepVoxelBodies)->Arg(100)->Arg(1000);
BENCHMARK_REGISTER_F(PhysicsBenchmark, ColliderBodiesForFrame)->ArgNames({"bodies", "simulating"})
	->Args({100, 0})->Args({100, 1})->Args({1000, 0})->Args({1000, 1});
BENCHMARK_REGISTER_F(PhysicsBenchmark, SphereTrajectory)->Arg(30)->Arg(144);
BENCHMARK_REGISTER_F(PhysicsBenchmark, UpdateGravityOnly);
BENCHMARK_REGISTER_F(PhysicsBenchmark, UpdateWithHorizontalMovement);
BENCHMARK_REGISTER_F(PhysicsBenchmark, UpdateWithStairClimbing);
BENCHMARK_REGISTER_F(PhysicsBenchmark, UpdateWithFriction);
BENCHMARK_REGISTER_F(PhysicsBenchmark, RepeatedFall);
BENCHMARK_REGISTER_F(PhysicsBenchmark, WallSlide);
BENCHMARK_REGISTER_F(PhysicsBenchmark, PillarFieldTraverse);

static int createRoof(scenegraph::SceneGraph &graph, int width, int pieces, int thickness) {
	const int roofY = width - thickness;
	const voxel::Voxel solid(voxel::VoxelType::Generic, 1);
	scenegraph::SceneGraphNode node(scenegraph::SceneGraphNodeType::Model);
	node.createVolume(voxel::Region(0, width - 1));
	node.setPhysicsBodyType(scenegraph::PhysicsBodyType::Static);
	for (int z = 0; z < width; ++z) {
		for (int x = 0; x < width; ++x) {
			node.volume()->setVoxel(x, 0, z, solid);
			if (pieces < 2 || (x + 1) % (width / pieces) != 0) {
				for (int y = roofY; y < width; ++y) {
					node.volume()->setVoxel(x, y, z, solid);
				}
			}
		}
	}
	if (pieces == 0) {
		for (int y = 1; y < roofY; ++y) {
			node.volume()->setVoxel(0, y, 0, solid);
		}
	}
	const int id = graph.emplace(core::move(node));
	graph.updateTransforms();
	return id;
}

BENCHMARK_DEFINE_F(PhysicsBenchmark, DetachUnsupported)(benchmark::State &state) {
	const int width = (int)state.range(0);
	const int pieces = (int)state.range(1);
	for (auto _ : state) {
		state.PauseTiming();
		{
			scenegraph::SceneGraph graph;
			const int id = createRoof(graph, width, pieces, (int)state.range(2));
			core::DynamicArray<int> ids;
			state.ResumeTiming();
			if (!graph.physics().detachUnsupported(id, ids) || (int)ids.size() != pieces) {
				state.SkipWithError("Unexpected number of detached roof sections");
				break;
			}
			state.PauseTiming();
		}
		state.ResumeTiming();
	}
}

BENCHMARK_REGISTER_F(PhysicsBenchmark, DetachUnsupported)->ArgNames({"width", "pieces", "thickness"})
	->Args({32, 0, 1})->Args({32, 1, 1})->Args({64, 1, 1})->Args({64, 8, 1})->Args({64, 1, 32})->Args({64, 0, 64});

BENCHMARK_DEFINE_F(PhysicsBenchmark, FallingParts)(benchmark::State &state) {
	const int width = (int)state.range(0);
	const int pieces = (int)state.range(1);
	int64_t steps = 0;
	for (auto _ : state) {
		state.PauseTiming();
		{
			scenegraph::SceneGraph graph;
			const int id = createRoof(graph, width, pieces, (int)state.range(2));
			scenegraph::ScenePhysics &physics = graph.physics();
			physics.setEnabled(true);
			core::DynamicArray<int> ids;
			if (!physics.detachUnsupported(id, ids) || (int)ids.size() != pieces) {
				state.SkipWithError("Unexpected number of detached roof sections");
				break;
			}
			physics.syncBodies(0);
			core::DynamicArray<const scenegraph::KinematicBody *> bodies;
			for (int piece : ids) {
				bodies.push_back(physics.body(piece));
			}
			state.ResumeTiming();
			bool asleep = false;
			for (int i = 0; i < 800 && !asleep; ++i) {
				if (!physics.step(0, 1.0 / 60.0)) {
					break;
				}
				++steps;
				asleep = true;
				for (const scenegraph::KinematicBody *body : bodies) {
					if (!body || !body->sleeping) {
						asleep = false;
						break;
					}
				}
			}
			if (!asleep) {
				state.SkipWithError("Detached roof did not come to rest");
				break;
			}
			state.PauseTiming();
		}
		state.ResumeTiming();
	}
	state.SetItemsProcessed(steps);
}

BENCHMARK_REGISTER_F(PhysicsBenchmark, FallingParts)->ArgNames({"width", "pieces", "thickness"})
	->Args({32, 1, 1})->Args({64, 1, 1})->Args({64, 8, 1})->Args({64, 1, 32})->Args({96, 1, 1});
