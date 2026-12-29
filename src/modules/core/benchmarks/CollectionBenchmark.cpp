#include "app/benchmark/AbstractBenchmark.h"
#include "core/Assert.h"
#include "core/collection/DynamicArray.h"
#include "core/collection/DynamicMultiMap.h"
#include "core/collection/DynamicParallelMap.h"
#include "core/collection/Map.h"
#include "core/collection/ParallelMap.h"
#include <map>
#include <unordered_map>
#include <vector>

class MapBenchmark : public app::AbstractBenchmark {};

BENCHMARK_DEFINE_F(MapBenchmark, compareToMapStd)(benchmark::State &state) {
	std::map<int64_t, int64_t> map;
	for (auto _ : state) {
		const int64_t n = state.range(0);
		for (int64_t i = 0; i < n; ++i) {
			map.insert(std::make_pair(i, i));
			const int value = (int)map[i];
			if (value != i) {
				state.SkipWithError("Failed!");
				break;
			}
		}
	}
}

BENCHMARK_DEFINE_F(MapBenchmark, compareToUnorderedMapStd)(benchmark::State &state) {
	std::unordered_map<int64_t, int64_t, std::hash<int64_t>> unorderedMap;
	for (auto _ : state) {
		const int64_t n = state.range(0);
		unorderedMap.reserve(n);
		for (int64_t i = 0; i < n; ++i) {
			unorderedMap.insert(std::make_pair(i, i));
			const int value = (int)unorderedMap[i];
			if (value != i) {
				state.SkipWithError("Failed!");
				break;
			}
		}
	}
}

BENCHMARK_DEFINE_F(MapBenchmark, compareToMapCore)(benchmark::State &state) {
	core::Map<int64_t, int64_t, 4096, std::hash<int64_t>> map;
	for (auto _ : state) {
		const int64_t n = state.range(0);
		for (int64_t i = 0; i < n; ++i) {
			map.put(i, i);
			int64_t value;
			const bool found = map.get(i, value);
			if (!found || value != i) {
				state.SkipWithError("Failed!");
				break;
			}
		}
	}
}

BENCHMARK_REGISTER_F(MapBenchmark, compareToMapCore)->RangeMultiplier(2)->Range(8, 512);
BENCHMARK_REGISTER_F(MapBenchmark, compareToMapStd)->RangeMultiplier(2)->Range(8, 512);
BENCHMARK_REGISTER_F(MapBenchmark, compareToUnorderedMapStd)->RangeMultiplier(2)->Range(8, 512);

class MultiMapBenchmark : public app::AbstractBenchmark {};

BENCHMARK_DEFINE_F(MultiMapBenchmark, compareToMultiMapStd)(benchmark::State &state) {
	for (auto _ : state) {
		std::multimap<int64_t, int64_t> map;
		const int64_t n = state.range(0);
		for (int64_t i = 0; i < n; ++i) {
			map.insert(std::make_pair(i / 2, i));
			const auto range = map.equal_range(i / 2);
			int64_t sum = 0;
			for (auto it = range.first; it != range.second; ++it) {
				sum += it->second;
			}
			if (sum < i) {
				state.SkipWithError("Failed!");
				break;
			}
		}
	}
}

BENCHMARK_DEFINE_F(MultiMapBenchmark, compareToUnorderedMultiMapStd)(benchmark::State &state) {
	for (auto _ : state) {
		std::unordered_multimap<int64_t, int64_t, std::hash<int64_t>> map;
		const int64_t n = state.range(0);
		map.reserve((size_t)n);
		for (int64_t i = 0; i < n; ++i) {
			map.insert(std::make_pair(i / 2, i));
			const auto range = map.equal_range(i / 2);
			int64_t sum = 0;
			for (auto it = range.first; it != range.second; ++it) {
				sum += it->second;
			}
			if (sum < i) {
				state.SkipWithError("Failed!");
				break;
			}
		}
	}
}

BENCHMARK_DEFINE_F(MultiMapBenchmark, compareToDynamicMultiMapCore)(benchmark::State &state) {
	for (auto _ : state) {
		core::DynamicMultiMap<int64_t, int64_t, 4096, std::hash<int64_t>> map;
		const int64_t n = state.range(0);
		map.reserve((size_t)n);
		for (int64_t i = 0; i < n; ++i) {
			map.insert(i / 2, i);
			const auto range = map.equal_range(i / 2);
			int64_t sum = 0;
			for (auto it = range.first; it != range.second; ++it) {
				sum += it->second;
			}
			if (sum < i) {
				state.SkipWithError("Failed!");
				break;
			}
		}
	}
}

BENCHMARK_REGISTER_F(MultiMapBenchmark, compareToDynamicMultiMapCore)->RangeMultiplier(2)->Range(8, 512);
BENCHMARK_REGISTER_F(MultiMapBenchmark, compareToMultiMapStd)->RangeMultiplier(2)->Range(8, 512);
BENCHMARK_REGISTER_F(MultiMapBenchmark, compareToUnorderedMultiMapStd)->RangeMultiplier(2)->Range(8, 512);

class DynamicArrayBenchmark : public app::AbstractBenchmark {
protected:
	struct TestData {
		core::String testStr;
	};
};

BENCHMARK_DEFINE_F(DynamicArrayBenchmark, StdVectorPushBack)(benchmark::State &state) {
	for (auto _ : state) {
		std::vector<TestData> vec;
		const int64_t n = state.range(0);
		vec.reserve(n);
		for (int64_t i = 0; i < n; ++i) {
			vec.push_back(TestData{core::String("test")});
		}
	}
}

BENCHMARK_DEFINE_F(DynamicArrayBenchmark, DynamicArrayPushBack)(benchmark::State &state) {
	for (auto _ : state) {
		core::DynamicArray<TestData> vec;
		const int64_t n = state.range(0);
		vec.reserve(n);
		for (int64_t i = 0; i < n; ++i) {
			vec.push_back(TestData{core::String("test")});
		}
	}
}

BENCHMARK_REGISTER_F(DynamicArrayBenchmark, StdVectorPushBack)->RangeMultiplier(2)->Range(8, 8 << 10);
BENCHMARK_REGISTER_F(DynamicArrayBenchmark, DynamicArrayPushBack)->RangeMultiplier(2)->Range(8, 8 << 10);

class ParallelMapBenchmark : public app::AbstractBenchmark {
protected:
	ParallelMapBenchmark() : AbstractBenchmark(2) {
	}

	template<class MAP>
	void visit(benchmark::State &state) {
		MAP map;
		core::Array<int, 4096> output;
		for (int i = 0; i < (int)output.size(); ++i) {
			map.put(i, i);
		}
		for (auto _ : state) {
			map.for_parallel([&output](const int &key, const int &value) { output[key] = value; });
			benchmark::DoNotOptimize(output);
		}
	}
};

BENCHMARK_DEFINE_F(ParallelMapBenchmark, Visit)(benchmark::State &state) {
	visit<core::ParallelMap<int, int, 1024>>(state);
}

BENCHMARK_DEFINE_F(ParallelMapBenchmark, VisitDynamic)(benchmark::State &state) {
	visit<core::DynamicParallelMap<int, int, 1024>>(state);
}

BENCHMARK_REGISTER_F(ParallelMapBenchmark, Visit)->MeasureProcessCPUTime()->UseRealTime();
BENCHMARK_REGISTER_F(ParallelMapBenchmark, VisitDynamic)->MeasureProcessCPUTime()->UseRealTime();

BENCHMARK_MAIN();
