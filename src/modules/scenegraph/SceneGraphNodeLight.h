/**
 * @file
 */

#pragma once

#include "scenegraph/SceneGraphNode.h"
#include "math/Vec2f.h"

namespace scenegraph {

enum class LightType : uint8_t { Point, Spot, Directional, Max };

class SceneGraphNodeLight : public SceneGraphNode {
public:
	SceneGraphNodeLight() : SceneGraphNode(SceneGraphNodeType::Light) {
	}

	static constexpr float MaxAngularRadius = 90.0f;
	static constexpr const char *TypeProperty = "light_type";
	static constexpr const char *ColorProperty = "light_color";
	static constexpr const char *IntensityProperty = "light_intensity";
	static constexpr const char *RangeProperty = "light_range";
	static constexpr const char *ConeAngleProperty = "light_cone_angle";
	static constexpr const char *InnerConeAngleProperty = "light_inner_cone_angle";
	static constexpr const char *TypeNames[] = {"point", "spot", "directional"};
	static_assert(lengthof(TypeNames) == (int)LightType::Max, "Missing light type name");

	LightType lightType() const;
	void setLightType(LightType type);
	color::RGBA lightColor() const;
	void setLightColor(color::RGBA color);
	float intensity() const;
	void setIntensity(float value);
	/** Range in scene units. Zero means no finite cutoff. */
	float range() const;
	void setRange(float value);
	float coneAngle() const;
	void setConeAngle(float degrees);
	/** Full inner spot angle in degrees. Defaults to 80 percent of the outer angle. */
	float innerConeAngle() const;
	void setInnerConeAngle(float degrees);
	float angularRadius() const;
	void setAngularRadius(float degrees);

	/** World-space angles in degrees, using the direction from the scene toward the light. */
	static math::Quatf orientationForAngles(const math::Vec2f &angles);
	static math::Vec2f anglesForDirection(const math::Vec3f &towardLight);
};
static_assert(sizeof(SceneGraphNodeLight) == sizeof(SceneGraphNode), "Light fields must use node properties");

inline const SceneGraphNodeLight &toLightNode(const SceneGraphNode &node) {
	core_assert(node.isLightNode());
	return (const SceneGraphNodeLight &)node;
}

} // namespace scenegraph
