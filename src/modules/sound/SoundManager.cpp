/**
 * @file
 */

#include "SoundManager.h"
#include "SoundConfig.h"
#include "app/I18N.h"
#include "core/Log.h"
#include "core/StringUtil.h"
#include "core/Var.h"
#include <SDL3/SDL.h>
#define STB_VORBIS_HEADER_ONLY
#define STB_VORBIS_NO_STDIO
#include "external/stb_vorbis.c"

#if defined(__ANDROID__)
#include <SDL3/SDL_system.h>
#include <errno.h>
#include <string.h>
#include <unistd.h>
#endif

namespace sound {

/**
 * @brief Internal data for a loaded sound. The opaque SoundHandle points to one of these.
 */
struct SoundData {
	SDL_AudioSpec spec;
	uint8_t *buffer = nullptr;
	uint32_t length = 0;
	SDL_AudioStream *stream = nullptr;
	bool sceneAudio = false;
	bool looping = false;
	core::String channel;
};

SoundManager::~SoundManager() {
	shutdown();
}

void SoundManager::construct() {
	const core::VarDef soundEnabled(cfg::SoundEnabled, true, N_("Sound enabled"), N_("Enable or disable sound playback"));
	core::Var::registerVar(soundEnabled);
	const core::VarDef soundVolume(cfg::SoundVolume, 100, 0, 100, N_("Sound volume"), N_("Sound volume in percent (0-100)"));
	core::Var::registerVar(soundVolume);
}

bool SoundManager::ensureDevice() {
	if (_initialized) {
		return true;
	}
	if (!_enabled->boolVal()) {
		return false;
	}
	if (!SDL_InitSubSystem(SDL_INIT_AUDIO)) {
		Log::warn("Failed to initialize SDL audio subsystem: %s", SDL_GetError());
		return false;
	}
	_initialized = true;

	// Recreate audio streams for any previously loaded sounds
	for (SoundData *data : _sounds) {
		if (data->stream == nullptr && data->buffer != nullptr) {
			data->stream = openSoundStream(*data);
			if (data->stream == nullptr) {
				Log::warn("Failed to recreate audio stream: %s", SDL_GetError());
			}
		}
	}
	if (_capturingScene && !openSceneCapture()) {
		Log::warn("Failed to resume scene audio capture: %s", SDL_GetError());
	}

	return true;
}

void SoundManager::closeDevice() {
	// Destroy all audio streams before tearing down the subsystem
	for (SoundData *data : _sounds) {
		if (data->stream != nullptr) {
			SDL_DestroyAudioStream(data->stream);
			data->stream = nullptr;
			data->looping = false;
		}
	}
	if (_sceneDevice != 0) {
		SDL_CloseAudioDevice(_sceneDevice);
		_sceneDevice = 0;
	}
	if (_sceneCapture) {
		SDL_DestroyAudioStream(_sceneCapture);
		_sceneCapture = nullptr;
	}
	if (_initialized) {
		SDL_QuitSubSystem(SDL_INIT_AUDIO);
		_initialized = false;
	}
}

bool SoundManager::init() {
	_enabled = core::getVar(cfg::SoundEnabled);
	_volume = core::getVar(cfg::SoundVolume);

	if (!_enabled->boolVal()) {
		Log::info("Sound is disabled");
		return true;
	}

	return ensureDevice();
}

void SoundManager::update(double /*nowSeconds*/) {
	if (_enabled->isDirty()) {
		_enabled->markClean();
		if (_enabled->boolVal()) {
			ensureDevice();
		} else {
			closeDevice();
		}
	}
	if (_volume->isDirty()) {
		_volume->markClean();
	}
}

void SoundManager::shutdown() {
	// Free all tracked sounds before closing the device
	for (SoundData *data : _sounds) {
		if (data->stream != nullptr) {
			SDL_DestroyAudioStream(data->stream);
		}
		if (data->buffer != nullptr) {
			SDL_free(data->buffer);
		}
		delete data;
	}
	_sounds.clear();
	_capturingScene = false;
	closeDevice();
}

bool SoundManager::ensureSceneDevice() {
	if (_sceneDevice == 0) {
		_sceneDevice = SDL_OpenAudioDevice(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, nullptr);
	}
	return _sceneDevice != 0;
}

static void SDLCALL captureSceneMix(void *userdata, const SDL_AudioSpec *spec, float *pcm, int size) {
	SDL_AudioStream *stream = (SDL_AudioStream *)userdata;
	// Bound the queue if the viewport stops consuming audio.
	constexpr int audioBytesPerSecond =
		SoundManager::SceneCaptureRate * SoundManager::SceneCaptureChannels * sizeof(int16_t);
	if (SDL_GetAudioStreamAvailable(stream) >= audioBytesPerSecond) {
		return;
	}
	if (SDL_SetAudioStreamFormat(stream, spec, nullptr)) {
		SDL_PutAudioStreamData(stream, pcm, size);
	}
}

bool SoundManager::openSceneCapture() {
	SDL_AudioSpec source;
	if (!ensureSceneDevice() || !SDL_GetAudioDeviceFormat(_sceneDevice, &source, nullptr)) {
		return false;
	}
	source.format = SDL_AUDIO_F32;
	const SDL_AudioSpec target{SDL_AUDIO_S16LE, SceneCaptureChannels, SceneCaptureRate};
	_sceneCapture = SDL_CreateAudioStream(&source, &target);
	if (!_sceneCapture) {
		return false;
	}
	if (!SDL_SetAudioPostmixCallback(_sceneDevice, captureSceneMix, _sceneCapture)) {
		SDL_DestroyAudioStream(_sceneCapture);
		_sceneCapture = nullptr;
		return false;
	}
	return true;
}

bool SoundManager::startSceneCapture() {
	if (_capturingScene) {
		return false;
	}
	if (_initialized && !openSceneCapture()) {
		Log::warn("Failed to start scene audio capture: %s", SDL_GetError());
		return false;
	}
	_capturingScene = true;
	return true;
}

int SoundManager::readSceneCapture(uint8_t *pcm, int size) {
	return _sceneCapture ? SDL_GetAudioStreamData(_sceneCapture, pcm, size) : 0;
}

void SoundManager::stopSceneCapture() {
	_capturingScene = false;
	if (_sceneCapture) {
		SDL_SetAudioPostmixCallback(_sceneDevice, nullptr, nullptr);
		SDL_DestroyAudioStream(_sceneCapture);
		_sceneCapture = nullptr;
	}
}

SoundHandle SoundManager::loadSound(const core::String &path) {
	if (!_enabled->boolVal()) {
		Log::debug("Sound is disabled, sound %s is not loaded", path.c_str());
		return nullptr;
	}
	if (!ensureDevice()) {
		Log::warn("Sound device not available");
		return nullptr;
	}

	SoundData *data = new SoundData();

	core::String fullPath = path;
#if defined(__ANDROID__)
	if (SDL_GetAndroidJNIEnv() == nullptr) {
		if (core::string::startsWith(fullPath, "assets://")) {
			fullPath.erase(0, 9);
			while (!fullPath.empty() && fullPath[0] == '/') {
				fullPath.erase(0);
			}
		}
		if (!fullPath.empty() && !core::string::isAbsolutePath(fullPath) && !core::string::startsWith(fullPath, "content://")) {
			char cwd[4096];
			if (getcwd(cwd, sizeof(cwd)) == nullptr) {
				Log::warn("Failed to load WAV file '%s': %s", path.c_str(), strerror(errno));
				delete data;
				return nullptr;
			}
			fullPath = core::string::path(cwd, fullPath);
		}
		if (!core::string::isAbsolutePath(fullPath)) {
			errno = EINVAL;
		}
		if (!core::string::isAbsolutePath(fullPath) || access(fullPath.c_str(), R_OK) != 0) {
			Log::warn("Failed to load WAV file '%s': %s", path.c_str(), strerror(errno));
			delete data;
			return nullptr;
		}
	}
#endif
	if (!SDL_LoadWAV(fullPath.c_str(), &data->spec, &data->buffer, &data->length)) {
		Log::warn("Failed to load WAV file '%s': %s", fullPath.c_str(), SDL_GetError());
		delete data;
		return nullptr;
	}

	const auto handle = registerSound(data);
	if (handle)
		Log::debug("Loaded sound: %s (%u bytes)", path.c_str(), data->length);
	return handle;
}

static bool decodeVorbis(SoundData &data, const uint8_t *bytes, int size) {
	stb_vorbis *decoder = stb_vorbis_open_memory(bytes, size, nullptr, nullptr);
	if (decoder == nullptr) {
		return false;
	}
	const stb_vorbis_info info = stb_vorbis_get_info(decoder);
	const unsigned int frames = stb_vorbis_stream_length_in_samples(decoder);
	constexpr unsigned int maxSamples = 8 * 1024 * 1024;
	if (info.channels < 1 || info.channels > 2 || info.sample_rate == 0 || info.sample_rate > 192000 ||
		frames == 0 || frames > maxSamples / info.channels) {
		stb_vorbis_close(decoder);
		return false;
	}
	const int samples = (int)frames * info.channels;
	data.buffer = (uint8_t *)SDL_malloc(samples * sizeof(int16_t));
	if (data.buffer == nullptr) {
		stb_vorbis_close(decoder);
		return false;
	}
	const int decodedFrames = stb_vorbis_get_samples_short_interleaved(decoder, info.channels,
																	 (short *)data.buffer, samples);
	const int error = stb_vorbis_get_error(decoder);
	stb_vorbis_close(decoder);
	if (decodedFrames != (int)frames || error != VORBIS__no_error) {
		SDL_free(data.buffer);
		data.buffer = nullptr;
		return false;
	}
	data.spec = {SDL_AUDIO_S16, info.channels, (int)info.sample_rate};
	data.length = samples * sizeof(int16_t);
	return true;
}

static bool decodeEmbeddedSound(const void *bytes, size_t size, SoundData &data) {
	if (!bytes || size < 4 || size > 8 * 1024 * 1024) {
		return false;
	}
	bool loaded;
	if (SDL_memcmp(bytes, "OggS", 4) == 0) {
		loaded = decodeVorbis(data, (const uint8_t *)bytes, (int)size);
	} else {
		SDL_IOStream *stream = SDL_IOFromConstMem(bytes, size);
		loaded = stream && SDL_LoadWAV_IO(stream, true, &data.spec, &data.buffer, &data.length);
	}
	if (!loaded || data.spec.channels <= 0 || data.spec.freq <= 0 ||
		data.length == 0 || data.length > 16 * 1024 * 1024) {
		SDL_free(data.buffer);
		data.buffer = nullptr;
		return false;
	}
	return true;
}

bool buildWaveform(const void *bytes, size_t size, Waveform &waveform) {
	waveform = {};
	SoundData data;
	if (!decodeEmbeddedSound(bytes, size, data)) {
		return false;
	}
	const SDL_AudioSpec format = {SDL_AUDIO_F32, SDL_min(data.spec.channels, 2), data.spec.freq};
	uint8_t *pcm = nullptr;
	int length = 0;
	const bool converted = SDL_ConvertAudioSamples(&data.spec, data.buffer, (int)data.length, &format, &pcm, &length);
	SDL_free(data.buffer);
	if (!converted) {
		return false;
	}
	const int frames = length / (format.channels * (int)sizeof(float));
	if (frames == 0) {
		SDL_free(pcm);
		return false;
	}
	const float *samples = (const float *)pcm;
	const int bins = SDL_min(frames, 512);
	for (int channel = 0; channel < format.channels; ++channel) {
		auto &peaks = waveform.channels[channel];
		peaks.resize(bins);
		for (int bin = 0; bin < bins; ++bin) {
			WaveformPeak &peak = peaks[bin];
			peak = {1.0f, -1.0f};
			const int first = (int)((int64_t)bin * frames / bins);
			const int end = (int)((int64_t)(bin + 1) * frames / bins);
			for (int frame = first; frame < end; ++frame) {
				const float sample = samples[frame * format.channels + channel];
				const float amplitude = SDL_isnanf(sample) ? 0.0f : SDL_clamp(sample, -1.0f, 1.0f);
				peak.minimum = SDL_min(peak.minimum, amplitude);
				peak.maximum = SDL_max(peak.maximum, amplitude);
			}
		}
	}
	SDL_free(pcm);
	waveform.channelCount = format.channels;
	waveform.sampleRate = format.freq;
	waveform.duration = (double)frames / format.freq;
	return true;
}

SoundHandle SoundManager::loadSound(const void *bytes, size_t size, bool sceneAudio) {
	if (!_enabled->boolVal()) {
		return nullptr;
	}
	SoundData *data = new SoundData();
	data->sceneAudio = sceneAudio;
	if (!decodeEmbeddedSound(bytes, size, *data) || !ensureDevice()) {
		SDL_free(data->buffer);
		delete data;
		return nullptr;
	}
	return registerSound(data);
}

SDL_AudioStream *SoundManager::openSoundStream(const SoundData &data) {
	if (!data.sceneAudio) {
		return SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &data.spec, nullptr, nullptr);
	}
	if (!ensureSceneDevice()) {
		return nullptr;
	}
	SDL_AudioStream *stream = SDL_CreateAudioStream(&data.spec, nullptr);
	if (stream && !SDL_BindAudioStream(_sceneDevice, stream)) {
		SDL_DestroyAudioStream(stream);
		return nullptr;
	}
	return stream;
}

