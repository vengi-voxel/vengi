/**
 * @file
 */

#pragma once

#include "SceneGraphNode.h"
#include "core/collection/DynamicArray.h"
#include "math/Vec3f.h"
#include "math/Vec4f.h"

namespace scenegraph {

class SceneGraphNodeData;

class SceneGraphNodeParticleEmitter : public SceneGraphNode {
public:
	SceneGraphNodeParticleEmitter(const core::UUID &uuid = {});

	enum class Parameter : uint8_t {
		Count,
		Speed,
		SpeedVariation,
		Life,
		LifeVariation,
		Size,
		Gravity,
		Drag,
		Spin,
		Spread,
		Radius,
		Distribution,
		Shape,
		Blend,
		Emission,
		Softness,
		Aspect,
		Red,
		Green,
		Blue,
		Alpha,
		RedMid,
		GreenMid,
		BlueMid,
		AlphaMid,
		RedEnd,
		GreenEnd,
		BlueEnd,
		AlphaEnd,
		SizeStart,
		SizeMid,
		SizeEnd,
		MidTime,
		Layers,
		Auto,
		Rate,
		Max
	};
	static const char *key(Parameter parameter);

	/**
	 * @brief Resolved parameter snapshot for simulation, export, and staged UI edits.
	 * @note SceneGraph stores SceneGraphNode by value, so SceneGraphNodeParticleEmitter must keep the exact same size
	 *       as SceneGraphNode. This snapshot holds parsed floats so hot paths avoid per-frame property lookups.
	 */
	struct Settings {
		core::UUID spriteUUID;
		math::Vec3f direction{0, 1, 0};
		int seed = 1;

		float value(Parameter parameter) const {
			return parameter < Parameter::Max ? _values[(int)parameter] : 0.0f;
		}
		void setValue(Parameter parameter, float value);
		math::Vec4f color(Parameter redChannel) const {
			const int index = (int)redChannel;
			if (index + 3 >= (int)Parameter::Max) {
				return math::Vec4f(0.0f);
			}
			return math::Vec4f(_values[index], _values[index + 1], _values[index + 2], _values[index + 3]);
		}
		void setColor(Parameter redChannel, const math::Vec4f &color);
		SceneGraphNodeProperties properties() const;
		bool operator==(const Settings &other) const;

	private:
		float _values[(int)Parameter::Max]{};
	};

	Settings settings() const;
	void applySettings(const Settings &settings);
	bool hasParameter(Parameter parameter) const;
	float parameter(Parameter parameter, float defaultValue = 0.0f) const;
	void setParameter(Parameter parameter, float value);
	core::UUID spriteUUID() const;
	bool setSpriteUUID(const core::UUID &uuid);
	const SceneGraphNodeData *spriteSource(const SceneGraph &scene) const;
	bool hasSeed() const;
	int seed(int defaultValue = 1) const;
	void setSeed(int seed);
	math::Vec3f direction() const;
	void setDirection(const math::Vec3f &direction);
	float count(float defaultValue = 0.0f) const;
	void setCount(float count);
	float life(float defaultValue = 0.0f) const;
	void setLife(float life);
	int shape(int defaultValue = 0) const;
	void setShape(int shape);
	bool layers() const;
	void setLayers(bool enabled);
	bool autoEmit() const;
	void setAutoEmit(bool enabled);
	float rate(float defaultValue = 1.0f) const;
	void setRate(float rate);
	static bool builtinPresetSettings(const core::String &name, Settings &out);
	static core::DynamicArray<core::String> builtinPresets();

private:
	static const char *const Keys[(int)Parameter::Max];
};
static_assert(sizeof(SceneGraphNodeParticleEmitter) == sizeof(SceneGraphNode),
			  "Sizes must match - direct casting is performed");

inline SceneGraphNodeParticleEmitter &toParticleEmitterNode(SceneGraphNode &node) {
	core_assert(node.isParticleEmitterNode());
	return (SceneGraphNodeParticleEmitter &)node;
}

inline const SceneGraphNodeParticleEmitter &toParticleEmitterNode(const SceneGraphNode &node) {
	core_assert(node.isParticleEmitterNode());
	return (const SceneGraphNodeParticleEmitter &)node;
}

} // namespace scenegraph
