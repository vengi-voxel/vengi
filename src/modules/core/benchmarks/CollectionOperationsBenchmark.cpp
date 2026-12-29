/**
 * @file
 */

#include "core/collection/Array.h"
#include "core/collection/Array2DView.h"
#include "core/collection/Array3DView.h"
#include "core/collection/BitSet.h"
#include "core/collection/Buffer.h"
#include "core/collection/BufferView.h"
#include "core/collection/ConcurrentDynamicArray.h"
#include "core/collection/ConcurrentPriorityQueue.h"
#include "core/collection/ConcurrentQueue.h"
#include "core/collection/ConcurrentSet.h"
#include "core/collection/DynamicArray.h"
#include "core/collection/DynamicBitSet.h"
#include "core/collection/DynamicList.h"
#include "core/collection/DynamicMap.h"
#include "core/collection/DynamicMultiMap.h"
#include "core/collection/DynamicSet.h"
#include "core/collection/DynamicStack.h"
#include "core/collection/DynamicStringMap.h"
#include "core/collection/List.h"
#include "core/collection/MRUBuffer.h"
#include "core/collection/PriorityQueue.h"
#include "core/collection/Queue.h"
#include "core/collection/RingBuffer.h"
#include "core/collection/Set.h"
#include "core/collection/Stack.h"
#include "core/collection/StringMap.h"
#include "core/collection/StringSet.h"
#include "core/collection/Vector.h"
#include <benchmark/benchmark.h>