SoundHandle SoundManager::registerSound(SoundData *data) {
	data->stream = openSoundStream(*data);
	if (data->stream == nullptr) {
		Log::warn("Failed to open audio device stream: %s", SDL_GetError());
		SDL_free(data->buffer);
		delete data;
		return nullptr;
	}

	_sounds.push_back(data);
	return (SoundHandle)data;
}

void SoundManager::freeSound(SoundHandle handle) {
	if (handle == nullptr) {
		return;
	}
	SoundData *data = (SoundData *)handle;

	// Remove from tracking list
	for (size_t i = 0; i < _sounds.size(); ++i) {
		if (_sounds[i] == data) {
			_sounds.erase(i);
			break;
		}
	}

	if (data->stream != nullptr) {
		SDL_DestroyAudioStream(data->stream);
	}
	if (data->buffer != nullptr) {
		SDL_free(data->buffer);
	}
	delete data;
}

static void SDLCALL queueLoop(void *userData, SDL_AudioStream *stream, int additional, int) {
	const SoundData &data = *(const SoundData *)userData;
	for (; additional > 0; additional -= (int)data.length) {
		if (!SDL_PutAudioStreamData(stream, data.buffer, (int)data.length)) {
			break;
		}
	}
}

bool SoundManager::setSoundParameters(SoundHandle handle, float volume, float pitch) {
	const SoundData *data = (const SoundData *)handle;
	return data && data->stream && SDL_SetAudioStreamGain(data->stream, volume * _volume->intVal() / 100.0f) &&
		   SDL_SetAudioStreamFrequencyRatio(data->stream, pitch);
}

