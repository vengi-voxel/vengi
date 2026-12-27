/**
 * @file
 * @defgroup SceneGraph SceneGraph
 * @{
 * Stores the node hierarchy of a scene.
 * @}
 */

#pragma once

#include "SceneGraphNode.h"
#include "core/Common.h"
#include "core/DirtyState.h"
#include "core/Optional.h"
#include "core/ScopedPtr.h"
#include "core/UUID.h"
#include "core/collection/Array.h"
#include "core/collection/Buffer.h"
#include "core/collection/DynamicArray.h"
#include "core/collection/DynamicMap.h"
#include "core/collection/DynamicStringMap.h"
#include "core/collection/DynamicParallelMap.h"
#include "core/concurrent/Lock.h"
#include "math/AABB.h"
#include "scenegraph/FrameTransform.h"
#include "scenegraph/FrameTransformCache.h"
#include "scenegraph/SceneGraphListener.h"
#include "scenegraph/ScenePhysics.h"

#include <type_traits>
#include "math/Mat4f.h"

namespace voxel {
class RawVolume;
class SparseVolume;
}

namespace palette {
class Palette;
class NormalPalette;
}

namespace math {
template<class T>
class OBB;
using OBBF = OBB<float>;
}

namespace scenegraph {

struct CollisionNode;
using CollisionNodes = core::DynamicArray<CollisionNode>;

class SceneSpatialIndex;
class SceneGraphNodeCamera;
class SceneGraphNodeData;
using SceneGraphAnimationIds = core::DynamicArray<core::String>;
struct AnimationEvent {
	FrameIndex frame;
	int nodeId;
};
using AnimationEvents = core::DynamicArray<AnimationEvent>;
using SceneGraphNodes = core::DynamicParallelMap<int, SceneGraphNode, 251>;

struct HierarchyEntry {
	const SceneGraphNode *node;
	int parentIndex;
};

enum class NodeMoveFlag : uint8_t {
	None = 0,
	UpdateTransform = 1,
	KeepWorldTransform = 2,

	Max
};

/**
 * @brief The internal format for the save/load methods.
 *
 * @sa SceneGraph
 * @sa SceneGraphNode
 */
class SceneGraph : public core::DirtyState {
protected:
	mutable core_trace_mutex(core::Lock, _spatialMutex, "SceneSpatialIndex");
	mutable core::ScopedPtr<SceneSpatialIndex> _spatialIndex;
	SceneGraphNodes _nodes;
	mutable core::Buffer<HierarchyEntry> _hierarchy;
	using TypeIndex = core::Buffer<SceneGraphNode *>;
	core::Array<TypeIndex, (size_t)SceneGraphNodeType::Max> _nodesByType;
	static bool indexedType(SceneGraphNodeType type) {
		return type == SceneGraphNodeType::Camera || type == SceneGraphNodeType::Light ||
			   type == SceneGraphNodeType::Point || type == SceneGraphNodeType::Data ||
			   type == SceneGraphNodeType::ParticleEmitter;
	}
	// DynamicMap keeps node addresses stable across insertions and moves.
	core::DynamicMap<core::UUID, SceneGraphNode *, 251, core::UUIDHash> _nodesByUUID;
	uint64_t _uuidNamespace = 0;
	int _nextNodeId = 0;
	int _activeNodeId = InvalidNodeId;
	SceneGraphAnimationIds _animations;
	core::String _activeAnimation;
	mutable voxel::Region _region;
	mutable bool _regionDirty = true;
	mutable FrameIndex _cachedMaxFrame = -1;
	const core::UUID _emptyUUID;
	core::Buffer<SceneGraphListener*> _listeners;
	mutable core_trace_mutex(core::Lock, _mutex, "FrameTransformCache");
	mutable FrameTransformCache _frameTransformCache;
	/**
	 * Per-frame world matrices indexed by node id. Filled by @c buildFrameTransforms()
	 * on the main thread so parallel @c transformForFrame() callers avoid the cache lock.
	 */
	mutable core::Buffer<math::Mat4f> _frameWorldMatrices;
	mutable FrameIndex _frameWorldMatricesFrame = InvalidFrame;
	mutable bool _frameWorldMatricesReady = false;
	/** Use solved single-keyframe world matrices directly. */
	mutable bool _frameWorldMatricesStatic = false;
	friend class ScenePhysics;
	ScenePhysics _physics{*this};
	uint64_t _nodeRemovalRevision = 0;
	mutable core::DynamicStringMap<const SceneGraphNodeData *, 127, 32> _rootData;
	mutable bool _rootDataDirty = true;
	void rebindDataNodes();
	uint64_t _scriptRevision = 0;

