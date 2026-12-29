/**
 * @file
 */

#include "ParticleSystem.h"
#include "scenegraph/SceneGraphNodeData.h"
#include "io/FormatDescription.h"
#include "math/Easing.h"
#include "math/Scalar.h"
#include "app/I18N.h"

namespace particle {

using scenegraph::SceneGraphNodeParticleEmitter;
using Param = SceneGraphNodeParticleEmitter::Parameter;

namespace {

constexpr size_t MaxParticles = 8192;
constexpr size_t MaxLiveParticles = 4096;

Shape particleShape(const SceneGraphNodeParticleEmitter::Settings &settings) {
	const float value = settings.value(Param::Shape);
	return math::isfinite(value) ? (Shape)(int)math::clamp(value, 0.0f, (float)Shape::Voxel) : Shape::Max;
}

math::Vec3f safeNormalize(const math::Vec3f &v) {
	const float len = math::max(0.00001f, math::length(v));
	return v / len;
}

} // namespace

float ParticleSystem::nextRandom() {
	_seed = (_seed * 48271) % 2147483647;
	if (_seed <= 0) {
		_seed = 1;
	}
	return (float)((double)_seed / 2147483647.0);
}

image::ImagePtr ParticleSystem::loadSprite(const core::String &name, const scenegraph::BlobData &bytes) {
	if (bytes.empty() || bytes.size() > MaxSpriteBytes) {
		return {};
	}
	return image::loadImageLimited(name, bytes.data(), (int)bytes.size(), image::MaxEmbeddedImageDimension);
}

bool ParticleSystem::spriteResourcesChanged() const {
	for (const auto *entry : _sprites) {
		const SpriteResource &cached = entry->value;
		const scenegraph::SceneGraphNodeData *node = scenegraph::toDataNode(_resources->findNodeByUUID(entry->key));
		const io::FormatDescription *format = node ? node->imageDataFormat() : nullptr;
		if (cached.format != format || (format && cached.blob != node->blobData())) {
			return true;
		}
	}
	return false;
}

image::ImagePtr ParticleSystem::sprite(const core::UUID &dataUUID) {
	if (!dataUUID.isValid()) {
		return {};
	}
	const scenegraph::SceneGraphNodeData *node = scenegraph::toDataNode(_resources->findNodeByUUID(dataUUID));
	const io::FormatDescription *format = node ? node->imageDataFormat() : nullptr;
	const scenegraph::SceneGraphNodeBlobData data = format ? node->blobData() : nullptr;
	const auto entry = _sprites.find(dataUUID);
	if (entry != _sprites.end() && entry->value.blob == data && entry->value.format == format) {
		return entry->value.image;
	}
	if (entry == _sprites.end() && _sprites.size() >= MaxSprites) {
		return {};
	}
	image::ImagePtr image;
	if (data) {
		image = loadSprite("sprite" + format->mainExtension(true), *data.get());
	}
	_sprites.put(dataUUID, {data, format, image});
	return image;
}

bool ParticleSystem::burst(const SceneGraphNodeParticleEmitter::Settings &settings, const math::Vec3f &position,
						   const math::Vec3f &direction, bool allowLayers, const image::ImagePtr &sprite) {
	const Shape shape = particleShape(settings);
	const int blendInt = (int)math::floor(math::clamp(settings.value(Param::Blend), 0.0f, 4.0f));
	if (shape >= Shape::Max || blendInt < 0 || blendInt >= (int)Blend::Max) {
		_error = _("Invalid particle geometry or blend mode");
		return false;
	}
	const core::SharedPtr<ParticleSpec> spec = core::make_shared<ParticleSpec>();
	// Clamp the shared snapshot once per burst.
	spec->settings = settings;
	spec->settings.setValue(Param::Gravity, math::clamp(settings.value(Param::Gravity), -100.0f, 100.0f));
	spec->settings.setValue(Param::MidTime, math::clamp(settings.value(Param::MidTime), 0.05f, 0.95f));
	spec->settings.setValue(Param::Aspect, math::clamp(settings.value(Param::Aspect), 0.05f, 20.0f));
	spec->settings.setValue(Param::Emission, math::clamp(settings.value(Param::Emission), 0.0f, 8.0f));
	spec->settings.setValue(Param::Softness, math::clamp(settings.value(Param::Softness), 0.0f, 8.0f));
	spec->stepDrag = expf(-math::clamp(settings.value(Param::Drag), 0.0f, 20.0f) * (float)FixedTimeStep);
	spec->shape = shape;
	spec->blend = (Blend)blendInt;
	spec->sprite = sprite;

	const math::Vec3f d = safeNormalize(direction);
	math::Vec3f right(d.z, 0.0f, -d.x);
	if (math::abs(d.y) > 0.99f) {
		right = math::Vec3f(1.0f, 0.0f, 0.0f);
	}
	right = safeNormalize(right);
	const math::Vec3f up = math::cross(d, right);
	const float cone = math::cos(math::radians(math::clamp(settings.value(Param::Spread), 0.0f, 360.0f) * 0.5f));
	const int count = (int)math::floor(math::clamp(settings.value(Param::Count), 0.0f, 1024.0f));
	const float baseSpeed = math::clamp(settings.value(Param::Speed), 0.0f, 200.0f);
	const float speedVar = math::clamp(settings.value(Param::SpeedVariation), 0.0f, 1.0f);
	const float baseLife = math::clamp(settings.value(Param::Life), 0.02f, MaxLifetime);
	const float lifeVar = math::clamp(settings.value(Param::LifeVariation), 0.0f, 0.9f);
	const float baseSize = math::clamp(settings.value(Param::Size), 0.02f, 32.0f);
	const float baseSpin = math::clamp(settings.value(Param::Spin), -20.0f, 20.0f);
	const float radius = math::clamp(settings.value(Param::Radius), 0.0f, 64.0f);
	const int distribution = (int)math::floor(settings.value(Param::Distribution) + 0.5f);

	const size_t needed = core_min(MaxLiveParticles, _live.size() + (size_t)count);
	if (needed > _live.capacity()) {
		_live.reserve(core_min(MaxLiveParticles, core_max(needed, _live.capacity() * 2)));
	}
	for (int i = 0; i < count; ++i) {
		if (_live.size() >= MaxLiveParticles) {
			break;
		}
		const float angle = nextRandom() * 2.0f * math::pi;
		const float along = cone + (1.0f - cone) * nextRandom();
		const float across = math::sqrt(math::max(0.0f, 1.0f - along * along));
		const float cosAngle = math::cos(angle);
		const float sinAngle = math::sin(angle);
		const math::Vec3f velDir = d * along + (right * cosAngle + up * sinAngle) * across;
		const float speed = baseSpeed * (1.0f - speedVar * nextRandom());

		math::Vec3f offset(0.0f);
		if (distribution == 1) {
			const float r = radius * math::pow(nextRandom(), 1.0f / 3.0f);
			offset = velDir * r;
		} else if (distribution == 2) {
			const float rx = (nextRandom() * 2.0f - 1.0f) * radius;
			const float ry = (nextRandom() * 2.0f - 1.0f) * radius;
			const float rz = (nextRandom() * 2.0f - 1.0f) * radius;
			offset = math::Vec3f(rx, ry, rz);
		} else if (distribution == 3) {
			const float r = radius * math::sqrt(nextRandom());
			offset = (right * cosAngle + up * sinAngle) * r;
		}

		const float lifeRand = nextRandom();
		const float sizeRand = nextRandom();
		const float rotRand = nextRandom();
		const float spinRand = nextRandom();
		const float seedRand = nextRandom();

		LiveParticle p;
		p.position = position + offset;
		p.velocity = velDir * speed;
		p.age = 0.0f;
		p.life = baseLife * (1.0f - lifeVar * lifeRand);
		p.size = baseSize * (0.65f + sizeRand * 0.35f);
		p.rotation = shape == Shape::Voxel ? 0.0f : rotRand * 2.0f * math::pi;
		p.spin = baseSpin * (spinRand * 2.0f - 1.0f);
		p.seed = seedRand;
		p.spec = spec;
		_live.emplace_back(core::move(p));
	}

	if (allowLayers && (int)math::floor(settings.value(Param::Layers) + 0.5f) == 1) {
		const math::Vec3f defaultDir(0.0f, 1.0f, 0.0f);
		const char *layerNames[] = {"smoke", "sparks", "shockwave"};
		for (int i = 0; i < lengthof(layerNames); ++i) {
			SceneGraphNodeParticleEmitter::Settings layerSettings;
			SceneGraphNodeParticleEmitter::builtinPresetSettings(layerNames[i], layerSettings);
			if (!burst(layerSettings, position, defaultDir, false)) {
				return false;
			}
		}
	}
	return true;
}

bool ParticleSystem::emitNode(int nodeId) {
	if (!running() || !_scene->hasNode(nodeId)) {
		return false;
	}
	const scenegraph::SceneGraphNode &node = _scene->node(nodeId);
	if (!node.isParticleEmitterNode()) {
		return false;
	}
	const SceneGraphNodeParticleEmitter &emitter = scenegraph::toParticleEmitterNode(node);
	const SceneGraphNodeParticleEmitter::Settings settings = emitter.settings();
	const math::Mat4f matrix = _scene->transformForFrame(node, _frame).worldMatrix();
	const math::Vec3f position(matrix[3]);
	const math::Vec3f worldDir(matrix * math::Vec4f(settings.direction, 0.0f));
	const float length = math::length(worldDir);
	if (!math::isfinite(length) || length < 0.000001f) {
		_error = _("Invalid emitter direction");
		return false;
	}
	image::ImagePtr image;
	if (particleShape(settings) == Shape::Sprite) {
		image = sprite(settings.spriteUUID);
		if (!image) {
			_error = _("Particle sprite image is missing or could not be decoded");
			return false;
		}
	}
	if (!burst(settings, position, worldDir / length, true, image)) {
		return false;
	}
	for (const core::UUID &childUUID : node.children()) {
		const scenegraph::SceneGraphNode *child = _scene->findNodeByUUID(childUUID);
		if (child && child->isParticleEmitterNode()) {
			if (!emitNode(child->id())) {
				return false;
			}
		}
	}
	return true;
}

void ParticleSystem::simulate(float dt, bool publish) {
	_particles.clear();
	if (publish && _particles.capacity() < _live.size()) {
		_particles.reserve(core_max(_live.size(), _particles.capacity() * 2));
	}
	size_t i = _live.size();
	while (i > 0) {
		--i;
		LiveParticle &p = _live[i];
		p.age += dt;
		if (p.age >= p.life) {
			if (i + 1 < _live.size()) {
				p = core::move(_live.back());
			}
			_live.pop();
			continue;
		}
		const SceneGraphNodeParticleEmitter::Settings &s = p.spec->settings;
		const float drag = dt == 0.0f ? 1.0f : p.spec->stepDrag;
		p.velocity.x *= drag;
		p.velocity.y = (p.velocity.y - s.value(Param::Gravity) * dt) * drag;
		p.velocity.z *= drag;
		p.position += p.velocity * dt;
		p.rotation += p.spin * dt;

		// During catch-up only the last tick is visible.
		if (!publish) {
			continue;
		}
		const float t = p.age / p.life;
		const float mid = s.value(Param::MidTime);
		Particle out;
		out.position = p.position;
		out.velocity = p.velocity;
		out.color =
			util::easing::piecewiseLinear(s.color(Param::Red), s.color(Param::RedMid), s.color(Param::RedEnd), t, mid);
		const float size = util::easing::piecewiseLinear(s.value(Param::SizeStart), s.value(Param::SizeMid),
														 s.value(Param::SizeEnd), t, mid);
		out.size = math::max(0.01f, p.size * size);
		out.rotation = p.rotation;
		out.aspect = s.value(Param::Aspect);
		out.shape = p.spec->shape;
		out.blend = p.spec->blend;
		out.emission = s.value(Param::Emission);
		out.age = t;
		out.softness = s.value(Param::Softness);
		out.seed = p.seed;
		out.sprite = p.spec->sprite;
		if (_particles.size() < MaxParticles && out.isValid()) {
			_particles.emplace_back(core::move(out));
		}
	}
}

bool ParticleSystem::start(const scenegraph::SceneGraph &scene, scenegraph::FrameIndex frame,
						   const scenegraph::SceneGraph *resources) {
	stop();
	_scene = &scene;
	_resources = resources ? resources : &scene;
	_frame = frame;
	_error.clear();
	return true;
}

void ParticleSystem::stop() {
	_scene = nullptr;
	_resources = nullptr;
	_particles.clear();
	_live.clear();
	_automatic.clear();
	_sprites.clear();
	_accumulator = 0;
	_seed = 1;
}

bool ParticleSystem::emit(int nodeId, bool immediate) {
	if (!running() || !_scene->hasNode(nodeId)) {
		return false;
	}
	const scenegraph::SceneGraphNode &node = _scene->node(nodeId);
	if (!node.isParticleEmitterNode()) {
		return false;
	}
	const SceneGraphNodeParticleEmitter &emitter = scenegraph::toParticleEmitterNode(node);
	if (emitter.hasSeed()) {
		_seed = math::max((int64_t)1, (int64_t)emitter.seed());
		_seed %= 2147483647;
		if (_seed <= 0) {
			_seed = 1;
		}
	}
	if (!emitNode(nodeId)) {
		return false;
	}
	if (immediate) {
		simulate(0.0f, true);
	}
	return true;
}

bool ParticleSystem::emitAutomaticBursts() {
	core::DynamicMap<int, double> active;
	for (auto it = _scene->begin(scenegraph::SceneGraphNodeType::ParticleEmitter); it != _scene->end(); ++it) {
		const SceneGraphNodeParticleEmitter &emitter = scenegraph::toParticleEmitterNode(*it);
		if (!emitter.autoEmit()) {
			continue;
		}
		const int id = emitter.id();
		const double period = 1.0 / math::clamp((double)emitter.rate(1.0f), 0.1, 60.0);
		double age = FixedTimeStep;
		const auto prev = _automatic.find(id);
		if (prev != _automatic.end()) {
			age += prev->value;
		}
		int bursts = 0;
		while (age >= period && bursts < 8) {
			if (!emitNode(id)) {
				stop();
				return false;
			}
			age -= period;
			++bursts;
		}
		active.put(id, age);
	}
	_automatic = core::move(active);
	return true;
}

bool ParticleSystem::update(double seconds, bool autoEmit) {
	if (!running() || !math::isfinite(seconds) || seconds < 0) {
		return false;
	}
	_accumulator += core_min(seconds, 0.25);
	while (_accumulator + 1e-9 >= FixedTimeStep) {
		_accumulator -= FixedTimeStep;
		if (autoEmit && !emitAutomaticBursts()) {
			return false;
		}
		simulate((float)FixedTimeStep, _accumulator + 1e-9 < FixedTimeStep);
	}
	return true;
}

} // namespace particle
