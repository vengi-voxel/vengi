/**
 * @file
 */

#pragma once

#include "math/Mat4Ops.h"
#include "math/Quatf.h"

namespace math {

inline constexpr Mat3f mat3_cast(const Quatf &q) {
	const float qxx = q.x * q.x;
	const float qyy = q.y * q.y;
	const float qzz = q.z * q.z;
	const float qxz = q.x * q.z;
	const float qxy = q.x * q.y;
	const float qyz = q.y * q.z;
	const float qwx = q.w * q.x;
	const float qwy = q.w * q.y;
	const float qwz = q.w * q.z;
	Mat3f r(1.0f);
	r[0][0] = 1.0f - 2.0f * (qyy + qzz);
	r[0][1] = 2.0f * (qxy + qwz);
	r[0][2] = 2.0f * (qxz - qwy);
	r[1][0] = 2.0f * (qxy - qwz);
	r[1][1] = 1.0f - 2.0f * (qxx + qzz);
	r[1][2] = 2.0f * (qyz + qwx);
	r[2][0] = 2.0f * (qxz + qwy);
	r[2][1] = 2.0f * (qyz - qwx);
	r[2][2] = 1.0f - 2.0f * (qxx + qyy);
	return r;
}

inline constexpr Mat4f mat4_cast(const Quatf &q) {
	return Mat4f(mat3_cast(q));
}

Quatf quat_cast(const Mat3f &m);
Quatf quat_cast(const Mat4f &m);
float roll(const Quatf &q);
float pitch(const Quatf &q);
float yaw(const Quatf &q);
Vec3f eulerAngles(const Quatf &q);
bool decompose(const Mat4f &model, Vec3f &scale, Quatf &orientation, Vec3f &translation, Vec3f &skew, Vec4f &perspective);
Quatf rotation(const Vec3f &orig, const Vec3f &dest);

}
