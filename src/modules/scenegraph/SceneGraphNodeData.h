/**
 * @file
 */

#pragma once

#include "SceneGraphNode.h"

namespace io {
struct FormatDescription;
}

namespace scenegraph {

/**
 * @ingroup SceneGraph
 */
class SceneGraphNodeData : public SceneGraphNode {
private:
	using Super = SceneGraphNode;

public:
	SceneGraphNodeData(const core::UUID &uuid = core::UUID());

	bool isLuaDataNode() const;
	bool isSceneScript() const;
	bool isSceneScriptModule() const;

	const io::FormatDescription *imageDataFormat() const;
	const io::FormatDescription *fontDataFormat() const;
	const io::FormatDescription *audioDataFormat() const;
	float audioRange() const;
	float audioVolume() const;
	float audioPitch() const;
	bool audioLoop() const;

	static constexpr size_t MaxBlobBytes = 1024 * 1024;
	void setBlobData(const SceneGraphNodeBlobData &data);
	bool setBlobData(const void *bytes, size_t size);
	void clearBlobData();
};
static_assert(sizeof(SceneGraphNodeData) == sizeof(SceneGraphNode), "Sizes must match - direct casting is performed");

inline void SceneGraphNodeData::setBlobData(const SceneGraphNodeBlobData &data) {
	_blobData = data;
}

inline void SceneGraphNodeData::clearBlobData() {
	_blobData.release();
}

inline SceneGraphNodeData &toDataNode(SceneGraphNode &node) {
	core_assert(node.isDataNode());
	return (SceneGraphNodeData &)node;
}

inline const SceneGraphNodeData &toDataNode(const SceneGraphNode &node) {
	core_assert(node.isDataNode());
	return (const SceneGraphNodeData &)node;
}

inline SceneGraphNodeData *toDataNode(SceneGraphNode *node) {
	return node && node->isDataNode() ? (SceneGraphNodeData *)node : nullptr;
}

inline const SceneGraphNodeData *toDataNode(const SceneGraphNode *node) {
	return node && node->isDataNode() ? (const SceneGraphNodeData *)node : nullptr;
}

} // namespace scenegraph
