/**
 * @file
 */

#pragma once

#include "voxedit-util/network/SceneProtocolMessage.h"

#include "core/String.h"
#include "memento/MementoHandler.h"
#include "scenegraph/SceneGraphNode.h"
#include "voxedit-util/network/ProtocolIds.h"
#include "math/Vec3f.h"

namespace voxedit {

/**
 * @brief Scene graph node added message
 */
class NodeAddedMessage : public SceneProtocolMessage {
private:
	core::UUID _parentUUID;
	core::UUID _nodeUUID;
	core::UUID _referenceUUID;
	core::String _name;
	scenegraph::SceneGraphNodeType _nodeType = scenegraph::SceneGraphNodeType::Unknown;
	math::Vec3f _pivot{0.0f};
	palette::Palette _palette;
	scenegraph::SceneGraphNodeProperties _properties;
	scenegraph::SceneGraphKeyFramesMap _keyFrames;
	uint32_t _compressedSize = 0;
	uint8_t *_compressedData = nullptr;
	voxel::Region _region;
	scenegraph::SceneGraphNodeBlobData _blobData;
	bool _decoded = false;

public:
	NodeAddedMessage(const memento::MementoState &state) : SceneProtocolMessage(PROTO_NODE_ADDED) {
		if (!writeUUID(state.parentUUID)) {
			Log::error("Failed to write parent UUID");
			return;
		}
		if (!writeUUID(state.nodeUUID)) {
			Log::error("Failed to write node UUID");
			return;
		}
		if (!writeUUID(state.referenceUUID)) {
			Log::error("Failed to write reference UUID");
			return;
		}
		if (!writePascalStringUInt16LE(state.name)) {
			Log::error("Failed to write node name");
			return;
		}
		if (!writeUInt8((uint8_t)state.nodeType)) {
			Log::error("Failed to write node type");
			return;
		}
		if (!serializeVec3(state.pivot)) {
			return;
		}
		if (!serializePalette(state.palette)) {
			return;
		}
		if (!serializeProperties(state.properties)) {
			return;
		}
		if (state.nodeType == scenegraph::SceneGraphNodeType::Model) {
			if (!serializeRegion(state.volumeRegion())) {
				return;
			}
			if (!serializeVolume(state.data.buffer(), state.data.size())) {
				return;
			}
		}
		if (!serializeNodeBlobs(state.nodeType, state.blobData)) {
			return;
		}
		if (!serializeKeyFrames(state.keyFrames)) {
			return;
		}
		writeSize();
	}
	NodeAddedMessage(network::MessageStream &in) {
		_id = PROTO_NODE_ADDED;
		if (in.readUUID(_parentUUID) == -1) {
			Log::error("Failed to read parent UUID");
			return;
		}
		if (in.readUUID(_nodeUUID) == -1) {
			Log::error("Failed to read node UUID");
			return;
		}
		if (in.readUUID(_referenceUUID) == -1) {
			Log::error("Failed to read reference UUID");
			return;
		}
		if (!in.readPascalStringUInt16LE(_name)) {
			Log::error("Failed to read node name");
			_name = "";
			return;
		}
		uint8_t type;
		if (in.readUInt8(type) == -1 || type >= (uint8_t)scenegraph::SceneGraphNodeType::Max) {
			Log::error("Failed to read node type for node: %s (%s)", _name.c_str(), _nodeUUID.str().c_str());
			_nodeType = scenegraph::SceneGraphNodeType::Unknown;
			return;
		}
		_nodeType = (scenegraph::SceneGraphNodeType)type;
		if (!deserializeVec3(in, _pivot)) {
			Log::error("Failed to deserialize pivot for node: %s (%s)", _name.c_str(), _nodeUUID.str().c_str());
			return;
		}
		if (!deserializePalette(in, _palette)) {
			Log::error("Failed to deserialize palette for node: %s (%s)", _name.c_str(), _nodeUUID.str().c_str());
			return;
		}
		if (!deserializeProperties(in, _properties)) {
			Log::error("Failed to deserialize properties for node: %s (%s)", _name.c_str(), _nodeUUID.str().c_str());
			return;
		}
		if (_nodeType == scenegraph::SceneGraphNodeType::Model) {
			if (!deserializeRegion(in, _region)) {
				Log::error("Failed to deserialize region for node: %s (%s)", _name.c_str(), _nodeUUID.str().c_str());
				return;
			}
			if (!deserializeVolume(in, _compressedSize, _compressedData)) {
				Log::error("Failed to deserialize volume for node: %s (%s)", _name.c_str(), _nodeUUID.str().c_str());
				return;
			}
		}
		if (!deserializeNodeBlobs(in, _nodeType, _blobData)) {
			Log::error("Failed to deserialize node blobs for node: %s (%s)", _name.c_str(), _nodeUUID.str().c_str());
			return;
		}
		if (!deserializeKeyFrames(in, _keyFrames)) {
			Log::error("Failed to deserialize key frames for node: %s (%s)", _name.c_str(), _nodeUUID.str().c_str());
			return;
		}
		_decoded = true;
	}

