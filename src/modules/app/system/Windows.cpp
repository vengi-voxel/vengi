/**
 * @file
 */

#include "System.h"

#include <SDL3/SDL_cpuinfo.h>
#include "core/StandardLib.h"
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN 1
#endif
#include <windows.h>
#include <process.h>
#include <psapi.h>
#include <stdio.h>

#ifndef ENABLE_VIRTUAL_TERMINAL_PROCESSING
#define ENABLE_VIRTUAL_TERMINAL_PROCESSING 0x0004
#endif
#ifndef ENABLE_VIRTUAL_TERMINAL_INPUT
#define ENABLE_VIRTUAL_TERMINAL_INPUT 0x0200
#endif

static HANDLE alarmThread = nullptr;
static HANDLE alarmCancel = nullptr;

static unsigned __stdcall alarm_thread(void *param) {
	int seconds = *(int *)param;
	core_free(param);

	// Wait for either cancel or timeout
	DWORD res = WaitForSingleObject(alarmCancel, seconds * 1000);
	if (res == WAIT_TIMEOUT) {
		fprintf(stderr, "alarm_win: timeout (%d seconds) expired - terminating\n", seconds);
		TerminateProcess(GetCurrentProcess(), 1);
	}
	return 0;
}

void alarm(int seconds) {
	// Cancel any previous alarm
	if (alarmThread) {
		SetEvent(alarmCancel); // signal cancel
		WaitForSingleObject(alarmThread, INFINITE);
		CloseHandle(alarmThread);
		alarmThread = nullptr;
	}

	if (seconds <= 0)
		return; // POSIX alarm(0): cancel

	if (!alarmCancel) {
		alarmCancel = CreateEvent(nullptr, FALSE, FALSE, nullptr);
	}

	int *param = (int *)core_malloc(sizeof(int));
	if (!param)
		return;
	*param = seconds;

	unsigned tid;
	alarmThread = (HANDLE)_beginthreadex(nullptr, 0, alarm_thread, param, 0, &tid);
}

namespace app {

int systemTotalMemoryMiB() {
	return SDL_GetSystemRAM();
}

double systemProcessMemoryGB() {
	PROCESS_MEMORY_COUNTERS counters;
	if (!GetProcessMemoryInfo(GetCurrentProcess(), &counters, sizeof(counters))) {
		return 0.0;
	}
	return (double)counters.WorkingSetSize / (1024.0 * 1024.0 * 1024.0);
}

bool systemTerminalSupportsSixel() {
	static int cached = -1;
	if (cached != -1) {
		return cached == 1;
	}
	if (_isatty(_fileno(stdout)) == 0) {
		cached = 0;
		return false;
	}
	HANDLE hOut = GetStdHandle(STD_OUTPUT_HANDLE);
	HANDLE hIn = GetStdHandle(STD_INPUT_HANDLE);
	if (hOut == INVALID_HANDLE_VALUE || hOut == nullptr || hIn == INVALID_HANDLE_VALUE || hIn == nullptr) {
		cached = 0;
		return false;
	}
	DWORD origOutMode = 0;
	DWORD origInMode = 0;
	if (!GetConsoleMode(hOut, &origOutMode) || !GetConsoleMode(hIn, &origInMode)) {
		cached = 0;
		return false;
	}
	if (!SetConsoleMode(hOut, origOutMode | ENABLE_VIRTUAL_TERMINAL_PROCESSING)) {
		cached = 0;
		return false;
	}
	const DWORD newInMode = (origInMode | ENABLE_VIRTUAL_TERMINAL_INPUT) & ~(DWORD)(ENABLE_LINE_INPUT | ENABLE_ECHO_INPUT);
	if (!SetConsoleMode(hIn, newInMode)) {
		SetConsoleMode(hOut, origOutMode);
		cached = 0;
		return false;
	}

	const char da1Query[] = "\033[c";
	DWORD written = 0;
	char buf[256];
	size_t totalRead = 0;
	if (WriteConsoleA(hOut, da1Query, (DWORD)(sizeof(da1Query) - 1), &written, nullptr) &&
		written == (DWORD)(sizeof(da1Query) - 1)) {
		const ULONGLONG startMs = GetTickCount64();
		const ULONGLONG timeoutMs = 150;
		while (totalRead < sizeof(buf)) {
			const ULONGLONG elapsedMs = GetTickCount64() - startMs;
			if (elapsedMs >= timeoutMs) {
				break;
			}
			const DWORD remainingMs = (DWORD)(timeoutMs - elapsedMs);
			const DWORD waitRes = WaitForSingleObject(hIn, remainingMs);
			if (waitRes != WAIT_OBJECT_0) {
				break;
			}
			INPUT_RECORD records[32];
			DWORD numRead = 0;
			if (!ReadConsoleInputA(hIn, records, 32, &numRead) || numRead == 0) {
				break;
			}
			for (DWORD i = 0; i < numRead && totalRead < sizeof(buf); ++i) {
				if (records[i].EventType == KEY_EVENT && records[i].Event.KeyEvent.bKeyDown &&
					records[i].Event.KeyEvent.uChar.AsciiChar != 0) {
					buf[totalRead++] = records[i].Event.KeyEvent.uChar.AsciiChar;
				}
			}
			if (isDA1ResponseComplete(buf, totalRead)) {
				break;
			}
		}
	}

	SetConsoleMode(hIn, origInMode);
	SetConsoleMode(hOut, origOutMode);

	cached = parseDA1SixelResponse(buf, totalRead) ? 1 : 0;
	return cached == 1;
}

} // namespace app
