/**
 * @file
 */

#pragma once

#include "testcore/TestApp.h"
#include "core/String.h"
#include "core/collection/DynamicArray.h"
#include "math/Octree.h"
#include "math/Random.h"
#include "video/ShapeBuilder.h"
#include "render/ShapeRenderer.h"
#include "math/Vec3i.h"

class TestOctree: public TestApp {
private:
	using Super = TestApp;
	class Wrapper {
	private:
		math::AABB<int> _aabb;
	public:
		Wrapper(const math::Vec3i& pos) :
				_aabb(pos, pos + 1) {
		}
		inline math::AABB<int> aabb() const {
			return _aabb;
		}
	};

	using Tree = math::Octree<Wrapper>;
	using Node = Tree::OctreeNode;

	struct Listener : public Tree::IOctreeListener {
		void onNodeCreated(const Node& parent, const Node& child) const override;
	};

	Listener _listener;

	Tree _octree { math::AABB<int>(math::Vec3i(-1024, 0, -1024), math::Vec3i(1024, 2048, 1024)), 10 };
	mutable video::ShapeBuilder _shapeBuilder;
	render::ShapeRenderer _shapeRenderer;
	math::Random _random;
	bool _dirty = false;
	bool _renderItems = true;
	bool _renderAABBs = true;
	int32_t _aabbMeshes = -1;
	int32_t _itemMeshes = -1;
	int32_t _queryMeshes = -1;

	struct Item {
		math::AABB<int> bounds;
		core::String label;
	};
	core::DynamicArray<Item> _items;
	int _itemIndex = -1;
	Tree::Contents _results;

	math::AABB<int> _queryAABB;
	math::Vec3i _queryMins;
	math::Vec3i _queryMaxs;

	void handleDirtyState();
	void clear();
	void insert();
	void doRender() override;
public:
	TestOctree(const io::FilesystemPtr& filesystem, const core::TimeProviderPtr& timeProvider);

	virtual bool onKeyPress(void *windowHandle, int32_t key, int16_t modifier) override;

	virtual app::AppState onInit() override;
	virtual void onRenderUI() override;
	virtual app::AppState onCleanup() override;
};
