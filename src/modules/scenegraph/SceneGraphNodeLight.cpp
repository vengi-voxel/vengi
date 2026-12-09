/**
 * @file
 */

#include "scenegraph/SceneGraphNodeLight.h"
#include "core/StringUtil.h"
#include "math/Scalar.h"
#include "math/QuatOps.h"

namespace scenegraph {

static float lightProperty(const SceneGraphNode &node, const char *key, float fallback, float min, float max) {
	const core::String &property = node.property(key);
	const float value = property.empty() ? fallback : property.toFloat();
	return math::isfinite(value) ? math::clamp(value, min, max) : fallback;
}

LightType SceneGraphNodeLight::lightType() const {
	const core::String &name = property(TypeProperty);
	for (int i = 0; i < lengthof(TypeNames); ++i) {
		if (name == TypeNames[i]) {
			return (LightType)i;
		}
	}
	return LightType::Point;
}

void SceneGraphNodeLight::setLightType(LightType type) {
	core_assert((int)type < (int)LightType::Max);
	setProperty(TypeProperty, TypeNames[(int)type]);
}

color::RGBA SceneGraphNodeLight::lightColor() const {
	const core::String &value = property(ColorProperty);
	return value.empty() ? color::RGBA(255, 255, 255) : color::RGBA((uint32_t)core::string::toLong(value));
}

void SceneGraphNodeLight::setLightColor(color::RGBA color) {
	setProperty(ColorProperty, color.rgba);
}

float SceneGraphNodeLight::intensity() const {
	return lightProperty(*this, IntensityProperty, lightType() == LightType::Directional ? 1.0f : 64.0f, 0.0f, 1000000.0f);
}

void SceneGraphNodeLight::setIntensity(float value) {
	setProperty(IntensityProperty, value);
}

float SceneGraphNodeLight::range() const {
	return lightProperty(*this, RangeProperty, 32.0f, 0.0f, 1000000.0f);
}

void SceneGraphNodeLight::setRange(float value) {
	setProperty(RangeProperty, value);
}

float SceneGraphNodeLight::coneAngle() const {
	return lightProperty(*this, ConeAngleProperty, 50.0f, 0.01f, 180.0f);
}

void SceneGraphNodeLight::setConeAngle(float degrees) {
	setProperty(ConeAngleProperty, degrees);
}

float SceneGraphNodeLight::innerConeAngle() const {
	const float outer = coneAngle();
	return lightProperty(*this, InnerConeAngleProperty, outer * 0.8f, 0.0f, outer);
}

void SceneGraphNodeLight::setInnerConeAngle(float degrees) {
	setProperty(InnerConeAngleProperty, degrees);
}

float SceneGraphNodeLight::angularRadius() const {
	return lightProperty(*this, PropSunArea, 0.0f, 0.0f, MaxAngularRadius);
}

void SceneGraphNodeLight::setAngularRadius(float degrees) {
	setProperty(PropSunArea, degrees);
}

math::Quatf SceneGraphNodeLight::orientationForAngles(const math::Vec2f &angles) {
	const float azimuth = math::radians(90.0f - angles.y);
	const float elevation = math::radians(-angles.x);
	return math::angleAxis(azimuth, math::Vec3f(0, 1, 0)) *
		   math::angleAxis(elevation, math::Vec3f(1, 0, 0));
}

math::Vec2f SceneGraphNodeLight::anglesForDirection(const math::Vec3f &towardLight) {
	const float horizontal = math::length(math::Vec2f(towardLight.x, towardLight.z));
	const float elevation = math::degrees(math::atan(towardLight.y, horizontal));
	const float azimuth = horizontal > 1e-6f ? math::degrees(math::atan(towardLight.z, towardLight.x)) : 0.0f;
	return {elevation, azimuth < 0.0f ? azimuth + 360.0f : azimuth};
}

} // namespace scenegraph