	bool decoded() const {
		return _decoded;
	}

	~NodeAddedMessage() override {
		delete[] _compressedData;
	}

	void writeBack() override {
		if (!writeInt32(0) || !writeUInt8(_id)) {
			Log::error("Failed to write header in NodeAddedMessage::writeBack");
			return;
		}
		if (!writeUUID(_parentUUID) || !writeUUID(_nodeUUID) || !writeUUID(_referenceUUID)) {
			Log::error("Failed to write UUIDs in NodeAddedMessage::writeBack");
			return;
		}
		if (!writePascalStringUInt16LE(_name)) {
			Log::error("Failed to write node name in NodeAddedMessage::writeBack");
			return;
		}
		if (!writeUInt8((uint8_t)_nodeType)) {
			Log::error("Failed to write node type in NodeAddedMessage::writeBack");
			return;
		}
		if (!serializeVec3(_pivot)) {
			Log::error("Failed to serialize pivot in NodeAddedMessage::writeBack");
			return;
		}
		if (!serializePalette(_palette)) {
			Log::error("Failed to serialize palette in NodeAddedMessage::writeBack");
			return;
		}
		if (!serializeProperties(_properties)) {
			Log::error("Failed to serialize properties in NodeAddedMessage::writeBack");
			return;
		}
		if (_nodeType == scenegraph::SceneGraphNodeType::Model) {
			if (!serializeRegion(_region)) {
				Log::error("Failed to serialize region in NodeAddedMessage::writeBack");
				return;
			}
			if (!serializeVolume(_compressedData, _compressedSize)) {
				Log::error("Failed to serialize volume in NodeAddedMessage::writeBack");
				return;
			}
		}
		if (!serializeNodeBlobs(_nodeType, _blobData)) {
			Log::error("Failed to serialize node blobs in NodeAddedMessage::writeBack");
			return;
		}
		if (!serializeKeyFrames(_keyFrames)) {
			Log::error("Failed to serialize key frames in NodeAddedMessage::writeBack");
			return;
		}
		writeSize();
	}
	const core::UUID &parentUUID() const {
		return _parentUUID;
	}
	const core::UUID &nodeUUID() const {
		return _nodeUUID;
	}
	const core::UUID &referenceUUID() const {
		return _referenceUUID;
	}
	const core::String &name() const {
		return _name;
	}
	scenegraph::SceneGraphNodeType nodeType() const {
		return _nodeType;
	}
	const math::Vec3f &pivot() const {
		return _pivot;
	}
	const palette::Palette &palette() const {
		return _palette;
	}
	const scenegraph::SceneGraphNodeProperties &properties() const {
		return _properties;
	}
	const scenegraph::SceneGraphKeyFramesMap &keyFrames() const {
		return _keyFrames;
	}
	uint32_t compressedSize() const {
		return _compressedSize;
	}
	const uint8_t *compressedData() const {
		return _compressedData;
	}
	const voxel::Region &region() const {
		return _region;
	}
	const scenegraph::SceneGraphNodeBlobData &blobData() const {
		return _blobData;
	}
};

} // namespace voxedit
