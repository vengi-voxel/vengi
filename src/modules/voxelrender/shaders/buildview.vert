#if defined(VK) || defined(VULKAN)
#define VENGIINSTANCEINDEX gl_InstanceIndex
#else
#define VENGIINSTANCEINDEX gl_InstanceID
#endif

layout(location = 0) in vec3 a_pos;
layout(location = 1) in vec3 a_normal;
layout(location = 2) in vec4 a_center; // xyz = world voxel center
layout(location = 3) in vec4 a_color;

layout(std140, binding = 0) uniform u_vert {
	mat4 u_viewprojection;
	vec4 u_lightDir; // xyz direction toward light, w = BuildMode
	vec4 u_params;   // x=progress y=bounce z=voxelCount w=dropScale
};

out vec4 v_color;
out vec3 v_normal;
out float v_lit;

// Keep timing / pose math in sync with BuildView.cpp
const float LeadIn = 0.05;
const float AssembleSpan = 0.70;
const float ImpactWindow = 0.25;
const float FallFraction = 0.55;

const float DropHeightMin = 0.9;
const float DropHeightRange = 0.45;
const float DropTwist = 0.9;
const float FallSquashAmp = 0.1;
const float ReboundHeight = 0.32;
const float ReboundTwist = 0.2;
const float ReboundSquash = 0.22;
const float ReboundFreq = 2.0;
const float ReboundDamp = 3.2;
const float RingRadiusMin = 1.2;
const float RingRadiusRange = 0.8;
const float SpiralTurns = 2.5;
const float VortexTurns = 3.0;
const float ChaosRadiusMin = 1.4;
const float ChaosRadiusRange = 1.0;
const float PI = 3.14159265;
const float TWO_PI = 6.2831853;

const int ModeFall = 0;
const int ModeCircle = 1;
const int ModeSpiral = 2;
const int ModeChaos = 3;
const int ModeRise = 4;
const int ModeGrow = 5;
const int ModeVortex = 6;

float hash01(int index) {
	uint x = uint(index);
	x ^= x >> 16u;
	x *= 0x7feb352du;
	x ^= x >> 15u;
	x *= 0x846ca68bu;
	x ^= x >> 16u;
	return float(x) * (1.0 / 4294967296.0);
}

float hash01Salt(int index, uint salt) {
	return hash01(index ^ int(salt * 0x85ebca6bu));
}

float quadIn01(float t) {
	return t * t;
}

float quadOut01(float t) {
	return t * (2.0 - t);
}

float cubicOut01(float t) {
	float v = t - 1.0;
	return v * v * v + 1.0;
}

float approachRemain(float local) {
	float t = clamp(local / FallFraction, 0.0, 1.0);
	return 1.0 - cubicOut01(t);
}

void settlePose(float local, float bounce, float u, float baseTwist, out float ox, out float oy, out float oz,
				out float twist, out float squash) {
	ox = 0.0;
	oz = 0.0;
	float t = clamp((local - FallFraction) / (1.0 - FallFraction), 0.0, 1.0);
	float envelope = (1.0 - t) * exp(-ReboundDamp * t);
	float wave = sin(t * ReboundFreq * PI);
	oy = ReboundHeight * bounce * envelope * abs(wave);
	squash = 1.0 - ReboundSquash * bounce * envelope * cos(t * ReboundFreq * 2.0 * PI);
	twist = baseTwist + (u - 0.5) * ReboundTwist * bounce * envelope * wave;
}

