/**
 * @file
 */
#pragma once

#include "core/UUID.h"
#include "core/collection/DynamicArray.h"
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
		bool active;
	};
	core::DynamicArray<Voice> _voices;

public:
	static float volumeAt(const SceneGraph &graph, const SceneGraphNodeData &audio, FrameIndex frame,
						  const math::Vec3f &listener);
	void update(sound::SoundManager &sound, const SceneGraph &graph, FrameIndex frame, const math::Vec3f &listener);
	void stop(sound::SoundManager &sound);
};

} // namespace scenegraph
