/**
 * @file
 */

#include "PaintBrush.h"
#include "color/ColorUtil.h"
#include "color/RGBA.h"
#include "core/collection/DynamicArray.h"
#include "palette/Palette.h"
#include "palette/PaletteColorUtil.h"
#include "scenegraph/SceneGraphNode.h"
#include "voxedit-util/modifier/ModifierVolumeWrapper.h"
#include "voxel/Voxel.h"
#include "voxelutil/VolumeVisitor.h"
#include "voxelutil/VoxelUtil.h"
#include "math/Vec4f.h"
#include "math/Vec3i.h"
#include "math/Vec3f.h"

namespace voxedit {

bool PaintBrush::VoxelColor::isInColorPool(uint8_t colorIndex) const {
	for (uint8_t idx : _colorPool) {
		if (idx == colorIndex) {
			return true;
		}
	}
	return false;
}

voxel::Voxel PaintBrush::VoxelColor::evaluate(const voxel::Voxel &old) {
	if (_maskToColorPool && !_colorPool.empty() && !isInColorPool(old.getColor())) {
		return old;
	}
	if (_paintMode == PaintMode::Replace) {
		voxel::Voxel result = _voxel;
		result.setNormal(old.getNormal());
		result.setFlags(old.getFlags());
		result.setBoneIdx(old.getBoneIdx());
		return result;
	}
	if (_paintMode == PaintMode::Random) {
		if (!_colorPool.empty()) {
			const int n = (int)_colorPool.size();
			const int poolIdx = _random.random(0, n - 1);
			return voxel::createVoxel(_palette, _colorPool[poolIdx], old.getNormal(), old.getFlags(), old.getBoneIdx());
		}
		const int n = _palette.colorCount();
		if (n == 0) {
			return old;
		}
		const int idx = _random.random(0, n - 1);
		return voxel::createVoxel(_palette, idx, old.getNormal(), old.getFlags(), old.getBoneIdx());
	}

	bool brighten = _paintMode == PaintMode::Brighten;
	if (_paintMode == PaintMode::Variation) {
		if (_random.random(0, _variationChance - 1) != 0) {
			return old;
		}
		brighten = _random.random(0, 1) == 0;
	}

	const color::RGBA voxelColor = _palette.color(old.getColor());
	color::RGBA newColor;
	if (brighten) {
		newColor = color::brighter(voxelColor, _strength);
	} else {
		newColor = color::darker(voxelColor, _strength);
	}
	const int index = _palette.getClosestMatch(newColor, old.getColor());
	if (index == palette::PaletteColorNotFound) {
		uint8_t newColorIndex = 0;
		if (!_palette.tryAdd(newColor, false, &newColorIndex, false, old.getColor())) {
			return old;
		}
		_palette.markDirty();
		_palette.markSave();
		return voxel::createVoxel(_palette, newColorIndex, old.getNormal(), old.getFlags(), old.getBoneIdx());
	}
	return voxel::createVoxel(_palette, index, old.getNormal(), old.getFlags(), old.getBoneIdx());
}

static voxel::Voxel mix(ModifierVolumeWrapper &wrapper, const voxel::Voxel &from, const voxel::Voxel &to,
						float factor) {
	const palette::Palette &palette = wrapper.node().palette();
	const math::Vec4f colorA = palette::color4(palette, from.getColor());
	const math::Vec4f colorB = palette::color4(palette, to.getColor());
	const math::Vec4f newColor = math::mix(colorA, colorB, factor);
	const int index = palette.getClosestMatch(color::getRGBA(newColor), from.getColor());
	if (index == palette::PaletteColorNotFound) {
		return from;
	}
	return voxel::createVoxel(palette, index, to.getNormal(), to.getFlags(), to.getBoneIdx());
}

static voxel::Voxel mixBlend(palette::Palette &palette, const voxel::Voxel &from, const voxel::Voxel &to,
							 float factor) {
	if (factor <= 0.0f) {
		return from;
	}
	if (factor >= 1.0f) {
		return voxel::createVoxel(palette, to.getColor(), from.getNormal(), from.getFlags(), from.getBoneIdx());
	}

	const color::RGBA colorA = palette.color(from.getColor());
	const color::RGBA colorB = palette.color(to.getColor());
	const color::RGBA newColor = color::RGBA::mix(colorA, colorB, factor);
	uint8_t newColorIndex = 0;
	if (palette.tryAdd(newColor, false, &newColorIndex, false, from.getColor())) {
		palette.markSave();
		return voxel::createVoxel(palette, newColorIndex, from.getNormal(), from.getFlags(), from.getBoneIdx());
	}
	const int index = palette.getClosestMatch(newColor, from.getColor());
	if (index == palette::PaletteColorNotFound) {
		return from;
	}
	return voxel::createVoxel(palette, index, from.getNormal(), from.getFlags(), from.getBoneIdx());
}

static float blendFactor(const math::Vec3i &pos, const math::Vec3f &center, float falloffRadius, float opacity) {
	if (falloffRadius <= 0.0f) {
		return opacity;
	}
	const float distance = math::distance(math::Vec3f(pos), center);
	const float t = math::clamp(1.0f - distance / falloffRadius, 0.0f, 1.0f);
	return math::smoothstep(0.0f, 1.0f, t) * opacity;
}

static voxel::Voxel gaussianBlurVoxel(ModifierVolumeWrapper &wrapper, palette::Palette &palette, int x, int y, int z,
									  const voxel::Voxel &old, float amount) {
	if (amount <= 0.0f) {
		return old;
	}

	// 3x3x3 Gaussian-ish kernel (separable weights approximated on Chebyshev neighborhood)
	static const float kWeights[3] = {0.25f, 0.5f, 0.25f};
	math::Vec3f sum(0.0f);
	float weightSum = 0.0f;
	for (int dz = -1; dz <= 1; ++dz) {
		for (int dy = -1; dy <= 1; ++dy) {
			for (int dx = -1; dx <= 1; ++dx) {
				const voxel::Voxel neighbor = wrapper.voxel(x + dx, y + dy, z + dz);
				if (voxel::isAir(neighbor.getMaterial())) {
					continue;
				}
				const float w = kWeights[dx + 1] * kWeights[dy + 1] * kWeights[dz + 1];
				const color::RGBA c = palette.color(neighbor.getColor());
				sum += math::Vec3f((float)c.r, (float)c.g, (float)c.b) * w;
				weightSum += w;
			}
		}
	}
	if (weightSum <= 0.0f) {
		return old;
	}
	sum /= weightSum;
	const color::RGBA blurred((uint8_t)math::clamp(sum.r, 0.0f, 255.0f), (uint8_t)math::clamp(sum.g, 0.0f, 255.0f),
							  (uint8_t)math::clamp(sum.b, 0.0f, 255.0f), 255);
	const color::RGBA original = palette.color(old.getColor());
	const color::RGBA mixed = color::RGBA::mix(original, blurred, amount);
	uint8_t newColorIndex = 0;
	if (palette.tryAdd(mixed, false, &newColorIndex, false, old.getColor())) {
		palette.markSave();
		return voxel::createVoxel(palette, newColorIndex, old.getNormal(), old.getFlags(), old.getBoneIdx());
	}
	const int index = palette.getClosestMatch(mixed, old.getColor());
	if (index == palette::PaletteColorNotFound) {
		return old;
	}
	return voxel::createVoxel(palette, index, old.getNormal(), old.getFlags(), old.getBoneIdx());
}

void PaintBrush::generate(scenegraph::SceneGraph &sceneGraph, ModifierVolumeWrapper &wrapper, const BrushContext &ctx,
						  const voxel::Region &region) {
	PaintStrokeState &runtime = _runtime;
	if (_paintMode == PaintMode::Blend || _paintMode == PaintMode::Blur) {
		palette::Palette &palette = wrapper.node().palette();
		PaintStrokeMap &blendStroke = runtime.blendStroke;
		// Preview receives its own runtime copy through the same contract.
		const bool trackStroke = true;
		math::Vec3f center;
		float falloffRadius;
		if (anyStrokeMode()) {
			center = math::Vec3f(ctx.cursorPosition);
			falloffRadius = (float)effectiveRadius();
		} else {
			center = math::Vec3f(region.getCenter());
			const math::Vec3f halfExtents = math::Vec3f(region.getDimensionsInVoxels()) * 0.5f;
			falloffRadius = math::length(halfExtents);
		}

		core::DynamicArray<math::Vec3i> positions;
		core::DynamicArray<voxel::Voxel> results;
		auto collect = [&](int x, int y, int z, const voxel::Voxel &voxel) {
			if (_maskToColorPool && !_colorPool.empty()) {
				bool inPool = false;
				for (uint8_t idx : _colorPool) {
					if (idx == voxel.getColor()) {
						inPool = true;
						break;
					}
				}
				if (!inPool) {
					return;
				}
			}
			const math::Vec3i pos(x, y, z);
			const float factor = blendFactor(pos, center, falloffRadius, _blendOpacity);
			if (factor <= 0.0f) {
				return;
			}
			voxel::Voxel source = voxel;
			if (trackStroke) {
				PaintStrokeSample sample;
				if (blendStroke.get(pos, sample)) {
					if (factor <= sample.factor) {
						return;
					}
					// Stronger coverage: re-blend from the color at first contact.
					source = sample.original;
					sample.factor = factor;
					blendStroke.put(pos, sample);
				} else {
					sample.original = voxel;
					sample.factor = factor;
					blendStroke.put(pos, sample);
				}
			}
			positions.emplace_back(pos);
			if (_paintMode == PaintMode::Blur) {
				results.emplace_back(gaussianBlurVoxel(wrapper, palette, x, y, z, source, factor));
			} else {
				results.emplace_back(mixBlend(palette, source, ctx.cursorVoxel, factor));
			}
		};
		// Sequential visit: the stroke map is not thread-safe, and blur reads neighbors.
		voxelutil::visitVolume(wrapper, region, collect);
		for (size_t i = 0; i < positions.size(); ++i) {
			const math::Vec3i &pos = positions[i];
			wrapper.setVoxel(pos.x, pos.y, pos.z, results[i]);
		}
		return;
	}

	math::Random &random = runtime.random;
	const bool serial =
		_paintMode != PaintMode::Replace;
	VoxelColor voxelColor(wrapper.node().palette(), ctx.cursorVoxel, _paintMode, _strength, _variationChance, random,
						  _colorPool, _maskToColorPool);
	if (floodFill()) {
		voxelutil::paintPlane(wrapper, region.getLowerCorner(), ctx.cursorFace, ctx.hitCursorVoxel,
							  voxelColor.evaluate(ctx.hitCursorVoxel));
	} else if (gradient()) {
		const math::Vec3i start = ctx.cursorPosition;
		const math::Vec3i size = region.getDimensionsInVoxels();
		auto func = [&](int x, int y, int z, const voxel::Voxel &voxel) {
			const float factor = math::distance(math::Vec3f(x, y, z), math::Vec3f(start)) / math::length(math::Vec3f(size));
			const voxel::Voxel evalVoxel = voxelColor.evaluate(voxel);
			const voxel::Voxel newVoxel = mix(wrapper, ctx.hitCursorVoxel, evalVoxel, factor);
			wrapper.setVoxel(x, y, z, newVoxel);
		};
		if (serial) {
			// Palette changes and per-target RNG consumption require stable voxel order.
			voxelutil::visitVolume(wrapper, region, func);
		} else {
			voxelutil::visitVolumeParallel(wrapper, region, func);
		}
	} else {
		auto func = [&](int x, int y, int z, const voxel::Voxel &voxel) {
			wrapper.setVoxel(x, y, z, voxelColor.evaluate(voxel));
		};
		if (serial) {
			// Palette changes and per-target RNG consumption require stable voxel order.
			voxelutil::visitVolume(wrapper, region, func);
		} else {
			voxelutil::visitVolumeParallel(wrapper, region, func);
		}
	}
}

bool PaintBrush::wantBox() const {
	if (floodFill()) {
		return false;
	}
	return Super::wantBox();
}

void PaintBrush::setStrength(float strength) {
	if (_strength != math::clamp(strength, 0.1f, 10.0f)) {
		markSettingsChanged();
	}
	_strength = math::clamp(strength, 0.1f, 10.0f);
	markDirty();
}

void PaintBrush::setBlendOpacity(float opacity) {
	if (_blendOpacity != math::clamp(opacity, 0.0f, 1.0f)) {
		markSettingsChanged();
	}
	_blendOpacity = math::clamp(opacity, 0.0f, 1.0f);
	markDirty();
}

void PaintBrush::setVariationChance(int variationChance) {
	if (_variationChance != math::clamp(variationChance, 2, 20)) {
		markSettingsChanged();
	}
	_variationChance = math::clamp(variationChance, 2, 20);
	markDirty();
}

void PaintBrush::setColorPool(const core::Buffer<uint8_t> &indices) {
	if (_colorPool.size() == indices.size()) {
		bool same = true;
		for (size_t i = 0; i < indices.size(); ++i) {
			if (_colorPool[i] != indices[i]) {
				same = false;
				break;
			}
		}
		if (same) {
			return;
		}
	}
	_colorPool = indices;
	markSettingsChanged();
	markDirty();
}

void PaintBrush::clearColorPool() {
	if (_colorPool.empty()) {
		return;
	}
	_colorPool.clear();
	markSettingsChanged();
	markDirty();
}

void PaintBrush::setMaskToColorPool(bool mask) {
	if (_maskToColorPool == mask) {
		return;
	}
	_maskToColorPool = mask;
	markSettingsChanged();
	markDirty();
}

} // namespace voxedit
