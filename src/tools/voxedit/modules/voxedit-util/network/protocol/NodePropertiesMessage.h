/**
 * @file
 */

#pragma once

#include "voxedit-util/network/SceneProtocolMessage.h"

#include "memento/MementoHandler.h"
#include "voxedit-util/network/ProtocolIds.h"

namespace voxedit {

/**
 * @brief Scene graph node properties and attachment update.
 */
class NodePropertiesMessage : public SceneProtocolMessage {
private:
	core::UUID _nodeUUID;
	scenegraph::SceneGraphNodeType _nodeType = scenegraph::SceneGraphNodeType::Unknown;
	scenegraph::SceneGraphNodeProperties _properties;
	scenegraph::SceneGraphNodeBlobData _blobData;
	bool _decoded = false;

	bool writeProperties() {
		return writeUUID(_nodeUUID) && writeUInt8((uint8_t)_nodeType) &&
			   serializeProperties(_properties) && serializeNodeBlobs(_nodeType, _blobData);
	}

public:
	NodePropertiesMessage(const memento::MementoState &state)
		: SceneProtocolMessage(PROTO_NODE_PROPERTIES), _nodeUUID(state.nodeUUID), _nodeType(state.nodeType),
		  _properties(state.properties), _blobData(state.blobData) {
		if (writeProperties()) {
			writeSize();
		}
	}

	NodePropertiesMessage(network::MessageStream &in) {
		_id = PROTO_NODE_PROPERTIES;
		uint8_t type;
		if (in.readUUID(_nodeUUID) == -1 || in.readUInt8(type) == -1 ||
			type >= (uint8_t)scenegraph::SceneGraphNodeType::Max) {
			Log::error("Failed to read node ID and type for node properties");
			return;
		}
		_nodeType = (scenegraph::SceneGraphNodeType)type;
		_decoded = deserializeProperties(in, _properties) && deserializeNodeBlobs(in, _nodeType, _blobData);
	}

	void writeBack() override {
		if (writeInt32(0) && writeUInt8(_id) && writeProperties()) {
			writeSize();
		}
	}

	bool decoded() const {
		return _decoded;
	}

	const core::UUID &nodeUUID() const {
		return _nodeUUID;
	}

	scenegraph::SceneGraphNodeType nodeType() const {
		return _nodeType;
	}

	const scenegraph::SceneGraphNodeProperties &properties() const {
		return _properties;
	}

	const scenegraph::SceneGraphNodeBlobData &blobData() const {
		return _blobData;
	}
};

} // namespace voxedit
