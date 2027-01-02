/**
 * @file
 */

#include "CameraMovement.h"
#include "app/I18N.h"
#include "core/Log.h"
#include "core/Var.h"
#include "scenegraph/Physics.h"
#include "scenegraph/SceneGraph.h"
#include "math/Vec3f.h"
#include "math/Vec2f.h"
#include "math/Axes.h"

namespace voxelrender {

void CameraMovement::construct() {
	const core::VarDef gameModeMovementSpeed(cfg::GameModeMovementSpeed, 60.0f, N_("Movement speed"), N_("Movement speed in world units per second in game mode"));
	_movementSpeed = core::Var::registerVar(gameModeMovementSpeed);
	const core::VarDef editorMovementSpeed(cfg::ClientCameraMovementSpeed, 200.0f, N_("Editor movement speed"), N_("Editor camera movement speed in screen pixels per second"));
	core::Var::registerVar(editorMovementSpeed);
	const core::VarDef gameModeJumpVelocity(cfg::GameModeJumpVelocity, 7.0f, N_("Jump velocity"), N_("Jump velocity in game mode"));
	_jumpVelocity = core::Var::registerVar(gameModeJumpVelocity);
	const core::VarDef gameModeBodyHeight(cfg::GameModeBodyHeight, 2.0f, N_("Body height"), N_("Height of the body in game mode"));
	_bodyHeight = core::Var::registerVar(gameModeBodyHeight);
	const core::VarDef gameModeGravity(cfg::GameModeGravity, 9.81f, N_("Gravity strength"), N_("Gravity in game mode"));
	_gravity = core::Var::registerVar(gameModeGravity);
	const core::VarDef gameModeFriction(cfg::GameModeFriction, 0.01f, N_("Friction"), N_("Friction in game mode"));
	_friction = core::Var::registerVar(gameModeFriction);
	const core::VarDef gameModeBodySize(cfg::GameModeBodySize, 0.2f, N_("Body size"), N_("Body size in game mode"));
	_bodySize = core::Var::registerVar(gameModeBodySize);
	const core::VarDef gameModeSprintMultiplier(cfg::GameModeSprintMultiplier, 3.0f, 1.0f, 10.0f, N_("Sprint multiplier"), N_("Speed multiplier when sprinting"));
	_sprintMultiplier = core::Var::registerVar(gameModeSprintMultiplier);
	const core::VarDef gameModeClipping(cfg::GameModeClipping, false, N_("Camera clipping"), N_("Enable camera clipping"), core::CV_NOPERSIST);
	_clipping = core::Var::registerVar(gameModeClipping);
	const core::VarDef gameModeApplyGravity(cfg::GameModeApplyGravity, false, N_("Gravity"), N_("Enable gravity"), core::CV_NOPERSIST);
	_applyGravity = core::Var::registerVar(gameModeApplyGravity);
	_rotationSpeed = core::getVar(cfg::ClientMouseRotationSpeed);
	_movement.construct();
}

bool CameraMovement::init() {
	if (!_movement.init()) {
		Log::error("Failed to initialize the movement controller");
		return false;
	}
	return true;
}

void CameraMovement::shutdown() {
	_movement.shutdown();
}

void CameraMovement::updateBodyPosition(const video::Camera &camera) {
	_body.position = camera.worldPosition();
}

void CameraMovement::update(double nowSeconds, video::Camera *camera, const scenegraph::SceneGraph &sceneGraph,
							scenegraph::FrameIndex frameIdx) {
	_movement.update(nowSeconds);
	if (camera == nullptr) {
		return;
	}

	_body.extents.y = _bodyHeight->floatVal();
	const bool clipping = _clipping->boolVal();
	const float baseSpeed = clipping ? _movementSpeed->floatVal() : core::getVar(cfg::ClientCameraMovementSpeed)->floatVal();
	const float speed = clipping && _movement.sprint() ? baseSpeed * _sprintMultiplier->floatVal() : baseSpeed;
	if (_clipping->isDirty()) {
		_clipping->markClean();
		updateBodyPosition(*camera);
	}
	math::Vec3f camForward = camera->forward();
	math::Vec3f camRight = camera->right();
	if (clipping) {
		camForward.y = 0.0f;
		camRight.y = 0.0f;
	}

	_deltaSeconds += _movement.deltaSeconds();

	if (_movement.moving()) {
		math::Vec3f direction(0);
		// Translate on all axes (including forward/back). Zooming via WASD would shrink
		// target distance and make worldUnitsPerPixel()-scaled movement slower over time.
		if (_movement.forward()) {
			direction += camForward;
		}
		if (_movement.backward()) {
			direction -= camForward;
		}
		if (_movement.left()) {
			direction -= camRight;
		}
		if (_movement.right()) {
			direction += camRight;
		}
		if (_movement.up()) {
			direction += math::up();
		}
		if (_movement.down()) {
			direction += math::down();
		}

		if (math::dot(direction, direction) > 0.0f) {
			direction = math::normalize(direction);

			if (clipping) {
				const bool isColliding = _body.isColliding();
				const float groundAcceleration = speed;
				const float airAcceleration = speed * 0.1f;
				const float acceleration = isColliding ? groundAcceleration : airAcceleration;
				const float maxSpeed = speed;

				// Apply acceleration in the desired direction
				const float accelAmount = acceleration * _deltaSeconds;
				math::Vec3f accelerationVec = direction * accelAmount;

				_body.velocity.x += accelerationVec.x;
				_body.velocity.z += accelerationVec.z;

				// Cap the horizontal velocity to max allowed speed
				const float currentHorizontalSpeed = math::length(math::Vec2f(_body.velocity.x, _body.velocity.z));
				if (currentHorizontalSpeed > maxSpeed) {
					const float scale = maxSpeed / currentHorizontalSpeed;
					_body.velocity.x *= scale;
					_body.velocity.z *= scale;
				}
			} else {
				// In non-clipping mode, set velocity directly based on movement speed
				_body.velocity = direction * speed * camera->worldUnitsPerPixel();
			}
		}
	}

	// apply collision and gravity
	if (clipping) {
		const bool applyGravity = _applyGravity->boolVal();
		_body.extents.x = _bodySize->floatVal();
		_body.extents.z = _body.extents.x;
		_body.frictionDecay = _friction->floatVal();

		if (applyGravity && _movement.jump() && _body.isGrounded()) {
			_body.velocity.y = _jumpVelocity->floatVal();
			_body.collidedY = false;
		} else if (!applyGravity) {
			_body.velocity.y = 0.0f;
		}

		scenegraph::CollisionNodes nodes;
		const float extentsFactor = 10.0f;
		const math::AABB<float> aabb(
			_body.position - _body.extents * extentsFactor,
			_body.position + _body.extents * extentsFactor
		);
		sceneGraph.getCollisionNodes(nodes, frameIdx, aabb);

		constexpr double hz = 1.0 / 60.0;
		const float gravity = applyGravity ? _gravity->floatVal() : 0.0f;
		while (_deltaSeconds > hz) {
			_physics.update(hz, nodes, _body, gravity);
			_deltaSeconds -= hz;
		}
		const float bodyHeight = _bodyHeight->floatVal();
		const float eyePos = bodyHeight * 0.9f;
		camera->setWorldPosition(_body.position + math::Vec3f(0.0f, eyePos, 0.0f));
	} else {
		updateBodyPosition(*camera);
		// no clipping - just move the camera directly
		const math::Vec3f delta = (_body.velocity * (float)_deltaSeconds);
		_body.position += delta;
		camera->setTarget(camera->target() + delta);
		camera->setWorldPosition(camera->worldPosition() + delta);
		_body.velocity = {0.0f, 0.0f, 0.0f};
		_deltaSeconds = 0.0;
	}
}

void CameraMovement::pan(video::Camera &camera, int mouseDeltaX, int mouseDeltaY) {
	if (_clipping->boolVal()) {
		return;
	}

	camera.pan(mouseDeltaX, mouseDeltaY);
}

void CameraMovement::rotate(video::Camera &camera, float yaw, float pitch) {
	const float s = _rotationSpeed->floatVal();
	camera.turn(yaw * s);
	if (!camera.isIsometric()) {
		camera.setPitch(pitch * s);
	}
}

void CameraMovement::zoom(video::Camera &camera, float level) {
	if (_clipping->boolVal()) {
		return;
	}
	if (camera.isOrthographic()) {
		camera.zoom(level);
	} else {
		// Move the orbit target too, so wheel navigation can continue through the scene.
		const float speed = core::getVar(cfg::ClientCameraZoomSpeed)->floatVal();
		const float distance = camera.targetDistance() * (1.0f - math::exp(speed * level));
		camera.move({0.0f, 0.0f, -distance});
		if (camera.rotationType() == video::CameraRotationType::Eye) {
			camera.setTarget(camera.target() + camera.forward() * distance);
		}
	}
}

} // namespace voxedit