void poseOffsets(float progress, int index, int voxelCount, float bounce, int mode, out float ox, out float oy,
				 out float oz, out float twist, out float squash) {
	ox = 0.0;
	oy = 0.0;
	oz = 0.0;
	twist = 0.0;
	squash = 1.0;
	float stagger = voxelCount <= 1 ? 0.0 : (float(index) / float(voxelCount - 1)) * AssembleSpan;
	float local = (progress - LeadIn - stagger) / ImpactWindow;
	if (local >= 1.0) {
		return;
	}
	local = max(local, 0.0);
	float u = hash01(index);

	if (mode == ModeGrow) {
		float t = clamp(local, 0.0, 1.0);
		float scale = cubicOut01(t);
		if (bounce > 0.0 && t > 0.7) {
			float over = (t - 0.7) / 0.3;
			scale += bounce * 0.12 * sin(over * PI) * (1.0 - over);
		}
		squash = max(0.02, scale);
		twist = (u - 0.5) * 0.35 * (1.0 - scale);
		return;
	}

	if (mode == ModeFall) {
		if (local < FallFraction) {
			float t = clamp(local / FallFraction, 0.0, 1.0);
			float remain = 1.0 - quadIn01(t);
			oy = remain * (DropHeightMin + u * DropHeightRange);
			twist = (u - 0.5) * DropTwist * remain;
			squash = 1.0 + FallSquashAmp * bounce * quadOut01(t);
		} else {
			settlePose(local, bounce, u, 0.0, ox, oy, oz, twist, squash);
		}
		return;
	}

	if (mode == ModeRise) {
		if (local < FallFraction) {
			float t = clamp(local / FallFraction, 0.0, 1.0);
			float remain = 1.0 - quadIn01(t);
			oy = -remain * (DropHeightMin + u * DropHeightRange);
			twist = (u - 0.5) * DropTwist * remain;
			squash = 1.0 + FallSquashAmp * bounce * quadOut01(t);
		} else {
			settlePose(local, bounce, u, 0.0, ox, oy, oz, twist, squash);
			oy = -oy;
		}
		return;
	}

	if (mode == ModeCircle) {
		float baseAngle = TWO_PI * ((voxelCount <= 1 ? 0.0 : float(index) / float(voxelCount - 1)) + u * 0.07);
		if (local < FallFraction) {
			float remain = approachRemain(local);
			float radius = (RingRadiusMin + u * RingRadiusRange) * remain;
			ox = cos(baseAngle) * radius;
			oz = sin(baseAngle) * radius;
			oy = 0.08 * bounce * remain;
			twist = (u - 0.5) * 1.2 * remain;
			squash = 1.0 + 0.06 * bounce * (1.0 - remain);
		} else {
			settlePose(local, bounce, u, (u - 0.5) * 0.15, ox, oy, oz, twist, squash);
		}
		return;
	}

	if (mode == ModeSpiral) {
		float base = voxelCount <= 1 ? 0.0 : float(index) / float(voxelCount - 1);
		if (local < FallFraction) {
			float remain = approachRemain(local);
			float angle = TWO_PI * (SpiralTurns * remain + base + u * 0.05);
			float radius = (RingRadiusMin + u * RingRadiusRange) * remain;
			ox = cos(angle) * radius;
			oz = sin(angle) * radius;
			oy = remain * (DropHeightMin + u * DropHeightRange);
			twist = angle * 0.12 * remain;
			squash = 1.0 + FallSquashAmp * bounce * (1.0 - remain);
		} else {
			settlePose(local, bounce, u, 0.0, ox, oy, oz, twist, squash);
		}
		return;
	}

	if (mode == ModeChaos) {
		float ux = hash01Salt(index, 1u);
		float uy = hash01Salt(index, 2u);
		float uz = hash01Salt(index, 3u);
		float ut = hash01Salt(index, 4u);
		if (local < FallFraction) {
			float remain = approachRemain(local);
			float radius = (ChaosRadiusMin + u * ChaosRadiusRange) * remain;
			ox = (ux - 0.5) * 2.0 * radius;
			oy = (uy - 0.5) * 2.0 * radius;
			oz = (uz - 0.5) * 2.0 * radius;
			twist = (ut - 0.5) * 4.0 * remain;
			squash = 1.0 + 0.12 * bounce * (1.0 - remain);
		} else {
			settlePose(local, bounce, u, (ut - 0.5) * 0.3, ox, oy, oz, twist, squash);
		}
		return;
	}

	if (mode == ModeVortex) {
		float base = voxelCount <= 1 ? 0.0 : float(index) / float(voxelCount - 1);
		if (local < FallFraction) {
			float remain = approachRemain(local);
			float angle = TWO_PI * (VortexTurns * remain + base + u * 0.08);
			float radius = (1.8 + u * 0.7) * remain;
			ox = cos(angle) * radius;
			oz = sin(angle) * radius;
			oy = remain * (DropHeightMin + u * DropHeightRange);
			twist = angle * remain;
			squash = 1.0 + FallSquashAmp * bounce * (1.0 - remain);
		} else {
			settlePose(local, bounce, u, 0.0, ox, oy, oz, twist, squash);
		}
		return;
	}

	// Unknown mode -> Fall
	if (local < FallFraction) {
		float t = clamp(local / FallFraction, 0.0, 1.0);
		float remain = 1.0 - quadIn01(t);
		oy = remain * (DropHeightMin + u * DropHeightRange);
		twist = (u - 0.5) * DropTwist * remain;
		squash = 1.0 + FallSquashAmp * bounce * quadOut01(t);
	} else {
		settlePose(local, bounce, u, 0.0, ox, oy, oz, twist, squash);
	}
}

void main() {
	float progress = u_params.x;
	float bounce = u_params.y;
	int voxelCount = int(u_params.z + 0.5);
	float dropScale = u_params.w;
	int mode = int(u_lightDir.w + 0.5);

	float ox;
	float oy;
	float oz;
	float twist;
	float squash;
	poseOffsets(progress, VENGIINSTANCEINDEX, voxelCount, bounce, mode, ox, oy, oz, twist, squash);

	float c = cos(twist);
	float s = sin(twist);
	vec3 local = a_pos;
	if (mode == ModeGrow) {
		local *= squash;
	} else {
		local.y *= squash;
		local.xz *= mix(1.0, 1.0 / max(squash, 0.2), 0.35);
	}
	vec3 rotated = vec3(c * local.x - s * local.z, local.y, s * local.x + c * local.z);
	vec3 world = a_center.xyz + rotated;
	world += vec3(ox, oy, oz) * dropScale;

	vec3 n = a_normal;
	if (mode != ModeGrow) {
		n.y /= max(squash, 0.2);
	}
	n = vec3(c * n.x - s * n.z, n.y, s * n.x + c * n.z);
	v_normal = normalize(n);
	v_lit = max(0.0, dot(v_normal, normalize(-u_lightDir.xyz)));
	v_color = a_color;
	gl_Position = u_viewprojection * vec4(world, 1.0);
}
