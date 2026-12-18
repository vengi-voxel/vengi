/**
 * @file
 */

#include "IKConstraint.h"
#include "math/Scalar.h"

namespace scenegraph {

IKConstraint::IKConstraint()
	: rollMin(0.0f), rollMax(math::twoPi), visible(true),
	  anchor(false) {
}

math::Quatf IKConstraint::axisRotation() const {
	if (axis == 0) {
		return math::angleAxis(-math::halfPi, math::Vec3f(0, 0, 1));
	}
	if (axis == 2) {
		return math::angleAxis(math::halfPi, math::Vec3f(1, 0, 0));
	}
	return math::Quatf::identity();
}

} // namespace scenegraph