bool SoundManager::isChannelPlaying(const core::String &channel) const {
	if (!channel.empty()) {
		for (SoundData *data : _sounds) {
			if (data->channel == channel && isSoundPlaying(data)) {
				return true;
			}
		}
	}
	return false;
}

static bool queueFrom(SoundData *data, float position) {
	if (!(position >= 0.0f && position < 1.0f)) {
		return false;
	}
	const uint32_t frameSize = SDL_AUDIO_FRAMESIZE(data->spec);
	if (frameSize == 0 || data->length < frameSize) {
		return false;
	}
	const uint32_t offset = (uint32_t)((double)position * (data->length / frameSize)) * frameSize;
	SDL_AudioStream *stream = data->stream;
	SDL_LockAudioStream(stream);
	SDL_SetAudioStreamGetCallback(stream, nullptr, nullptr);
	SDL_ClearAudioStream(stream);
	const bool queued = SDL_PutAudioStreamData(stream, data->buffer + offset, (int)(data->length - offset)) &&
						(data->looping ? SDL_SetAudioStreamGetCallback(stream, queueLoop, data) : SDL_FlushAudioStream(stream));
	SDL_UnlockAudioStream(stream);
	return queued;
}

bool SoundManager::playSound(SoundHandle handle, float volume, float pitch, bool loop, const core::String &channel) {
	if (!handle || !_initialized || !_enabled->boolVal() || isChannelPlaying(channel)) {
		return false;
	}
	SoundData *data = (SoundData *)handle;
	SDL_AudioStream *stream = data->stream;
	if (!stream || data->length == 0) {
		return false;
	}
	data->looping = loop;
	if (!setSoundParameters(handle, volume, pitch) || !queueFrom(data, 0.0f) || !SDL_ResumeAudioStreamDevice(stream)) {
		stopSound(handle);
		return false;
	}
	data->channel = channel;
	return true;
}

