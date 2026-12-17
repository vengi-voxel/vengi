/**
 * @file
 */

#include "Async.h"
#include "core/TraceScoped.h"
#include "app/App.h"
#include "core/concurrent/ThreadPool.h"
#include "core/Log.h"
#include <SDL3/SDL_init.h>

namespace app {

namespace {

struct MainThreadCall {
	core::Function<void()> fn;
	bool destroyAfterCall = false;
};

static void SDLCALL runOnMainThreadCallback(void *userdata) {
	MainThreadCall *call = static_cast<MainThreadCall *>(userdata);
	call->fn();
	if (call->destroyAfterCall) {
		delete call;
	}
}

struct ParallelChunks {
	int start;
	int end;
	int64_t size = 0;
	int count = 0;

	ParallelChunks(int first, int last) : start(first), end(last) {
		if (start >= end) {
			return;
		}
		const int threads = app::App::getInstance()->threads();
		const int64_t length = (int64_t)end - start;
		size = threads > 1 ? (length + threads - 1) / threads : length;
		count = (int)((length + size - 1) / size);
	}

	int offset(int index) const {
		return (int)core_min(start + index * size, end);
	}
};

} // namespace

int for_parallel_size(int start, int end) {
	return ParallelChunks(start, end).count;
}

void for_not_parallel_impl(int start, int end, ForParallelFunc fn, void *ctx) {
	core_trace_scoped(for_not_parallel);
	if (start >= end)
		return;
	fn(ctx, start, end);
}

void for_parallel_impl(int start, int end, ForParallelFunc fn, void *ctx, bool wait) {
	core_trace_scoped(for_parallel);
	const ParallelChunks chunks(start, end);
	if (chunks.count == 0) {
		return;
	}
	if (chunks.count == 1) {
		fn(ctx, start, end);
		return;
	}

	const core::ThreadPoolPtr &pool = app::App::getInstance()->threadPool();
	if (wait) {
		pool->parallelFor(chunks.count, [&](int i) {
			fn(ctx, chunks.offset(i), chunks.offset(i + 1));
		});
		return;
	}
	for (int i = 0; i < chunks.count; ++i) {
		const int first = chunks.offset(i);
		const int last = chunks.offset(i + 1);
		pool->schedule([first, last, fn, ctx]() { fn(ctx, first, last); });
	}
}

void schedule(core::Function<void()> &&f) {
	app::App::getInstance()->schedule(core::forward<core::Function<void()>>(f));
}

bool runOnMainThread(core::Function<void()> &&f, bool waitComplete) {
	if (SDL_IsMainThread()) {
		f();
		return true;
	}

	if (waitComplete) {
		MainThreadCall call;
		call.fn = core::forward<core::Function<void()>>(f);
		if (!SDL_RunOnMainThread(runOnMainThreadCallback, &call, true)) {
			Log::error("Failed to schedule callback on main thread: %s", SDL_GetError());
			return false;
		}
		return true;
	}

	MainThreadCall *call = new MainThreadCall();
	call->fn = core::forward<core::Function<void()>>(f);
	call->destroyAfterCall = true;
	if (!SDL_RunOnMainThread(runOnMainThreadCallback, call, false)) {
		Log::error("Failed to schedule callback on main thread: %s", SDL_GetError());
		delete call;
		return false;
	}
	return true;
}

} // namespace app
