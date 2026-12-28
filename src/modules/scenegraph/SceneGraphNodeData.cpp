/**
 * @file
 */

#include "SceneGraphNodeData.h"
#include "core/StringUtil.h"
#include "io/FormatDescription.h"
#include "math/Scalar.h"
#include <SDL3/SDL_stdinc.h>

namespace scenegraph {

SceneGraphNodeData::SceneGraphNodeData(const core::UUID &uuid) : Super(SceneGraphNodeType::Data, uuid) {
}

bool SceneGraphNodeData::isLuaDataNode() const {
	return property(PropMimetype) == io::format::lua()->mimeType();
}

bool SceneGraphNodeData::isSceneScript() const {
	return isLuaDataNode() && property(PropRole) == "scene-script";
}

bool SceneGraphNodeData::isSceneScriptModule() const {
	return hasBlobData() && isLuaDataNode() && property(PropRole) == "scene-module";
}

static const io::FormatDescription *findFormat(const core::String &mime, const io::FormatDescription *format) {
	for (; format->valid(); ++format) {
		if (mime == format->mimetype) {
			return format;
		}
	}
	return nullptr;
}

const io::FormatDescription *SceneGraphNodeData::imageDataFormat() const {
	return findFormat(property(PropMimetype), io::format::images());
}

const io::FormatDescription *SceneGraphNodeData::fontDataFormat() const {
	return findFormat(property(PropMimetype), io::format::fonts());
}

const io::FormatDescription *SceneGraphNodeData::audioDataFormat() const {
	return findFormat(property(PropMimetype), io::format::audio());
}

static float audioProperty(const SceneGraphNodeData &node, const char *key, float fallback, float min, float max) {
	const core::String value = node.property(key);
	char *end;
	const float parsed = (float)SDL_strtod(value.c_str(), &end);
	if (end == value.c_str() || *end != '\0' || !math::isfinite(parsed)) {
		return fallback;
	}
	return math::clamp(parsed, min, max);
}

float SceneGraphNodeData::audioRange() const {
	return audioProperty(*this, PropAudioRange, 32.0f, 0.0f, 1000000.0f);
}

float SceneGraphNodeData::audioVolume() const {
	return audioProperty(*this, PropAudioVolume, 1.0f, 0.0f, 1.0f);
}

float SceneGraphNodeData::audioPitch() const {
	return audioProperty(*this, PropAudioPitch, 1.0f, 0.125f, 8.0f);
}

bool SceneGraphNodeData::audioLoop() const {
	return core::string::toBool(property(PropAudioLoop));
}

bool SceneGraphNodeData::setBlobData(const void *bytes, size_t size) {
	if (size == 0) {
		clearBlobData();
		return true;
	}
	if (bytes == nullptr || size > MaxBlobBytes) {
		return false;
	}
	BlobData buf(size);
	core_memcpy(buf.data(), bytes, size);
	_blobData = core::make_shared<BlobData>(core::move(buf));
	return true;
}

} // namespace scenegraph
