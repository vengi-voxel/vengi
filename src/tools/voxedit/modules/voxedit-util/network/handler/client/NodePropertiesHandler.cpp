/**
 * @file
 */

#include "NodePropertiesHandler.h"
#include "scenegraph/SceneGraphNode.h"
#include "voxedit-util/SceneManager.h"

namespace voxedit {

NodePropertiesHandler::NodePropertiesHandler(SceneManager *sceneMgr) : _sceneMgr(sceneMgr) {
}

void NodePropertiesHandler::execute(const network::ClientId &, NodePropertiesMessage *message) {
	const core::UUID &uuid = message->nodeUUID();
	scenegraph::SceneGraphNode *node = _sceneMgr->sceneGraph().findNodeByUUID(uuid);
	if (node == nullptr || node->type() != message->nodeType()) {
		const core::String &uuidStr = uuid.str();
		Log::warn("Received properties for missing or incompatible node %s", uuidStr.c_str());
		return;
	}
	Client &client = _sceneMgr->client();
	client.lockListener();
	_sceneMgr->nodeReplaceProperties(*node, message->properties(), message->blobData());
	client.unlockListener();
}

} // namespace voxedit