	SceneSpatialIndex &spatialIndex() const;
	void insertNode(SceneGraphNode &&node);
	bool updateTransforms_r(SceneGraphNode &node, bool updateChildren = true);
	const voxel::RawVolume *solidQueryVolume(const SceneGraphNode &node, FrameIndex frame) const;
	friend class IKSolver;
	bool _hasIK = false;
	void solveIK(FrameIndex frame, math::Mat4f *pose) const;
	voxel::Region calcRegion() const;
	void buildFrameTransforms_r(const SceneGraphNode &node, const math::Mat4f &parentWorld, FrameIndex frameIdx, math::Mat4f *pose) const;
	FrameTransform composeFrameTransform(const SceneGraphNode &node, const math::Mat4f &parentWorld,
										 FrameIndex frameIdx) const;

public:
	SceneGraph();
	/** A non-empty scene ID assigns reproducible UUIDs in insertion order for generated scenes. */
	explicit SceneGraph(const core::String &sceneId);
	virtual ~SceneGraph();

	SceneGraph(SceneGraph&& other) noexcept;
	SceneGraph &operator=(SceneGraph &&move) noexcept;
	/** Copy authored nodes and identities without listeners, script state or simulation. */
	SceneGraph snapshot() const;

	/**
	 * @brief Aligns all model nodes next to other without overlapping and put them to the group
	 */
	void align(int padding = 2);

	int activeNode() const;
	/**
	 * @brief UUID of the active node, or an empty UUID if none is active
	 */
	const core::UUID &activeNodeUUID() const;
	bool setActiveNode(int nodeId);
	bool setActiveNode(const core::UUID &uuid);

	scenegraph::SceneGraphNodeCamera *activeCameraNode() const;

	math::Mat4f worldMatrix(const scenegraph::SceneGraphNode &node, scenegraph::FrameIndex frameIdx = 0, bool applyTransforms = true) const;
	/** Resolve a visible, solid-query candidate and its inverse transform. */
	const voxel::RawVolume *collisionVolume(const SceneGraphNode &node, FrameIndex frame, math::Mat4f &worldToModel) const;

	/**
	 * @brief Returns the first valid palette from any of the nodes
	 */
	palette::Palette &firstPalette() const;
	/**
	 * @brief Returns the first model node or @c nullptr if no model node exists
	 */
	SceneGraphNode *firstModelNode() const;

	inline const SceneGraphNodes &nodes() const {
		return _nodes;
	}

	/** World-space broad phase for model volumes and custom colliders. Callers filter visibility and collision flags.
	 */
	void querySpatialNodes(core::Buffer<const SceneGraphNode *> &out, FrameIndex frame,
						   const math::AABB<float> &area) const;
	void getCollisionNodes(CollisionNodes &out, FrameIndex frameIdx, const math::AABB<float> &aabb) const;

	void fixErrors();
	bool validate() const;
	void setRootUUID(const core::UUID &uuid);

	/**
	 * @brief Merge the palettes of all scene graph model nodes
	 * @param[in] removeUnused If the colors exceed the max palette colors, this will remove the unused colors
	 * besides merging similar colors.
	 * @note The resulting palette can be used to find similar colors in all nodes when e.g. a format only supports
	 * one palette for all nodes
	 * @param[in] emptyIndex Some formats can't e.g. use the first palette index because 0 indicates an empty voxel.
	 * Inform the merge process about skipping that voxel slot
	 * @sa hasMoreThanOnePalette()
	 */
	palette::Palette mergePalettes(bool removeUnused, int emptyIndex = -1) const;
	bool checkSamePalette() const;

	/**
	 * @brief Checks if the scene graph model nodes are using the same palette.
	 * @note This is important for some formats that only support one palette for all nodes and can be used to
	 * decide whether the scene graph should be re-created with all model nodes using the same palette by
	 * remapping the colors.
	 * @sa mergePalettes()
	 */
	bool hasMoreThanOnePalette() const;

