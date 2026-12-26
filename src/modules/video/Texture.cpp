/**
 * @file
 */

#include "Texture.h"
#include "core/ConfigVar.h"
#include "core/Log.h"
#include "core/Common.h"
#include "core/Assert.h"
#include "core/Var.h"
#include "image/Image.h"
#include "video/Renderer.h"

namespace video {

Texture::Texture(const TextureConfig& cfg, int width, int height, const core::String& name) :
		_name(name), _width(width), _height(height) {
	_config = cfg;
}

Texture::Texture(const image::ImagePtr &image) : _name(image->name()) {
	_config.type(TextureType::Texture2D);
	upload(image);
}

Texture::~Texture() {
	// in case of a texture we don't want this check, as it might be shared between multiple resources
	// and it should only be destroyed once it's completely destroyed by the shared_ptr
	//core_assert_msg(_handle == 0u, "Texture %s was not properly shut down", _name.c_str());
	shutdown();
}

void Texture::shutdown() {
	video::deleteTexture(_handle);
	_image = image::ImagePtr();
}

void Texture::upload(const image::ImagePtr &image, int index) {
	if (!image) {
		return;
	}
	_image = image;
	_width = image->width();
	_height = image->height();
	if (image->components() == 4) {
		_config.format(TextureFormat::RGBA);
	} else {
		_config.format(TextureFormat::RGB);
	}
	if (image->isLoading()) {
		_width = 1;
		_height = 1;
		_dummy = true;
		const uint32_t empty = 0x00000000;
		upload((const uint8_t *)&empty, index);
		_state = io::IOSTATE_LOADING;
	} else if (image->isLoaded()) {
		_dummy = false;
		upload(image->width(), image->height(), image->data(), index);
		_state = io::IOSTATE_LOADED;
	}
}

void Texture::upload(TextureFormat format, TextureFilter filter, int width, int height, const uint8_t* data, int index) {
	_config.filter(filter);
	upload(format, width, height, data, index);
}

void Texture::upload(TextureFormat format, int width, int height, const uint8_t* data, int index) {
	_config.format(format);
	upload(width, height, data, index);
}

void Texture::upload(const uint8_t* data, int index) {
	upload(_width, _height, data, index);
}

uint8_t* Texture::data() {
	if (_handle == InvalidId) {
		return nullptr;
	}
	uint8_t *pixels;
	if (!video::readTexture(TextureUnit::Upload, _config.type(), _config.format(), _handle, _width, _height, &pixels)) {
		return nullptr;
	}
	return pixels;
}

void Texture::upload(int width, int height, const uint8_t* data, int index) {
	if (width < 0 || height < 0) {
		return;
	}
	if (_handle == InvalidId) {
		_handle = video::genTexture(_config);
		setObjectName(_handle, video::ObjectNameType::Texture, _name);
	}
	_width = width;
	_height = height;
	video::bindTexture(TextureUnit::Upload, type(), _handle);
	if (!isIntegerTextureFormat(_config.format()) && _config.maxAnisotropy() < 1.0f &&
		type() != TextureType::Texture2DMultisample && type() != TextureType::Texture2DMultisampleArray) {
		const float maxAnisotropy = core::getVar(cfg::RenderMaxAnisotropy)->floatVal();
		_config.maxAnisotropy(maxAnisotropy);
	}
	video::setupTexture(_handle, _config);
	video::uploadTexture(_handle, _width, _height, data, index, _config);
	_layerCount = core_max(_layerCount, index);
	_state = io::IOSTATE_LOADED;
}

bool Texture::uploadRegions(const TextureRegion3D *regions, uint32_t count, const uint32_t *words, size_t length) {
	if (_handle == InvalidId || type() != TextureType::Texture3D || format() != TextureFormat::R32U ||
		!regions || !words || !count || length > SIZE_MAX / sizeof(uint32_t)) {
		return false;
	}
	size_t remaining = length;
	for (uint32_t i = 0; i < count; ++i) {
		const math::Vec3i &p = regions[i].offset;
		const math::Vec3i &s = regions[i].size;
		if (p.x < 0 || p.y < 0 || p.z < 0 || s.x <= 0 || s.y <= 0 || s.z <= 0 ||
			s.x > _width - p.x || s.y > _height - p.y || s.z > _layerCount - p.z ||
			remaining / s.x / s.y < (size_t)s.z) {
			return false;
		}
		remaining -= (size_t)s.x * s.y * s.z;
	}
	if (remaining != 0) {
		return false;
	}
	statsUploadScopeBegin();
	const bool ok = video::uploadTextureRegions(_handle, regions, count, words, length);
	statsUploadScopeEnd();
	if (ok) {
		statsBufferUpdate(length * sizeof(uint32_t));
	}
	return ok;
}

void Texture::bind(TextureUnit unit) const {
	core_assert_always(_handle != InvalidId);
	video::bindTexture(unit, type(), _handle);
	_boundUnit = unit;
}

void Texture::unbind() const {
	video::bindTexture(_boundUnit, type(), InvalidId);
	_boundUnit = TextureUnit::Zero;
}

void Texture::validate() {
	if (!_dummy) {
		return;
	}
	if (!_image) {
		return;
	}
	if (_image->isLoading()) {
		return;
	}
	if (_image->isFailed()) {
		_image = image::ImagePtr();
		_dummy = false;
		_state = io::IOSTATE_FAILED;
		return;
	}
	if (_image->components() == 4) {
		_config.format(TextureFormat::RGBA);
	} else {
		_config.format(TextureFormat::RGB);
	}
	upload(_image->width(), _image->height(), _image->data());
	_dummy = false;
	_state = io::IOSTATE_LOADED;
}

Texture::operator Id() {
	validate();
	return _handle;
}

int Texture::width() {
	validate();
	return _width;
}

int Texture::height() {
	validate();
	return _height;
}

Id Texture::handle() {
	validate();
	return _handle;
}

TexturePtr createTextureFromImage(const image::ImagePtr& image) {
	if (!image || image->isFailed()) {
		Log::warn("Could not load texture");
		return TexturePtr();
	}
	if (image->isLoading()) {
		return core::make_shared<Texture>(image);
	}
	if (image->width() <= 0) {
		Log::warn("Could not load texture from image %s", image->name().c_str());
		return TexturePtr();
	}
	TextureConfig cfg;
	cfg.type(TextureType::Texture2D);
	// Use trilinear minification by default for loaded images to get smooth downsampled results
	cfg.filterMag(TextureFilter::Linear);
	cfg.filterMin(TextureFilter::LinearMipmapLinear);
	const TexturePtr& t = core::make_shared<Texture>(cfg, image->width(), image->height(), image->name());
	t->upload(image);
	return t;
}

TexturePtr createEmptyTexture(const core::String& name) {
	TextureConfig cfg;
	cfg.type(TextureType::Texture2D);
	cfg.format(TextureFormat::RGBA);
	const TexturePtr& p = core::make_shared<Texture>(cfg, 1, 1, name);
	const uint32_t empty = 0x00000000;
	p->upload((const uint8_t*)&empty);
	return p;
}

TexturePtr createWhiteTexture(const core::String& name) {
	TextureConfig cfg;
	cfg.type(TextureType::Texture2D);
	cfg.format(TextureFormat::RGBA);
	const TexturePtr& p = core::make_shared<Texture>(cfg, 1, 1, name);
	const uint32_t empty = 0xFFFFFFFF;
	p->upload((const uint8_t*)&empty);
	return p;
}

TexturePtr createTextureFromImage(const core::String& filename) {
	return createTextureFromImage(image::loadImage(filename));
}

TexturePtr createTexture(const TextureConfig& cfg, int width, int height, const core::String& name) {
	const TexturePtr& ptr = core::make_shared<Texture>(cfg, width, height, name);
	if ((cfg.type() == TextureType::Texture1D || cfg.type() == TextureType::Texture2D ||
		 cfg.type() == TextureType::Texture2DMultisample) &&
		cfg.layers() > 1) {
		Log::error("Texture with layers given - but texture type doesn't match");
		return TexturePtr();
	}
	ptr->upload(nullptr, cfg.layers());
	return ptr;
}

bool bindTexture(TextureUnit unit, const Texture& texture) {
	texture.bind(unit);
	return true;
}

bool bindTexture(TextureUnit unit, const TexturePtr& texture) {
	if (!texture) {
		return false;
	}
	texture->bind(unit);
	return true;
}

}
