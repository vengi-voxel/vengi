/**
 * @file
 */

#pragma once

#include <stddef.h>

#ifdef _WIN32
#include "Windows.h"
#include <io.h>
#else
#include <sys/select.h>
#include <unistd.h>
#endif

namespace app {

int systemTotalMemoryMiB();
double systemProcessMemoryGB();
bool systemTerminalSupportsSixel();
bool isDA1ResponseComplete(const char *response, size_t len);
bool parseDA1SixelResponse(const char *response, size_t len);

} // namespace app