	/**
	 * @return The full un-transformed region of the whole scene
	 * @sa sceneRegion()
	 */
	const voxel::Region &region() const;
	voxel::Region maxRegion() const;
	const core::UUID &uuid(int nodeId) const;

	bool isRegistered(SceneGraphListener *listener) const;
	void unregisterListener(SceneGraphListener *listener);
	void registerListener(SceneGraphListener *listener);

	/**
	 * @brief The list of known animation ids
	 */
	const SceneGraphAnimationIds &animations() const;
	bool addAnimation(const core::String &animation);
	bool duplicateAnimation(const core::String &animation, const core::String &newName);
	bool removeAnimation(const core::String &animation);
	bool hasAnimation(const core::String &animation) const;
	// !! Use with care - this is low level, and doesn't sync the node animations in any safe way !!
	bool setAnimations(const core::DynamicArray<core::String> &animations);

	FrameIndex maxFrames() const;
	/**
	 * Checks if at least one of the nodes has multiple keyframes
	 */
	bool hasAnimations() const;

	/**
	 * @brief Interpolates the transforms for the given frame. It searches the keyframe before and after
	 * the given input frame and interpolates according to the given delta frames between the particular
	 * keyframes.
	 * @note Prefer @c buildFrameTransforms() once per frame before many parallel lookups.
	 */
	FrameTransform transformForFrame(const SceneGraphNode &node, FrameIndex frameIdx) const;
	bool visibleForFrame(const SceneGraphNode &node, FrameIndex frame) const;

	/**
	 * @brief Top-down fill of world matrices for @p frameIdx. Call once before parallel
	 * @c transformForFrame usage so lookups are lock-free.
	 */
	void buildFrameTransforms(FrameIndex frameIdx) const;
	/** Parent-first order for frame preparation. Invalidated by structural edits. */
	const core::Buffer<HierarchyEntry> &hierarchy() const;

	void invalidateFrameTransformCache(int nodeId);

	/**
	 * @brief Invalidate the frame transform cache for the given node and mark the max frames as dirty.
	 * Use this whenever keyframes are added, removed, or modified.
	 */
	void markKeyFramesDirty(int nodeId);

	/**
	 * Calculate the region for the whole scene having the transform for the given frame applied
	 */
	math::AABB<float> calculateGroupAABB(const SceneGraphNode &node, FrameIndex frameIdx) const;

	void setAllKeyFramesForNode(SceneGraphNode &node, const SceneGraphKeyFramesMap &keyFrames);

	/**
	 * @brief Change the active animation for all nodes to the given animation
	 * @note This must be called once all nodes are added
	 */
	bool setAnimation(const core::String &animation);
	const core::String &activeAnimation() const;
	/** Collect events in the active animation, including both frame boundaries. */
	AnimationEvents animationEvents(FrameIndex first, FrameIndex last) const;
	static bool supportsAnimationEvents(const SceneGraphNode &node);

	void updateTransforms();
	/**
	 * @param updateChildren If @c false, children preserve their world position when a
	 * parent transform changes - their local transform is adjusted instead.
	 */
	void updateTransforms(bool updateChildren);
	/**
	 * @brief Update transforms in the active animation for the specified node subtrees only.
	 */
	void updateNodeTransforms(const int *nodeIds, size_t count, bool updateChildren = true, bool runIK = true);
	bool hasIKConstraints() const;
	void markMaxFramesDirty();

	/**
	 * @brief We move into the scene graph to make it clear who is owning the volume.
	 *
	 * @param node The node to move
	 * @param parent The parent node id - by default this is 0 which is the root node
	 * @sa @c core::move()
	 * @return the node id that was assigned - or a negative number in case the node wasn't added and an error happened.
	 * @note If an error happened, the node is released.
	 */
	int emplace(SceneGraphNode &&node, int parent = 0);
	int emplace(SceneGraphNode &&node, const core::UUID &parentUUID);

	SceneGraphNode* findNodeByName(const core::String& name);
	SceneGraphNode* findNodeByUUID(const core::UUID& uuid);
	const SceneGraphNode* findNodeByUUID(const core::UUID& uuid) const;
	/**
	 * @brief Resolve the parent of @p node via @c parentUUID().
	 * @return @c nullptr if the node has no parent or the parent UUID is missing from the graph.
	 */
	SceneGraphNode *parentNode(const SceneGraphNode &node);
	const SceneGraphNode *parentNode(const SceneGraphNode &node) const;
	/**
	 * @brief Dense runtime parent handle, or @c InvalidNodeId if none.
	 * Prefer @c parentUUID() / @c parentNode() for identity across undo.
	 */
	int parentId(const SceneGraphNode &node) const;
	const SceneGraphNode* findNodeByName(const core::String& name) const;
	SceneGraphNode* findNodeByPropertyValue(const core::String &key, const core::String &value) const;
	SceneGraphNode* first();

