/**
 * @file
 */

#include "Viewport.h"
#include "imgui_internal.h"
#include "scenegraph/IKSolver.h"
#include "scenegraph/SceneGraph.h"
#include "ui/dearimgui/ImGuizmo.h"
#include "voxedit-util/Config.h"
#include "voxedit-util/SceneManager.h"

namespace voxedit {

bool Viewport::projectIK(const math::Vec3f &position, ImVec2 &point) const {
	const math::Vec4f clip = camera().viewProjectionMatrix() * math::Vec4f(position, 1);
	if (!math::all(math::isfinite(clip)) || clip.w <= 0.0001f || math::abs(clip.z) > clip.w) {
		return false;
	}
	const math::Vec2f size = _canvasMax - _canvasMin;
	point = ImVec2(_canvasMin.x + size.x * (0.5f + 0.5f * clip.x / clip.w),
				   _canvasMin.y + size.y * (0.5f - 0.5f * clip.y / clip.w));
	return true;
}

bool Viewport::showIKChain(const scenegraph::SceneGraphNode &tip, int mode) const {
	const scenegraph::IKConstraint *ik = tip.ikConstraint();
	if (!mode || !ik || !ik->visible || !ik->hasEffector()) {
		return false;
	}
	const scenegraph::SceneGraph &graph = _sceneMgr->sceneGraph();
	if (mode == 2 || ik->effectorUUID == graph.activeNodeUUID() || ik->poleUUID == graph.activeNodeUUID()) {
		return true;
	}
	for (const scenegraph::SceneGraphNode *n = &tip; n && !n->isRootNode(); n = graph.parentNode(*n)) {
		if (n->id() == graph.activeNode()) {
			return true;
		}
		if (n != &tip && n->isIKAnchor()) {
			break;
		}
	}
	return false;
}

void Viewport::renderIKLimits(const scenegraph::SceneGraphNode &node) {
	const scenegraph::IKConstraint &ik = *node.ikConstraint();
	const scenegraph::SceneGraph &graph = _sceneMgr->sceneGraph();
	const int frame = _sceneMgr->currentFrame();
	const math::Vec3f origin = graph.transformForFrame(node, frame).worldTranslation();
	ImVec2 center;
	if (!projectIK(origin, center)) {
		return;
	}
	math::Quatf basis = math::Quatf::identity();
	math::Vec3f scale, pos;
	if (const scenegraph::SceneGraphNode *parent = graph.parentNode(node)) {
		graph.transformForFrame(*parent, frame).decompose(scale, basis, pos);
	}
	basis = basis * ik.rest * ik.axisRotation();
	const float radius = 130.0f * math::abs((camera().viewProjectionMatrix() * math::Vec4f(origin, 1)).w) /
						 ((_canvasMax.y - _canvasMin.y) * math::abs(camera().projectionMatrix()[1][1]));
	ImDrawList *draw = ImGui::GetWindowDrawList();
	const auto line = [&](const math::Vec3f &a, const math::Vec3f &b, ImU32 color) {
		ImVec2 from, to;
		if (projectIK(origin + basis * a * radius, from) && projectIK(origin + basis * b * radius, to)) {
			draw->AddLine(from, to, color, 1.8f);
		}
	};
	const ImU32 cone = IM_COL32(92, 207, 255, 210);
	const ImU32 roll = IM_COL32(255, 182, 63, 240);
	const math::Vec3f zero(0);
	math::Vec3f previous(0);
	for (const scenegraph::IKConstraint::RadiusConstraint &limit : ik.swingLimits) {
		if (ik.hinge) {
			break;
		}
		const math::Vec3f axis = scenegraph::IKSolver::coneDirection(limit.center);
		const math::Quatf swing = scenegraph::IKSolver::swingFromDirection(axis);
		line(previous, axis, cone);
		previous = axis;
		const auto rim = [&](float angle) {
			return swing * math::Vec3f(math::sin(limit.radius) * math::cos(angle), math::cos(limit.radius),
									   math::sin(limit.radius) * math::sin(angle));
		};
		for (int i = 0; i < 48; ++i) {
			const math::Vec3f a = rim(math::twoPi * i / 48);
			line(a, rim(math::twoPi * (i + 1) / 48), cone);
			if (i % 12 == 0) {
				line(zero, a, cone);
			}
		}
	}
	math::Quatf world;
	graph.transformForFrame(node, frame).decompose(scale, world, pos);
	const math::Quatf local = math::conjugate(basis) * world * ik.axisRotation();
	const math::Vec3f axis = local * math::Vec3f(0, 1, 0);
	line(zero, axis, IM_COL32_WHITE);
	const math::Quatf swing = scenegraph::IKSolver::swingFromDirection(axis);
	const auto twist = [&](float angle) {
		return swing * math::Vec3f(0.55f * math::cos(angle), 0, -0.55f * math::sin(angle));
	};
	for (int i = 0; i < 48; ++i) {
		line(twist(math::mix(ik.rollMin, ik.rollMax, i / 48.0f)),
			 twist(math::mix(ik.rollMin, ik.rollMax, (i + 1) / 48.0f)), roll);
	}
	line(zero, local * math::Vec3f(0.55f, 0, 0), roll);
}

void Viewport::renderIK() {
	const int mode = core::getVar(cfg::VoxEditShowIK)->intVal();
	if (!mode || !isSceneMode() || _sceneMgr->isPlaying()) {
		return;
	}
	const scenegraph::SceneGraph &graph = _sceneMgr->sceneGraph();
	const auto position = [&](const scenegraph::SceneGraphNode &n) {
		return graph.transformForFrame(n, _sceneMgr->currentFrame()).worldTranslation();
	};
	ImDrawList *draw = ImGui::GetWindowDrawList();
	draw->PushClipRect({_canvasMin.x, _canvasMin.y}, {_canvasMax.x, _canvasMax.y}, true);
	const ImU32 bone = IM_COL32(69, 213, 250, 255);
	const ImU32 anchor = IM_COL32(255, 195, 55, 255);
	for (const auto &entry : graph.nodes()) {
		const scenegraph::SceneGraphNode &tip = entry->second;
		if (tip.id() == graph.activeNode() && tip.hasIKConstraint() && tip.ikConstraint()->visible) {
			renderIKLimits(tip);
		}
		if (!showIKChain(tip, mode)) {
			continue;
		}
		ImVec2 end;
		const math::Vec3f tipPos = position(tip);
		const bool endVisible = projectIK(tipPos, end);
		ImVec2 child = end;
		bool visible = endVisible;
		for (const scenegraph::SceneGraphNode *n = graph.parentNode(tip); n && !n->isRootNode();
			 n = graph.parentNode(*n)) {
			ImVec2 p;
			const bool projected = projectIK(position(*n), p);
			if (projected && (!n->hasIKConstraint() || n->ikConstraint()->visible)) {
				if (visible) {
					draw->AddLine(child, p, IM_COL32(0, 0, 0, 170), 5);
					draw->AddLine(child, p, bone, 2);
				}
				if (n->isIKAnchor()) {
					draw->AddQuadFilled({p.x, p.y - 7}, {p.x + 7, p.y}, {p.x, p.y + 7}, {p.x - 7, p.y}, anchor);
				} else {
					draw->AddCircleFilled(p, 4, bone);
				}
			}
			child = p;
			visible = projected;
			if (n->isIKAnchor()) {
				break;
			}
		}
		if (endVisible) {
			draw->AddCircle(end, 5, IM_COL32_WHITE, 0, 2);
		}
		if (const scenegraph::SceneGraphNode *pole = graph.findNodeByUUID(tip.ikConstraint()->poleUUID)) {
			ImVec2 guide;
			if (projectIK(position(*pole), guide)) {
				const ImU32 purple = IM_COL32(210, 135, 255, 255);
				draw->AddCircle(guide, 7, purple, 0, 2);
				const scenegraph::SceneGraphNode *joint = graph.parentNode(tip);
				ImVec2 elbow;
				if (joint && projectIK(position(*joint), elbow)) {
					draw->AddLine(elbow, guide, purple);
				}
			}
		}
		const scenegraph::SceneGraphNode *target = graph.findNodeByUUID(tip.ikConstraint()->effectorUUID);
		ImVec2 p;
		if (!target || !projectIK(position(*target), p)) {
			continue;
		}
		if (ImGui::IsItemHovered() && !ImGuizmo::IsUsingAny() && !_sceneMgr->isAddNodeModeActive() &&
			ImLengthSqr(ImVec2(ImGui::GetIO().MousePos.x - p.x, ImGui::GetIO().MousePos.y - p.y)) <= 14.0f * 14.0f) {
			_viewportUIElementHovered = true;
			if (ImGui::IsMouseClicked(ImGuiMouseButton_Left)) {
				_sceneMgr->nodeActivate(target->uuid());
			}
		}
		const float error = math::distance(position(*target), tipPos);
		const bool reached = error < scenegraph::IKSolver::DistanceThreshold;
		const ImU32 color = reached ? IM_COL32(83, 242, 144, 255) : IM_COL32(255, 101, 81, 255);
		draw->AddCircle(p, 10, color, 0, 2);
		draw->AddLine({p.x - 14, p.y}, {p.x + 14, p.y}, color, 2);
		draw->AddLine({p.x, p.y - 14}, {p.x, p.y + 14}, color, 2);
		if (!reached && endVisible) {
			for (int i = 0; i < 16; i += 2) {
				draw->AddLine(ImLerp(end, p, i / 16.0f), ImLerp(end, p, (i + 1) / 16.0f), color, 2);
			}
			draw->AddText({p.x + 14, p.y + 4}, color, core::String::format("%.2f", error).c_str());
		}
	}
	draw->PopClipRect();
}

} // namespace voxedit
