/**
 * @file
 */

#include "app/ForParallel.h"
#include "app/benchmark/AbstractBenchmark.h"
#include "core/collection/Buffer.h"
#include "core/concurrent/Concurrency.h"

namespace app {

class AsyncBenchmark : public AbstractBenchmark {
public:
	AsyncBenchmark() : AbstractBenchmark(core::mostcpus()) {
	}
};

BENCHMARK_DEFINE_F(AsyncBenchmark, Dispatch)(benchmark::State &state) {
	const int count = (int)state.range(0);
	for (auto _ : state) {
		app::for_parallel(0, count, [](int, int) {});
	}
}

BENCHMARK_DEFINE_F(AsyncBenchmark, WriteIndices)(benchmark::State &state) {
	const int count = (int)state.range(0);
	core::Buffer<int> values;
	values.resize(count);
	for (auto _ : state) {
		app::for_parallel(0, count, [&](int start, int end) {
			for (int i = start; i < end; ++i) {
				values[i] = i;
			}
		});
		benchmark::ClobberMemory();
	}
}

BENCHMARK_REGISTER_F(AsyncBenchmark, Dispatch)->Arg(2)->Arg(128)->MeasureProcessCPUTime()->UseRealTime();
BENCHMARK_REGISTER_F(AsyncBenchmark, WriteIndices)->Arg(128)->Arg(1048576)->MeasureProcessCPUTime()->UseRealTime();

} // namespace app