	const SceneGraphNode& root() const;

	/**
	 * @brief Return the next model node in the group first, then continue the search outside the own group
	 */
	int nextModelNode(int nodeId) const;
	int prevModelNode(int nodeId) const;

	/**
	 * @brief Get the current scene graph node
	 * @note It's important to check whether the node exists before calling this method!
	 * @param nodeId The node id that was assigned to the node after adding it to the scene graph
	 * @sa hasNode()
	 * @sa emplace_back()
	 * @return @c SceneGraphNode reference. Undefined if no node was found for the given id!
	 */
	SceneGraphNode& node(int nodeId) const;
	/**
	 * @brief Get the scene graph node by UUID
	 * @note It's important to check whether the node exists before calling this method!
	 * @sa hasNode()
	 * @sa findNodeByUUID()
	 * @return @c SceneGraphNode reference. Falls back to the root node if no node was found for the given UUID!
	 */
	SceneGraphNode &node(const core::UUID &nodeUUID) const;
	bool hasNode(int nodeId) const;
	bool hasNode(const core::UUID &nodeUUID) const;
	bool isReferenced(int nodeId) const;
	bool isReferenced(const core::UUID &nodeUUID) const;
	bool isEffector(int nodeId) const;
	bool isEffector(const core::UUID &nodeUUID) const;
	void setNodeVolume(SceneGraphNode &node, voxel::RawVolume *volume);
	bool removeNode(int nodeId, bool recursive);
	bool removeNode(const core::UUID &nodeUUID, bool recursive);
	bool changeParent(int nodeId, int newParentId, NodeMoveFlag flag = NodeMoveFlag::UpdateTransform);
	bool changeParent(const core::UUID &nodeUUID, const core::UUID &newParentUUID,
					  NodeMoveFlag flag = NodeMoveFlag::UpdateTransform);
	bool nodeHasChildren(const SceneGraphNode &node, int childId) const;
	bool canChangeParent(const SceneGraphNode &node, int newParentId) const;
	bool canChangeParent(const SceneGraphNode &node, const core::UUID &newParentUUID) const;

	/**
	 * @brief Pre-allocated memory in the graph without adding the nodes
	 */
	void reserve(size_t size);
	/**
	 * @return whether the given node type isn't available in the current scene graph instance.
	 */
	bool empty(SceneGraphNodeType type = SceneGraphNodeType::Model) const;
	bool isEmpty() const;
	/**
	 * @return Amount of nodes of the given type in the graph
	 */
	size_t size(SceneGraphNodeType type = SceneGraphNodeType::Model) const;
	size_t nodeSize() const {
		return _nodes.size();
	}

	/**
	 * @sa region()
	 */
	voxel::Region sceneRegion(FrameIndex frameIdx = 0, bool onlyVisible = false) const;
	// only for model, root and group nodes
	voxel::Region sceneRegion(const SceneGraphNode &node, FrameIndex frameIdx = 0) const;
	// only for model nodes
	math::OBBF sceneOBB(const SceneGraphNode &node, FrameIndex frameIdx) const;
	voxel::Region groupRegion(const SceneGraphNode &node, FrameIndex frameIdx) const;

	class MergeResult {
	private:
		mutable voxel::RawVolume *_volume = nullptr;
		core::Optional<palette::Palette> _palette;
		core::Optional<palette::NormalPalette> _normalPalette;

	public:
		MergeResult() = default;
		MergeResult(voxel::RawVolume *volume, const palette::Palette &palette,
					const palette::NormalPalette &normalPalette);
		MergeResult(MergeResult &&other) noexcept;
		MergeResult &operator=(MergeResult &&other) noexcept;
		MergeResult(const MergeResult &) = delete;
		MergeResult &operator=(const MergeResult &) = delete;
		~MergeResult();
		// now it's your pointer
		voxel::RawVolume *volume() const;
		inline bool hasVolume() const {
			return _volume != nullptr;
		}

