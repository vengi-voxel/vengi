/**
 * @file
 */

#include "CollisionNode.h"
#include "math/Mat4f.h"
#include "math/Vec4f.h"
#include "math/Vec3f.h"
#include "voxel/RawVolume.h"

namespace scenegraph {

CollisionNode::CollisionNode(const voxel::RawVolume *v, const math::Mat4f &m)
	: volume(v), worldToModel(m),
	  absoluteLinear(math::abs(math::Vec3f(m[0])), math::abs(math::Vec3f(m[1])), math::abs(math::Vec3f(m[2]))) {
}

math::Vec3f CollisionNode::calcModelSpace(const math::Vec3f &worldPos) const {
	const math::Mat4f model = worldToModel;
	return math::Vec3f(model * math::Vec4f(worldPos, 1.0f));
}

bool CollisionNode::containsPoint(const math::Vec3f &point) const {
	return volume && volume->region().containsPoint(point);
}

} // namespace scenegraph
