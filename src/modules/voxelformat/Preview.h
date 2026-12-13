/**
 * @file
 */

#pragma once

#include "voxelformat/VolumeFormat.h"

namespace voxelformat {

// Bound automatic decoding in the file dialog and the asset browser.
constexpr uint64_t MaxPreviewBytes = 16u * 1024u * 1024u;

inline bool canPreviewModel(const core::String &path, uint64_t bytes) {
	return bytes <= MaxPreviewBytes && isModelFormat(path) && !isMeshFormat(path, false);
}

} // namespace voxelformat