namespace {

static void BM_ArrayViews(benchmark::State &state) {
	core::Array<int, 4096> data;
	core::Array3DView<int> volume(data.data(), 16, 16, 16);
	core::Array2DView<int> plane(data.data(), 16, 256);
	core::BufferView<int> buffer(data.data(), data.size());
	for (auto _ : state) {
		for (int z = 0; z < 16; ++z) {
			for (int y = 0; y < 16; ++y) {
				for (int x = 0; x < 16; ++x) {
					volume.set(x, y, z, x + y + z);
				}
			}
		}
		benchmark::DoNotOptimize(data);
		int sum = 0;
		for (int y = 0; y < plane.height(); ++y) {
			for (int x = 0; x < plane.width(); ++x) {
				sum += plane.get(x, y);
			}
		}
		benchmark::DoNotOptimize(sum);
		benchmark::ClobberMemory();
		for (int value : buffer) {
			sum += value;
		}
		benchmark::DoNotOptimize(sum);
	}
}
BENCHMARK(BM_ArrayViews);

template<class C>
void BM_Grow(benchmark::State &state) {
	const int n = (int)state.range(0);
	for (auto _ : state) {
		C data;
		for (int i = 0; i < n; ++i) {
			data.push_back(i);
		}
		benchmark::DoNotOptimize(data);
	}
}
BENCHMARK_TEMPLATE(BM_Grow, core::Buffer<int>)->Arg(32)->Arg(1024)->Arg(8192);
BENCHMARK_TEMPLATE(BM_Grow, core::DynamicArray<int>)->Arg(32)->Arg(1024)->Arg(8192);
BENCHMARK_TEMPLATE(BM_Grow, core::Vector<int, 1024>)->Arg(1024);
BENCHMARK_TEMPLATE(BM_Grow, core::RingBuffer<int, 64>)->Arg(1024);

static void BM_GrowStrings(benchmark::State &state) {
	const int n = (int)state.range(0);
	for (auto _ : state) {
		core::DynamicArray<core::String> data;
		for (int i = 0; i < n; ++i) {
			data.emplace_back("item");
		}
		benchmark::DoNotOptimize(data);
	}
}
BENCHMARK(BM_GrowStrings)->Arg(32)->Arg(1024)->Arg(8192);

template<class C>
void BM_PushPop(benchmark::State &state) {
	const int n = (int)state.range(0);
	for (auto _ : state) {
		C data;
		for (int i = 0; i < n; ++i) {
			data.push(i);
		}
		benchmark::ClobberMemory();
		int sum = 0;
		for (int i = 0; i < n; ++i) {
			sum += data.pop();
		}
		benchmark::DoNotOptimize(sum);
	}
}
BENCHMARK_TEMPLATE(BM_PushPop, core::Stack<int, 1024>)->Arg(1024);
BENCHMARK_TEMPLATE(BM_PushPop, core::DynamicStack<int>)->Arg(1024)->Arg(8192);
BENCHMARK_TEMPLATE(BM_PushPop, core::Queue<int>)->Arg(32)->Arg(1024)->Arg(8192);

static void BM_ConcurrentQueueBatch(benchmark::State &state) {
	core::DynamicArray<int> input(1024);
	core::DynamicArray<int> output;
	core::ConcurrentQueue<int> queue(1024);
	for (auto _ : state) {
		queue.pushAll(input);
		queue.popAll(output);
		benchmark::DoNotOptimize(output);
		output.clear();
	}
}
BENCHMARK(BM_ConcurrentQueueBatch);

static void BM_QueueWrap(benchmark::State &state) {
	core::Queue<int> queue;
	queue.reserve(97);
	for (int i = 0; i < 97; ++i) {
		queue.push(i);
	}
	for (auto _ : state) {
		int value = queue.pop();
		queue.push(value);
		benchmark::DoNotOptimize(value);
	}
}
BENCHMARK(BM_QueueWrap);

// Measure uncontended operations with storage reserved before timing.
template<class C>
void BM_PushDrain(benchmark::State &state) {
	const int n = (int)state.range(0);
	C data(n);
	for (auto _ : state) {
		for (int i = 0; i < n; ++i) {
			data.push(i);
		}
		int value;
		while (data.pop(value)) {
			benchmark::DoNotOptimize(value);
		}
	}
}
BENCHMARK_TEMPLATE(BM_PushDrain, core::ConcurrentQueue<int>)->Arg(32)->Arg(1024)->Arg(8192);
BENCHMARK_TEMPLATE(BM_PushDrain, core::ConcurrentDynamicArray<int>)->Arg(32)->Arg(1024)->Arg(8192);
BENCHMARK_TEMPLATE(BM_PushDrain, core::PriorityQueue<int>)->Arg(1024);
BENCHMARK_TEMPLATE(BM_PushDrain, core::ConcurrentPriorityQueue<int>)->Arg(1024);

template<class C>
void BM_InsertClear(benchmark::State &state) {
	const int n = (int)state.range(0);
	C data;
	for (auto _ : state) {
		for (int i = 0; i < n; ++i) {
			data.insert(i);
		}
		benchmark::DoNotOptimize(data);
		data.clear();
	}
}
BENCHMARK_TEMPLATE(BM_InsertClear, core::List<int>)->Arg(256);
BENCHMARK_TEMPLATE(BM_InsertClear, core::DynamicList<int>)->Arg(256);
BENCHMARK_TEMPLATE(BM_InsertClear, core::Set<int>)->Arg(32)->Arg(1024);
BENCHMARK_TEMPLATE(BM_InsertClear, core::DynamicSet<int>)->Arg(32)->Arg(1024);
BENCHMARK_TEMPLATE(BM_InsertClear, core::ConcurrentSet<int>)->Arg(32)->Arg(1024);

template<class C>
void BM_MapFillClear(benchmark::State &state) {
	const int n = (int)state.range(0);
	C map;
	for (auto _ : state) {
		for (int i = 0; i < n; ++i) {
			map.put(i, i);
		}
		benchmark::DoNotOptimize(map);
		map.clear();
	}
}
BENCHMARK_TEMPLATE(BM_MapFillClear, core::Map<int, int, 1024>)->Arg(1024);
BENCHMARK_TEMPLATE(BM_MapFillClear, core::DynamicMap<int, int, 1024>)->Arg(1024);

static void BM_DynamicMapReset(benchmark::State &state) {
	const int n = (int)state.range(0);
	core::DynamicMap<int, int, 1024> map;
	for (auto _ : state) {
		for (int i = 0; i < n; ++i) {
			map.put(i, i);
		}
		benchmark::DoNotOptimize(map);
		map.reset();
	}
}
BENCHMARK(BM_DynamicMapReset)->Arg(256)->Arg(1024);

static void BM_MultiMapFillClear(benchmark::State &state) {
	core::DynamicMultiMap<int, int, 512> map;
	for (auto _ : state) {
		for (int i = 0; i < 1024; ++i) {
			map.insert(i / 2, i);
		}
		benchmark::DoNotOptimize(map);
		map.clear();
	}
}
BENCHMARK(BM_MultiMapFillClear);

template<class C>
void BM_StringLookup(benchmark::State &state) {
	const int n = (int)state.range(0);
	C map;
	core::DynamicArray<typename C::key_type> keys;
	keys.reserve(n);
	for (int i = 0; i < n; ++i) {
		keys.emplace_back(core::String::format("key-%d", i));
		map.put(keys.back(), true);
	}
	for (auto _ : state) {
		int hits = 0;
		for (const typename C::key_type &key : keys) {
			hits += map.hasKey(key);
		}
		benchmark::DoNotOptimize(hits);
	}
}
BENCHMARK_TEMPLATE(BM_StringLookup, core::StringMap<bool, 257>)->Arg(32)->Arg(1024);
BENCHMARK_TEMPLATE(BM_StringLookup, core::DynamicStringMap<bool, 257>)->Arg(32)->Arg(1024);
BENCHMARK_TEMPLATE(BM_StringLookup, core::StringSet)->Arg(32)->Arg(1024);

static void BM_MRUBuffer(benchmark::State &state) {
	core::MRUBuffer<int> data;
	for (auto _ : state) {
		for (int i = 0; i < 256; ++i) {
			data.push(i % 16);
		}
		benchmark::DoNotOptimize(data);
	}
}
BENCHMARK(BM_MRUBuffer);

template<class C>
void BM_SetBits(benchmark::State &state) {
	C bits;
	if constexpr (core::is_same<C, core::DynamicBitSet>::value) {
		bits.resize(8192);
	}
	for (auto _ : state) {
		for (size_t i = 0; i < 8192; ++i) {
			bits.set(i, true);
		}
		benchmark::DoNotOptimize(bits);
		bits.clear();
	}
}
BENCHMARK_TEMPLATE(BM_SetBits, core::BitSet<8192>);
BENCHMARK_TEMPLATE(BM_SetBits, core::DynamicBitSet);

static void BM_DynamicBitSetGrow(benchmark::State &state) {
	for (auto _ : state) {
		core::DynamicBitSet bits;
		for (size_t i = 1; i <= 8192; ++i) {
			bits.resize(i);
		}
		benchmark::DoNotOptimize(bits);
	}
}
BENCHMARK(BM_DynamicBitSetGrow);
} // namespace
