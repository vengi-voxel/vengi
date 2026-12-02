/**
 * @file
 */

#include "VoxelModificationHandler.h"
#include "core/ScopedPtr.h"
#include "scenegraph/SceneGraphNode.h"
#include "voxedit-util/SceneManager.h"
#include "voxel/RawVolume.h"

namespace voxedit {

VoxelModificationHandler::VoxelModificationHandler(SceneManager *sceneMgr) : _sceneMgr(sceneMgr) {
}

void VoxelModificationHandler::execute(const network::ClientId &, VoxelModificationMessage *message) {
	const core::UUID &uuid = message->nodeUUID();
	const core::String &uuidStr = uuid.str();
	scenegraph::SceneGraphNode *node = _sceneMgr->sceneGraph().findNodeByUUID(uuid);
	if (node == nullptr) {
		Log::warn("Received voxel modification for unknown node UUID %s", uuidStr.c_str());
		return;
	}
	if (!node->isModelNode()) {
		Log::warn("Received voxel modification for non-model node UUID %s", uuidStr.c_str());
		return;
	}
	const voxel::Region &region = message->region();
	if (!region.isValid()) {
		Log::warn("Received voxel modification with invalid region for node UUID %s", uuidStr.c_str());
		return;
	}
	const core::ScopedPtr<voxel::RawVolume> v(
		memento::MementoData::decodeVolume(message->compressedData(), message->compressedSize(), region));
	if (!v) {
		return;
	}
	Client &client = _sceneMgr->client();
	client.lockListener();
	const voxel::Region &volumeRegion = message->volumeRegion();
	voxel::RawVolume *currentVolume = node->volume();
	if (currentVolume != nullptr && volumeRegion.isValid() && currentVolume->region() != volumeRegion) {
		_sceneMgr->nodeResize(node->uuid(), volumeRegion);
	}
	_sceneMgr->nodeUpdatePartialVolume(*node, *v);
	client.unlockListener();
}

} // namespace voxedit
