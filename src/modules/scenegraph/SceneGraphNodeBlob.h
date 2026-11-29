/**
 * @file
 */

#pragma once

#include "core/SharedPtr.h"
#include "core/collection/Buffer.h"
#include <stdint.h>

namespace scenegraph {

using BlobData = core::Buffer<uint8_t>;
using SceneGraphNodeBlobData = core::SharedPtr<const BlobData>;

} // namespace scenegraph