		const palette::Palette &palette() const;
		const palette::NormalPalette &normalPalette() const;
	};

	void bakeIntoSparse(const FrameIndex &frameIdx, voxel::SparseVolume &merged, const SceneGraphNode &node, const palette::Palette &paletteConversion) const;

	/**
	 * @brief Merge all available nodes into one big volume.
	 * @note If the graph is empty, this returns @c nullptr for the volume and a dummy value for the palette
	 * @note The caller is responsible for deleting the returned volume
	 * @note The palette indices are just taken as they come in. There is no quantization here.
	 */
	MergeResult merge(bool skipHidden = true) const;

	/**
	 * Performs the recursive lookup in case of model references
	 */
	voxel::Region resolveRegion(const SceneGraphNode& node) const;
	const palette::Palette& resolvePalette(const SceneGraphNode &n) const;
	/**
	 * Performs the recursive lookup in case of model references
	 */
	const voxel::RawVolume *resolveVolume(const SceneGraphNode &node) const;
	voxel::RawVolume *resolveVolume(SceneGraphNode &node);

	/**
	 * @brief Delete the owned volumes
	 */
	void clear();

	/**
	 * @brief Scene-level Lua script stored in a Data child of the root.
	 */
	const SceneGraphNodeData *scriptNode(bool *ambiguous = nullptr) const;
	/** Find a uniquely named Data child of the scene root. */
	const SceneGraphNodeData *rootDataNode(const core::String &name, bool *ambiguous = nullptr) const;
	core::String script() const;
	bool hasScript() const;
	bool setScript(const core::String &script);
	void clearScript();
	uint64_t scriptRevision() const { return _scriptRevision; }
	uint64_t nodeRemovalRevision() const { return _nodeRemovalRevision; }
	ScenePhysics &physics() { return _physics; }
	const ScenePhysics &physics() const { return _physics; }

	class iterator {
	private:
		int _startNodeId = -1;
		int _endNodeId = -1;
		size_t _typeIndex = 0;
		SceneGraphNodeType _filter = SceneGraphNodeType::Max;
		const SceneGraph *_sceneGraph = nullptr;
		SceneGraphNode *_node = nullptr;

		static inline bool typeMatches(SceneGraphNodeType type, SceneGraphNodeType filter) {
			if (type == filter || filter == SceneGraphNodeType::All) {
				return true;
			}
			if (filter == SceneGraphNodeType::AllModels) {
				return type == SceneGraphNodeType::Model || type == SceneGraphNodeType::ModelReference;
			}
			return false;
		}

		void skipToMatch() {
			_node = nullptr;
			if (indexedType(_filter)) {
				const TypeIndex &nodes = _sceneGraph->_nodesByType[(size_t)_filter];
				// A visitor can remove the current node between increments.
				while (_typeIndex > 0 && (_typeIndex > nodes.size() || nodes[_typeIndex - 1]->id() >= _startNodeId)) {
					--_typeIndex;
				}
				while (_typeIndex < nodes.size()) {
					SceneGraphNode *node = nodes[_typeIndex++];
					if (node->id() >= _startNodeId && node->id() < _endNodeId) {
						_startNodeId = node->id();
						_node = node;
						return;
					}
				}
				_startNodeId = _endNodeId;
				return;
			}
			const SceneGraphNodes &nodes = _sceneGraph->nodes();
			while (_startNodeId != _endNodeId) {
				const auto iter = nodes.find(_startNodeId);
				if (iter != nodes.end()) {
					SceneGraphNode &node = iter->value;
					if (typeMatches(node.type(), _filter)) {
						_node = &node;
						return;
					}
				}
				++_startNodeId;
			}
		}

	public:
		constexpr iterator() {
		}

		iterator(int startNodeId, int endNodeId, SceneGraphNodeType filter, const SceneGraph *sceneGraph) :
				_startNodeId(startNodeId), _endNodeId(endNodeId), _filter(filter), _sceneGraph(sceneGraph) {
			skipToMatch();
		}

		inline SceneGraphNode& operator*() const {
			core_assert(_node != nullptr);
			return *_node;
		}

		iterator &operator++() {
			core_assert_msg(_sceneGraph->_nextNodeId == _endNodeId, "Concurrent modification detected!");
			if (_startNodeId != _endNodeId) {
				++_startNodeId;
				skipToMatch();
			}
			return *this;
		}

