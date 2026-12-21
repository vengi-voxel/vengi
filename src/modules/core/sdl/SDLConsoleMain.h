/**
 * @file
 */

#pragma once

// Include only in the entry point. SDL reads the Windows command line as UTF-16
// and passes UTF-8 arguments to main. The linker still selects the console subsystem.
#ifdef _WIN32
#undef SDL_MAIN_HANDLED
#include <SDL3/SDL_main.h>
#endif