float SoundManager::playbackPosition(SoundHandle handle) const {
	const SoundData *data = (const SoundData *)handle;
	if (!data || !data->stream || data->length == 0) {
		return -1.0f;
	}
	const int queued = SDL_GetAudioStreamQueued(data->stream);
	if (queued < 0) {
		return -1.0f;
	}
	if (queued == 0 && !data->looping) {
		return 1.0f;
	}
	const uint32_t remaining = (uint32_t)queued % data->length;
	return remaining == 0 ? 0.0f : 1.0f - (float)remaining / (float)data->length;
}

bool SoundManager::seekSound(SoundHandle handle, float position) {
	return isSoundPlaying(handle) && queueFrom((SoundData *)handle, position);
}

bool SoundManager::isSoundPlaying(SoundHandle handle) const {
	const SoundData *data = (const SoundData *)handle;
	return data && data->stream && (data->looping || SDL_GetAudioStreamQueued(data->stream) > 0);
}

void SoundManager::stopSound(SoundHandle handle) {
	SoundData *data = (SoundData *)handle;
	if (data && data->stream) {
		data->looping = false;
		SDL_LockAudioStream(data->stream);
		SDL_SetAudioStreamGetCallback(data->stream, nullptr, nullptr);
		SDL_ClearAudioStream(data->stream);
		SDL_UnlockAudioStream(data->stream);
	}
}

} // namespace sound
