/**
 * @file
 */

#include "CollisionNode.h"
#include "math/Mat4f.h"
#include "math/Mat4Ops.h"
#include "math/Vec3f.h"
#include "voxel/RawVolume.h"

namespace scenegraph {

CollisionNode::CollisionNode(const voxel::RawVolume *v, const math::Mat4f &m)
	: volume(v), worldToModel(m),
	  absoluteLinear(math::abs(math::Vec3f(m[0])), math::abs(math::Vec3f(m[1])), math::abs(math::Vec3f(m[2]))),
	  voxelAxes(math::inverse(math::Mat3f(m))), orthogonalAxes(math::hasOrthogonalAxes(voxelAxes)) {
}

bool CollisionNode::containsPoint(const math::Vec3f &point) const {
	return volume && volume->region().containsPoint(point);
}

} // namespace scenegraph
