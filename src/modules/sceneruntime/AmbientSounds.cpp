/**
 * @file
 */
#include "AmbientSounds.h"
#include "math/Scalar.h"
#include "scenegraph/SceneGraph.h"
#include "scenegraph/SceneGraphNodeData.h"

namespace scenegraph {

float AmbientSounds::volumeAt(const SceneGraph &graph, const SceneGraphNodeData &audio, FrameIndex frame,
							   const math::Vec3f &listener) {
	const core::String &uuid = audio.property(PropAudioSource);
	const SceneGraphNode *source = uuid.empty() ? &audio : graph.findNodeByUUID(core::UUID(uuid));
	if (!source || !graph.visibleForFrame(*source, frame)) {
		return 0.0f;
	}
	const float range = audio.audioRange();
	if (range == 0.0f) {
		return audio.audioVolume();
	}
	const math::Vec3f origin = graph.transformForFrame(*source, frame).worldTranslation();
	const float distance = math::length(listener - origin);
	float gain = math::clamp(1.0f - distance / range, 0.0f, 1.0f);
	if (audio.property(PropAudioFalloff) == "quadratic") {
		gain *= gain;
	}
	return gain * audio.audioVolume();
}

void AmbientSounds::update(sound::SoundManager &sound, const SceneGraph &graph, FrameIndex frame,
						   const math::Vec3f &listener) {
	for (Voice &voice : _voices) {
		voice.active = false;
	}
	for (auto it = graph.begin(SceneGraphNodeType::Data); it != graph.end(); ++it) {
		const SceneGraphNodeData &audio = toDataNode(*it);
		if (audio.property(PropRole) != "ambient" || !audio.audioDataFormat() || !audio.hasBlobData()) {
			continue;
		}
		const float gain = volumeAt(graph, audio, frame, listener);
		if (!math::isfinite(gain) || gain <= 0.0f) {
			continue;
		}
		Voice *playing = nullptr;
		for (Voice &voice : _voices) {
			if (voice.uuid == audio.uuid() && voice.clip == audio.blobData()) {
				playing = &voice;
				break;
			}
		}
		if (playing) {
			playing->active = sound.setSoundParameters(playing->handle, gain, audio.audioPitch());
		} else if (_voices.size() < 32u) {
			const SceneGraphNodeBlobData &clip = audio.blobData();
			sound::SoundHandle handle = sound.loadSound(clip->data(), clip->size(), true);
			if (sound.playSound(handle, gain, audio.audioPitch(), audio.audioLoop())) {
				_voices.push_back({audio.uuid(), clip, handle, true});
			} else {
				sound.freeSound(handle);
			}
		}
	}
	// Keep completed one-shots registered until the listener leaves their range.
	for (size_t i = _voices.size(); i > 0; --i) {
		if (!_voices[i - 1].active) {
			sound.freeSound(_voices[i - 1].handle);
			_voices.erase(i - 1);
		}
	}
}

void AmbientSounds::stop(sound::SoundManager &sound) {
	for (const Voice &voice : _voices) {
		sound.freeSound(voice.handle);
	}
	_voices.clear();
}

} // namespace scenegraph
