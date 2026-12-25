/**
 * @file
 */

#include "app/benchmark/AbstractBenchmark.h"
#include "math/Octree.h"

class OctreeBenchmark : public app::AbstractBenchmark {
protected:
	struct Item {
		math::AABB<float> bounds;
		const math::AABB<float> &aabb() const { return bounds; }
	};
	using Tree = math::Octree<Item, float>;

	static void populate(Tree &tree) {
		for (int i = 0; i < 1024; ++i) {
			const math::Vec3f pos((float)(i % 32 * 8), (float)(i % 3 * 6), (float)(i / 32 * 8));
			tree.insert({{pos, pos + 4.0f}});
		}
	}
};

BENCHMARK_DEFINE_F(OctreeBenchmark, Build)(benchmark::State &state) {
	for (auto _ : state) {
		Tree tree({0, 0, 0, 256, 32, 256}, 5);
		populate(tree);
		benchmark::DoNotOptimize(tree);
	}
}

BENCHMARK_DEFINE_F(OctreeBenchmark, Query)(benchmark::State &state) {
	Tree tree({0, 0, 0, 256, 32, 256}, 5);
	populate(tree);
	Tree::Contents results;
	int i = 0;
	for (auto _ : state) {
		results.clear();
		const math::Vec3f pos((float)(i % 192), 0.0f, (float)((i * 13) % 192));
		tree.query(math::AABB<float>(pos, pos + (float)state.range(0)), results);
		benchmark::DoNotOptimize(results);
		i = (i + 1) % 192;
	}
}

BENCHMARK_REGISTER_F(OctreeBenchmark, Build);
BENCHMARK_REGISTER_F(OctreeBenchmark, Query)->Arg(4)->Arg(48);
