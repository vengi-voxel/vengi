/**
 * @file
 */

#pragma once

#include "app/I18NMarkers.h"
#include "core/ArrayLength.h"
#include "core/collection/Buffer.h"
#include "core/collection/DynamicStringMap.h"
#include "scenegraph/SceneGraphTransform.h"

namespace scenegraph {

/**
 * @ingroup SceneGraph
 */
enum class InterpolationType : uint8_t {
	Instant = 0,
	Linear = 1,
	QuadEaseIn = 2,
	QuadEaseOut = 3,
	QuadEaseInOut = 4,
	CubicEaseIn = 5,
	CubicEaseOut = 6,
	CubicEaseInOut = 7,
	CubicBezier = 8,
	CatmullRom = 9,
	Max
};

static constexpr const char *InterpolationTypeStr[]{
	NC_("InterpolationType", "Instant"),	   NC_("InterpolationType", "Linear"),
	NC_("InterpolationType", "QuadEaseIn"),	   NC_("InterpolationType", "QuadEaseOut"),
	NC_("InterpolationType", "QuadEaseInOut"), NC_("InterpolationType", "CubicEaseIn"),
	NC_("InterpolationType", "CubicEaseOut"),  NC_("InterpolationType", "CubicEaseInOut"),
	NC_("InterpolationType", "CubicBezier"),   NC_("InterpolationType", "CatmullRom")};
static_assert(int(scenegraph::InterpolationType::Max) == lengthof(InterpolationTypeStr), "Array sizes don't match Max");

enum class KeyFrameVisibility : uint8_t {
	Inherit,
	Hidden,
	Visible
};

/**
 * @ingroup SceneGraph
 */
class SceneGraphKeyFrame {
private:
	SceneGraphTransform _transform;

public:
	FrameIndex frameIdx = 0;
	InterpolationType interpolation = InterpolationType::Linear;
	// Support this by negation of the quaternions - they are equivalent, but interpolating between
	// ones of different polarity takes the longer path
	// Controls the segment to the next keyframe. The quaternion dot must be <= 0 for the long path.
	bool longRotation = false;
	float ikInfluence = 1.0f;
	KeyFrameVisibility visibility = KeyFrameVisibility::Inherit;
	bool triggerEvent = false;

	inline void setTransform(const SceneGraphTransform &transform) {
		_transform = transform;
	}

	inline SceneGraphTransform &transform() {
		return _transform;
	}

	inline const SceneGraphTransform &transform() const {
		return _transform;
	}
};
using SceneGraphKeyFrames = core::Buffer<SceneGraphKeyFrame, 4>;
using SceneGraphKeyFramesMap = core::DynamicStringMap<SceneGraphKeyFrames, 11, 2>;

}; // namespace scenegraph
