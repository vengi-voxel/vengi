/**
 * @file
 */

#include "System.h"

#include <SDL3/SDL_cpuinfo.h>
#include <SDL3/SDL_stdinc.h>
#include <SDL3/SDL_timer.h>

#include <stdio.h>

#if !defined(__EMSCRIPTEN__) && !defined(__ANDROID__)
#include <fcntl.h>
#include <termios.h>
#endif

#ifdef __APPLE__
#include <mach/mach.h>
#endif

namespace app {

int systemTotalMemoryMiB() {
	return SDL_GetSystemRAM();
}

double systemProcessMemoryGB() {
#if defined(__linux__)
	FILE *f = fopen("/proc/self/statm", "r");
	if (!f) {
		return 0.0;
	}
	long total = 0;
	long resident = 0;
	if (fscanf(f, "%ld %ld", &total, &resident) != 2) {
		fclose(f);
		return 0.0;
	}
	fclose(f);
	const long pageSize = sysconf(_SC_PAGESIZE);
	return (double)resident * (double)pageSize / (1024.0 * 1024.0 * 1024.0);
#elif defined(__APPLE__)
	mach_task_basic_info info;
	mach_msg_type_number_t count = MACH_TASK_BASIC_INFO_COUNT;
	const kern_return_t result =
		task_info(mach_task_self(), MACH_TASK_BASIC_INFO, reinterpret_cast<task_info_t>(&info), &count);
	if (result != KERN_SUCCESS) {
		return 0.0;
	}
	return (double)info.resident_size / (1024.0 * 1024.0 * 1024.0);
#else
	return 0.0;
#endif
}

bool systemTerminalSupportsSixel() {
#if defined(__EMSCRIPTEN__) || defined(__ANDROID__)
	return false;
#else
	static int cached = -1;
	if (cached != -1) {
		return cached == 1;
	}
	if (!isatty(STDOUT_FILENO)) {
		cached = 0;
		return false;
	}
	const char *term = SDL_getenv("TERM");
	if (term == nullptr || term[0] == '\0' || SDL_strcmp(term, "dumb") == 0) {
		cached = 0;
		return false;
	}

	int readFd = -1;
	int writeFd = -1;
	bool openedTty = false;
	int ttyFd = open("/dev/tty", O_RDWR | O_NOCTTY);
	if (ttyFd >= 0) {
		readFd = ttyFd;
		writeFd = ttyFd;
		openedTty = true;
	} else {
		if (!isatty(STDIN_FILENO)) {
			cached = 0;
			return false;
		}
		readFd = STDIN_FILENO;
		writeFd = STDOUT_FILENO;
	}

	struct termios origTermios;
	if (tcgetattr(readFd, &origTermios) != 0) {
		if (openedTty) {
			close(ttyFd);
		}
		cached = 0;
		return false;
	}

	struct termios raw = origTermios;
	raw.c_lflag &= ~(tcflag_t)(ICANON | ECHO);
	raw.c_cc[VMIN] = 0;
	raw.c_cc[VTIME] = 0;
	if (tcsetattr(readFd, TCSANOW, &raw) != 0) {
		if (openedTty) {
			close(ttyFd);
		}
		cached = 0;
		return false;
	}

	const char da1Query[] = "\033[c";
	const ssize_t written = write(writeFd, da1Query, sizeof(da1Query) - 1);
	char buf[256];
	size_t totalRead = 0;
	if (written == (ssize_t)(sizeof(da1Query) - 1)) {
		const uint64_t startMs = SDL_GetTicks();
		const uint64_t timeoutMs = 100;
		while (totalRead < sizeof(buf)) {
			const uint64_t elapsedMs = SDL_GetTicks() - startMs;
			if (elapsedMs >= timeoutMs) {
				break;
			}
			const uint64_t remainingMs = timeoutMs - elapsedMs;
			fd_set readfds;
			FD_ZERO(&readfds);
			FD_SET(readFd, &readfds);
			struct timeval tv;
			tv.tv_sec = (long)(remainingMs / 1000);
			tv.tv_usec = (long)((remainingMs % 1000) * 1000);
			const int sel = select(readFd + 1, &readfds, nullptr, nullptr, &tv);
			if (sel <= 0) {
				break;
			}
			const ssize_t n = read(readFd, buf + totalRead, sizeof(buf) - totalRead);
			if (n <= 0) {
				break;
			}
			totalRead += (size_t)n;
			if (isDA1ResponseComplete(buf, totalRead)) {
				break;
			}
		}
	}

	tcsetattr(readFd, TCSANOW, &origTermios);
	if (openedTty) {
		close(ttyFd);
	}

	cached = parseDA1SixelResponse(buf, totalRead) ? 1 : 0;
	return cached == 1;
#endif
}

} // namespace app