		inline SceneGraphNode& operator->() const {
			core_assert(_node != nullptr);
			return *_node;
		}

		inline bool operator!=(const iterator& rhs) const {
			return _startNodeId != rhs._startNodeId;
		}

		inline bool operator==(const iterator& rhs) const {
			return _startNodeId == rhs._startNodeId;
		}
	};

	inline auto begin(SceneGraphNodeType filter) {
		return iterator(0, _nextNodeId, filter, this);
	}

	inline auto begin(SceneGraphNodeType filter) const {
		return iterator(0, _nextNodeId, filter, this);
	}

	inline auto end() {
		// O(1) sentinel: operator== only compares _startNodeId. Starting at 0
		// with filter Max used to walk every id looking for a type that never exists.
		return iterator(_nextNodeId, _nextNodeId, SceneGraphNodeType::Max, this);
	}

	inline auto beginAll() const {
		return begin(SceneGraphNodeType::All);
	}

	inline auto beginModel() const {
		return begin(SceneGraphNodeType::Model);
	}

	inline auto beginAllModels() const {
		return begin(SceneGraphNodeType::AllModels);
	}

	inline auto end() const {
		return iterator(_nextNodeId, _nextNodeId, SceneGraphNodeType::Max, this);
	}

	/**
	 * @brief Loops over the locked/groups (model) nodes with the given visitor
	 * @note This is not related to the group node types.
	 * @note The visitor may accept @c int, @c core::UUID / @c const core::UUID&, or @c SceneGraphNode&.
	 *       Preference order is node reference, then UUID, then int (constexpr dispatch).
	 */
	template<class FUNC>
	void foreachGroup(FUNC &&f) {
		auto invoke = [&](SceneGraphNode &node) {
			if constexpr (std::is_invocable_v<FUNC, SceneGraphNode &>) {
				f(node);
			} else if constexpr (std::is_invocable_v<FUNC, const core::UUID &> ||
								std::is_invocable_v<FUNC, core::UUID>) {
				f(node.uuid());
			} else if constexpr (std::is_invocable_v<FUNC, int>) {
				f(node.id());
			} else {
				static_assert(!sizeof(FUNC *),
							  "foreachGroup visitor must accept int, UUID, or SceneGraphNode&");
			}
		};
		const int nodeId = activeNode();
		if (node(nodeId).locked()) {
			// Snapshot ids first so visitors may remove nodes without invalidating the walk.
			core::Buffer<int> lockedNodeIds;
			for (auto entry : _nodes) {
				if (entry->value.locked()) {
					lockedNodeIds.push_back(entry->value.id());
				}
			}
			for (const int lockedNodeId : lockedNodeIds) {
				if (!hasNode(lockedNodeId)) {
					continue;
				}
				invoke(node(lockedNodeId));
			}
		} else {
			invoke(node(nodeId));
		}
	}

	/**
	 * @brief Loops over the child nodes
	 */
	template<class FUNC>
	void visitChildren(int nodeId, bool recursive, FUNC&& f) {
		if (!hasNode(nodeId)) {
			return;
		}
		const SceneGraphNodeChildren childrenCopy = node(nodeId).children();
		for (const core::UUID &childUUID : childrenCopy) {
			SceneGraphNode *child = findNodeByUUID(childUUID);
			if (child != nullptr) {
				f(*child);
				if (recursive) {
					visitChildren(child->id(), recursive, f);
				}
			}
		}
	}

	template<class FUNC>
	void visitChildren(int nodeId, bool recursive, FUNC&& f) const {
		if (!hasNode(nodeId)) {
			return;
		}
		const SceneGraphNode &own = node(nodeId);
		for (const core::UUID &childUUID : own.children()) {
			const SceneGraphNode *child = findNodeByUUID(childUUID);
			if (child == nullptr) {
				continue;
			}
			f(*child);
			if (recursive) {
				visitChildren(child->id(), recursive, f);
			}
		}
	}
};

inline int SceneGraph::activeNode() const {
	return _activeNodeId;
}

inline const core::UUID &SceneGraph::activeNodeUUID() const {
	if (_activeNodeId == InvalidNodeId || !hasNode(_activeNodeId)) {
		return _emptyUUID;
	}
	return node(_activeNodeId).uuid();
}

} // namespace voxel
