/**
 * @file
 */

#include "io/FileStream.h"
#include "io/Filesystem.h"
#include "io/ZipArchive.h"
#include <emscripten/emscripten.h>

extern "C" EMSCRIPTEN_KEEPALIVE bool zip_output(const char *directory, const char *filename) {
	io::Filesystem fs;
	core::DynamicArray<io::FilesystemEntry> files;
	fs.list(core::Path(directory), files);
	io::FileStream output(fs.open(core::Path(filename), io::FileMode::SysWrite));
	io::ZipArchive archive;
	if (files.empty() || !output.valid() || !archive.init(&output)) {
		return false;
	}
	for (const io::FilesystemEntry &file : files) {
		io::FileStream input(fs.open(file.fullPath, io::FileMode::SysRead));
		if (!input.valid() || !archive.write(file.name, input)) {
			return false;
		}
	}
	return true;
}
