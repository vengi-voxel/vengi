/**
 * @file
 */
#pragma once

#include "core/UUID.h"
#include "core/collection/DynamicArray.h"
#include "core/collection/Vector.h"
#include "math/Vec3f.h"
#include "scenegraph/SceneGraphAnimation.h"
#include "scenegraph/SceneGraphNodeBlob.h"
#include "sound/SoundManager.h"

namespace scenegraph {

class SceneGraph;
class SceneGraphNodeData;

class AmbientSounds {
private:
	struct Voice {
		core::UUID uuid;
		SceneGraphNodeBlobData clip;
		sound::SoundHandle handle;
		core::String channel;
	};
	core::DynamicArray<Voice> _voices;

public:
	struct Source {
		const SceneGraphNodeData *node;
		float gain;
	};
	using Sources = core::Vector<Source, 32>;
	static Sources selectSources(const SceneGraph &graph, FrameIndex frame, const math::Vec3f &listener);
	static float volumeAt(const SceneGraph &graph, const SceneGraphNodeData &audio, FrameIndex frame,
						  const math::Vec3f &listener);
	void update(sound::SoundManager &sound, const SceneGraph &graph, FrameIndex frame, const math::Vec3f &listener);
	void stop(sound::SoundManager &sound);
};

} // namespace scenegraph
