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

AmbientSounds::Sources AmbientSounds::selectSources(const SceneGraph &graph, FrameIndex frame,
													const math::Vec3f &listener) {
	Sources sources;
	for (auto it = graph.begin(SceneGraphNodeType::Data); it != graph.end(); ++it) {
		const SceneGraphNodeData &audio = toDataNode(*it);
		if (audio.property(PropRole) != "ambient" || !audio.audioDataFormat() || !audio.hasBlobData()) {
			continue;
		}
		const float gain = volumeAt(graph, audio, frame, listener);
		if (!math::isfinite(gain) || gain <= 0.0f) {
			continue;
		}
		const core::String &channel = audio.property(PropAudioChannel);
		Source *selected = nullptr;
		if (!channel.empty()) {
			for (Source &source : sources) {
				if (source.node->property(PropAudioChannel) == channel) {
					selected = &source;
					break;
				}
			}
		}
		if (!selected) {
			sources.push_back({&audio, gain});
		} else if (gain > selected->gain) {
			*selected = {&audio, gain};
		}
	}
	return sources;
}

void AmbientSounds::update(sound::SoundManager &sound, const SceneGraph &graph, FrameIndex frame,
						   const math::Vec3f &listener) {
	Sources sources = selectSources(graph, frame, listener);
	// Release displaced voices before starting their replacements on the same channel.
	for (size_t i = _voices.size(); i > 0; --i) {
		const Voice &voice = _voices[i - 1];
		bool keep = false;
		for (Source &source : sources) {
			const SceneGraphNodeData *audio = source.node;
			if (audio && voice.uuid == audio->uuid() && voice.clip == audio->blobData() &&
				voice.channel == audio->property(PropAudioChannel)) {
				keep = sound.setSoundParameters(voice.handle, source.gain, audio->audioPitch());
				source.node = nullptr;
				break;
			}
		}
		if (!keep) {
			sound.freeSound(voice.handle);
			_voices.erase(i - 1);
		}
	}
	for (const Source &source : sources) {
		if (!source.node) {
			continue;
		}
		const SceneGraphNodeData &audio = *source.node;
		const core::String &channel = audio.property(PropAudioChannel);
		if (sound.isChannelPlaying(channel)) {
			continue;
		}
		const SceneGraphNodeBlobData &clip = audio.blobData();
		sound::SoundHandle handle = sound.loadSound(clip->data(), clip->size(), true);
		if (sound.playSound(handle, source.gain, audio.audioPitch(), audio.audioLoop(), channel)) {
			_voices.push_back({audio.uuid(), clip, handle, channel});
		} else {
			sound.freeSound(handle);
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
