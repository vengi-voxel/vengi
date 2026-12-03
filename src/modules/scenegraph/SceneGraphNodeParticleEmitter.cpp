/**
 * @file
 */
#include "SceneGraphNodeParticleEmitter.h"
#include "SceneGraph.h"
#include "core/Algorithm.h"

namespace scenegraph {

namespace {

constexpr const char *Prefix = "particle.";
constexpr const char *SpriteProperty = "particle.sprite";
constexpr const char *SpriteUUIDProperty = "particle.sprite_uuid";
constexpr const char *Seed = "particle.seed";
constexpr const char *Direction[] = {"particle.direction_x", "particle.direction_y", "particle.direction_z"};

using Param = SceneGraphNodeParticleEmitter::Parameter;

struct ParamValue {
	Param param;
	float value;
};

struct BuiltinPresetDef {
	const char *name;
	const ParamValue *overrides;
	size_t count;
};

constexpr ParamValue BaseDefaults[] = {
	{Param::Count, 32.0f},		  {Param::Speed, 18.0f},		{Param::SpeedVariation, 0.65f},
	{Param::Life, 0.65f},		  {Param::LifeVariation, 0.25f}, {Param::Size, 3.5f},
	{Param::Gravity, 12.0f},	  {Param::Drag, 1.0f},			{Param::Spin, 2.0f},
	{Param::Spread, 360.0f},	  {Param::Radius, 0.2f},		{Param::Distribution, 1.0f},
	{Param::Shape, 0.0f},		  {Param::Blend, 1.0f},			{Param::Emission, 1.2f},
	{Param::Softness, 0.6f},	  {Param::Aspect, 1.0f},		{Param::Red, 1.7f},
	{Param::Green, 0.72f},		  {Param::Blue, 0.12f},			{Param::Alpha, 1.0f},
	{Param::RedMid, 1.0f},		  {Param::GreenMid, 0.25f},		{Param::BlueMid, 0.03f},
	{Param::AlphaMid, 0.8f},	  {Param::RedEnd, 0.15f},		{Param::GreenEnd, 0.09f},
	{Param::BlueEnd, 0.06f},	  {Param::AlphaEnd, 0.0f},		{Param::SizeStart, 0.4f},
	{Param::SizeMid, 1.1f},		  {Param::SizeEnd, 1.8f},		{Param::MidTime, 0.4f},
	{Param::Layers, 0.0f},		  {Param::Auto, 0.0f},			{Param::Rate, 1.0f},
};

constexpr ParamValue ExplosionPreset[] = {
	{Param::Layers, 1.0f},		{Param::Count, 28.0f},	   {Param::Blend, 0.0f},	 {Param::Size, 3.0f},
	{Param::Emission, 0.8f},	{Param::Red, 1.25f},	   {Param::Green, 0.45f},	 {Param::Blue, 0.04f},
	{Param::Alpha, 0.7f},		{Param::RedMid, 0.75f},	   {Param::GreenMid, 0.12f}, {Param::BlueMid, 0.015f},
	{Param::AlphaMid, 0.45f},
};

constexpr ParamValue SmokePreset[] = {
	{Param::Count, 24.0f},		{Param::Speed, 5.0f},	   {Param::Life, 2.2f},		 {Param::Size, 4.0f},
	{Param::Gravity, -1.8f},	{Param::Drag, 1.2f},	   {Param::Shape, 1.0f},	 {Param::Blend, 0.0f},
	{Param::Emission, 0.0f},	{Param::Spread, 70.0f},	   {Param::Spin, 0.5f},		 {Param::Red, 0.20f},
	{Param::Green, 0.22f},		{Param::Blue, 0.25f},	   {Param::Alpha, 0.1f},	 {Param::RedMid, 0.17f},
	{Param::GreenMid, 0.19f},	{Param::BlueMid, 0.21f},   {Param::AlphaMid, 0.6f},	 {Param::RedEnd, 0.25f},
	{Param::GreenEnd, 0.27f},	{Param::BlueEnd, 0.3f},	   {Param::SizeStart, 0.3f}, {Param::SizeMid, 1.3f},
	{Param::SizeEnd, 2.3f},
};

constexpr ParamValue SparksPreset[] = {
	{Param::Count, 24.0f},	   {Param::Speed, 26.0f},	   {Param::Life, 0.8f},		 {Param::Size, 0.14f},
	{Param::Gravity, 24.0f},   {Param::Drag, 0.2f},		   {Param::Shape, 2.0f},	 {Param::Aspect, 6.0f},
	{Param::Red, 3.0f},		   {Param::Green, 1.8f},	   {Param::Blue, 0.6f},		 {Param::RedMid, 2.0f},
	{Param::GreenMid, 0.75f},  {Param::BlueMid, 0.1f},	   {Param::SizeEnd, 0.1f},	 {Param::Emission, 1.5f},
};

constexpr ParamValue ShockwavePreset[] = {
	{Param::Count, 1.0f},	   {Param::Speed, 0.0f},	   {Param::Life, 0.5f},		 {Param::Size, 4.0f},
	{Param::Gravity, 0.0f},	   {Param::Spin, 0.0f},		   {Param::Shape, 3.0f},	 {Param::Radius, 0.0f},
	{Param::SizeStart, 0.2f},  {Param::SizeMid, 2.5f},	   {Param::SizeEnd, 6.0f},	 {Param::AlphaMid, 0.5f},
	{Param::Emission, 0.7f},
};

constexpr ParamValue MuzzlePreset[] = {
	{Param::Count, 4.0f},	   {Param::Speed, 7.0f},	   {Param::Life, 0.1f},		 {Param::Size, 1.2f},
	{Param::Gravity, 0.0f},	   {Param::Shape, 0.0f},	   {Param::Spread, 16.0f},	 {Param::Red, 2.5f},
	{Param::Green, 1.8f},	   {Param::Blue, 0.6f},		   {Param::RedMid, 1.7f},	 {Param::GreenMid, 0.7f},
	{Param::BlueMid, 0.1f},	   {Param::SizeStart, 0.4f},   {Param::SizeMid, 0.8f},	 {Param::SizeEnd, 0.2f},
	{Param::Emission, 1.8f},
};

constexpr ParamValue RailMuzzlePreset[] = {
	{Param::Count, 7.0f},	   {Param::Speed, 10.0f},	   {Param::Life, 0.13f},	 {Param::Size, 0.8f},
	{Param::Gravity, 0.0f},	   {Param::Spread, 8.0f},	   {Param::Shape, 2.0f},	 {Param::Aspect, 4.0f},
	{Param::Red, 0.2f},		   {Param::Green, 1.6f},	   {Param::Blue, 2.5f},		 {Param::RedMid, 0.1f},
	{Param::GreenMid, 0.8f},   {Param::BlueMid, 2.0f},	   {Param::Emission, 1.4f},
};

constexpr ParamValue RocketExhaustPreset[] = {
	{Param::Count, 2.0f},	   {Param::Speed, 3.0f},	   {Param::Life, 0.2f},		 {Param::Size, 0.65f},
	{Param::Gravity, 0.0f},	   {Param::Spread, 18.0f},	   {Param::Shape, 0.0f},	 {Param::Red, 1.8f},
	{Param::Green, 0.6f},	   {Param::Blue, 0.08f},	   {Param::Alpha, 0.5f},	 {Param::RedMid, 1.0f},
	{Param::GreenMid, 0.2f},   {Param::BlueMid, 0.03f},	   {Param::AlphaMid, 0.3f},	 {Param::SizeStart, 0.2f},
	{Param::SizeMid, 0.7f},	   {Param::SizeEnd, 1.2f},	   {Param::Emission, 0.8f},
};

constexpr ParamValue RocketSmokePreset[] = {
	{Param::Count, 1.0f},	   {Param::Speed, 0.7f},	   {Param::Life, 0.9f},		 {Param::Size, 0.75f},
	{Param::Gravity, -0.5f},   {Param::Spread, 360.0f},	   {Param::Shape, 1.0f},	 {Param::Blend, 0.0f},
	{Param::Red, 0.23f},	   {Param::Green, 0.26f},	   {Param::Blue, 0.28f},	 {Param::Alpha, 0.12f},
	{Param::RedMid, 0.19f},	   {Param::GreenMid, 0.22f},   {Param::BlueMid, 0.24f},	 {Param::AlphaMid, 0.28f},
	{Param::RedEnd, 0.25f},	   {Param::GreenEnd, 0.27f},   {Param::BlueEnd, 0.3f},	 {Param::SizeStart, 0.3f},
	{Param::SizeMid, 1.4f},	   {Param::SizeEnd, 2.5f},	   {Param::Emission, 0.0f},
};

constexpr ParamValue ImpactPreset[] = {
	{Param::Count, 9.0f},	   {Param::Speed, 13.0f},	   {Param::Life, 0.35f},	 {Param::Size, 0.3f},
	{Param::Gravity, 18.0f},   {Param::Shape, 2.0f},	   {Param::Aspect, 3.0f},	 {Param::Red, 2.5f},
	{Param::Green, 1.0f},	   {Param::Blue, 0.2f},		   {Param::RedMid, 1.0f},	 {Param::GreenMid, 0.3f},
	{Param::BlueMid, 0.04f},
};

constexpr ParamValue RepairPreset[] = {
	{Param::Count, 6.0f},		{Param::Speed, 4.0f},	   {Param::Life, 0.8f},		 {Param::Size, 0.35f},
	{Param::Gravity, -3.0f},	{Param::Shape, 2.0f},	   {Param::Aspect, 1.0f},	 {Param::Spread, 80.0f},
	{Param::Radius, 3.0f},		{Param::Distribution, 3.0f}, {Param::Drag, 0.2f},	 {Param::Red, 0.2f},
	{Param::Green, 1.4f},		{Param::Blue, 0.8f},	   {Param::RedMid, 0.4f},	 {Param::GreenMid, 2.0f},
	{Param::BlueMid, 1.3f},		{Param::RedEnd, 0.1f},	   {Param::GreenEnd, 0.7f},	 {Param::BlueEnd, 0.3f},
	{Param::SizeStart, 0.3f},	{Param::SizeMid, 1.0f},	   {Param::SizeEnd, 0.1f},
};

constexpr BuiltinPresetDef BuiltinPresets[] = {
	{"explosion",      ExplosionPreset,     lengthof(ExplosionPreset)},
	{"smoke",          SmokePreset,         lengthof(SmokePreset)},
	{"sparks",         SparksPreset,        lengthof(SparksPreset)},
	{"shockwave",      ShockwavePreset,     lengthof(ShockwavePreset)},
	{"muzzle",         MuzzlePreset,        lengthof(MuzzlePreset)},
	{"rail_muzzle",    RailMuzzlePreset,    lengthof(RailMuzzlePreset)},
	{"rocket_exhaust", RocketExhaustPreset, lengthof(RocketExhaustPreset)},
	{"rocket_smoke",   RocketSmokePreset,   lengthof(RocketSmokePreset)},
	{"impact",         ImpactPreset,        lengthof(ImpactPreset)},
	{"repair",         RepairPreset,        lengthof(RepairPreset)},
};

const BuiltinPresetDef *findBuiltinPreset(const core::String &name) {
	for (const BuiltinPresetDef &def : BuiltinPresets) {
		if (name == def.name) {
			return &def;
		}
	}
	return nullptr;
}

} // namespace

const char *const SceneGraphNodeParticleEmitter::Keys[] = {
	"count",
	"speed",
	"speed_variation",
	"life",
	"life_variation",
	"size",
	"gravity",
	"drag",
	"spin",
	"spread",
	"radius",
	"distribution",
	"shape",
	"blend",
	"emission",
	"softness",
	"aspect",
	"r",
	"g",
	"b",
	"a",
	"r_mid",
	"g_mid",
	"b_mid",
	"a_mid",
	"r_end",
	"g_end",
	"b_end",
	"a_end",
	"size_start",
	"size_mid",
	"size_end",
	"mid_time",
	"layers",
	"auto",
	"rate"
};

SceneGraphNodeParticleEmitter::SceneGraphNodeParticleEmitter(const core::UUID &uuid)
	: SceneGraphNode(SceneGraphNodeType::ParticleEmitter, uuid) {
}

const char *SceneGraphNodeParticleEmitter::key(Parameter parameter) {
	if (parameter < Parameter::Count || parameter >= Parameter::Max) {
		return "";
	}
	return Keys[(int)parameter];
}

bool SceneGraphNodeParticleEmitter::hasParameter(Parameter parameter) const {
	if (parameter < Parameter::Count || parameter >= Parameter::Max) {
		return false;
	}
	return !property(Prefix + core::String(Keys[(int)parameter])).empty();
}

float SceneGraphNodeParticleEmitter::parameter(Parameter parameter, float defaultValue) const {
	if (parameter < Parameter::Count || parameter >= Parameter::Max) {
		return defaultValue;
	}
	const core::String &value = property(Prefix + core::String(Keys[(int)parameter]));
	return value.empty() ? defaultValue : value.toFloat();
}

void SceneGraphNodeParticleEmitter::setParameter(Parameter parameter, float value) {
	if (parameter < Parameter::Count || parameter >= Parameter::Max) {
		return;
	}
	setProperty(Prefix + core::String(Keys[(int)parameter]), core::String::format("%.6g", value));
}

core::String SceneGraphNodeParticleEmitter::sprite() const {
	return property(SpriteProperty);
}

bool SceneGraphNodeParticleEmitter::setSprite(const core::String &sprite) {
	return setProperty(SpriteProperty, sprite);
}

core::UUID SceneGraphNodeParticleEmitter::spriteUUID() const {
	return core::UUID(property(SpriteUUIDProperty));
}

bool SceneGraphNodeParticleEmitter::setSpriteUUID(const core::UUID &uuid) {
	return setProperty(SpriteUUIDProperty, uuid.str());
}

const SceneGraphNode *SceneGraphNodeParticleEmitter::spriteSource(const SceneGraph &scene) const {
	const core::UUID uuid = spriteUUID();
	if (!uuid.isValid()) {
		return hasBlobData() ? this : nullptr;
	}
	const SceneGraphNode *node = scene.findNodeByUUID(uuid);
	return node && node->imageDataFormat() && node->hasBlobData() ? node : nullptr;
}

bool SceneGraphNodeParticleEmitter::hasSeed() const {
	return !property(Seed).empty();
}

int SceneGraphNodeParticleEmitter::seed(int defaultValue) const {
	const core::String &value = property(Seed);
	return value.empty() ? defaultValue : value.toInt();
}

void SceneGraphNodeParticleEmitter::setSeed(int seed) {
	setProperty(Seed, core::String::format("%i", seed));
}

math::Vec3f SceneGraphNodeParticleEmitter::direction() const {
	if (property(Direction[0]).empty()) {
		return math::Vec3f(0.0f, 1.0f, 0.0f);
	}
	return math::Vec3f(propertyf(Direction[0]), propertyf(Direction[1]), propertyf(Direction[2]));
}

void SceneGraphNodeParticleEmitter::setDirection(const math::Vec3f &direction) {
	for (int i = 0; i < lengthof(Direction); ++i) {
		setProperty(Direction[i], core::String::format("%.6g", direction[i]));
	}
}

float SceneGraphNodeParticleEmitter::count(float defaultValue) const {
	return parameter(Parameter::Count, defaultValue);
}

void SceneGraphNodeParticleEmitter::setCount(float count) {
	setParameter(Parameter::Count, count);
}

float SceneGraphNodeParticleEmitter::life(float defaultValue) const {
	return parameter(Parameter::Life, defaultValue);
}

void SceneGraphNodeParticleEmitter::setLife(float life) {
	setParameter(Parameter::Life, life);
}

int SceneGraphNodeParticleEmitter::shape(int defaultValue) const {
	return hasParameter(Parameter::Shape) ? (int)parameter(Parameter::Shape) : defaultValue;
}

void SceneGraphNodeParticleEmitter::setShape(int shape) {
	setParameter(Parameter::Shape, (float)shape);
}

bool SceneGraphNodeParticleEmitter::layers() const {
	return (int)parameter(Parameter::Layers) == 1;
}

void SceneGraphNodeParticleEmitter::setLayers(bool enabled) {
	setParameter(Parameter::Layers, enabled ? 1.0f : 0.0f);
}

bool SceneGraphNodeParticleEmitter::autoEmit() const {
	return (int)parameter(Parameter::Auto) == 1;
}

void SceneGraphNodeParticleEmitter::setAutoEmit(bool enabled) {
	setParameter(Parameter::Auto, enabled ? 1.0f : 0.0f);
}

float SceneGraphNodeParticleEmitter::rate(float defaultValue) const {
	return parameter(Parameter::Rate, defaultValue);
}

void SceneGraphNodeParticleEmitter::setRate(float rate) {
	setParameter(Parameter::Rate, rate);
}

float SceneGraphNodeParticleEmitter::Settings::value(Parameter parameter) const {
	const int index = (int)parameter;
	if (index < 0 || index >= (int)Parameter::Max) {
		return 0.0f;
	}
	return _values[index];
}

void SceneGraphNodeParticleEmitter::Settings::setValue(Parameter parameter, float value) {
	const int index = (int)parameter;
	if (index < 0 || index >= (int)Parameter::Max) {
		return;
	}
	_values[index] = value;
}

math::Vec4f SceneGraphNodeParticleEmitter::Settings::color(Parameter redChannel) const {
	const int index = (int)redChannel;
	if (index < 0 || index + 3 >= (int)Parameter::Max) {
		return math::Vec4f(0.0f);
	}
	return math::Vec4f(_values[index], _values[index + 1], _values[index + 2], _values[index + 3]);
}

void SceneGraphNodeParticleEmitter::Settings::setColor(Parameter redChannel, const math::Vec4f &color) {
	const int index = (int)redChannel;
	if (index < 0 || index + 3 >= (int)Parameter::Max) {
		return;
	}
	_values[index] = color.x;
	_values[index + 1] = color.y;
	_values[index + 2] = color.z;
	_values[index + 3] = color.w;
}

SceneGraphNodeProperties SceneGraphNodeParticleEmitter::Settings::properties() const {
	SceneGraphNodeProperties result;
	for (int i = 0; i < (int)Parameter::Max; ++i) {
		result.put(core::String(Prefix) + Keys[i], core::String::format("%.6g", _values[i]));
	}
	result.put(SpriteProperty, sprite);
	result.put(SpriteUUIDProperty, spriteUUID.str());
	result.put(Seed, core::String::format("%i", seed));
	for (int i = 0; i < lengthof(Direction); ++i) {
		result.put(Direction[i], core::String::format("%.6g", direction[i]));
	}
	return result;
}

bool SceneGraphNodeParticleEmitter::Settings::operator==(const Settings &other) const {
	if (sprite != other.sprite || spriteUUID != other.spriteUUID || direction != other.direction || seed != other.seed) {
		return false;
	}
	for (int i = 0; i < (int)Parameter::Max; ++i) {
		if (_values[i] != other._values[i]) {
			return false;
		}
	}
	return true;
}

bool SceneGraphNodeParticleEmitter::builtinPresetSettings(const core::String &name, Settings &out) {
	for (const ParamValue &entry : BaseDefaults) {
		out.setValue(entry.param, entry.value);
	}
	const BuiltinPresetDef *def = findBuiltinPreset(name);
	if (!def) {
		return false;
	}
	for (size_t i = 0; i < def->count; ++i) {
		out.setValue(def->overrides[i].param, def->overrides[i].value);
	}
	return true;
}

SceneGraphNodeParticleEmitter::Settings SceneGraphNodeParticleEmitter::settings() const {
	Settings result;
	for (const ParamValue &entry : BaseDefaults) {
		result.setValue(entry.param, entry.value);
	}
	const core::String &nodeSprite = sprite();
	result.spriteUUID = spriteUUID();
	if (!nodeSprite.empty()) {
		result.sprite = nodeSprite;
	}
	for (int i = 0; i < (int)Parameter::Max; ++i) {
		const Parameter param = (Parameter)i;
		if (hasParameter(param)) {
			result.setValue(param, parameter(param));
		}
	}
	result.seed = seed(1);
	result.direction = direction();
	return result;
}

void SceneGraphNodeParticleEmitter::applySettings(const Settings &settings) {
	addProperties(settings.properties());
}

core::DynamicArray<core::String> SceneGraphNodeParticleEmitter::builtinPresets() {
	core::DynamicArray<core::String> names;
	names.reserve(lengthof(BuiltinPresets));
	for (const BuiltinPresetDef &def : BuiltinPresets) {
		names.push_back(def.name);
	}
	core::sort(names.begin(), names.end(), [](const core::String &a, const core::String &b) {
		return a < b;
	});
	return names;
}

} // namespace scenegraph
