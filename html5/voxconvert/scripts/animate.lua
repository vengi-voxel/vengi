--
-- Animate a given scene if the nodes are named correctly.
-- Node names must contain a body part keyword and optionally a side indicator.
-- Body part keywords: belt, torso, waist, body, chest, spine, core, head,
--   foot, toe, hand, arm, shoulder, leg, thigh, hip, knee, cover, cape, cloak.
-- Side indicators: left/right or _l/_r prefix/suffix.
-- Segment indicators: _u (upper) / _l (lower) for legs (when side is already
--   determined by left/right keyword).
--
-- e.g. belt, arm_left, K_Arm_Left, right_leg, K_Leg_Right_u, shoulder_r
--
-- Model should use a right-handed system - this basically means it should look into the negative
-- z direction (and right shoulder should be along the positive x axis, y is up).
--
-- The model should have the correct parent and child relationships (a hand or arm is a child of a
-- shoulder, a foot is child of a leg, etc).
--
-- When adding new animations, check the NEW_ANIM comments and follow the instructions
--

-- TODO: add tool or other attachment (via point nodes) support for this animation script

function arguments()
	return {
		-- NEW_ANIM: add new animation ids to the enum values
		{ name = 'animation', desc = 'The animation to create', type = 'enum', enum = 'walk,jog,run,idle,wave,jump,crouch,sneak,salute,cheer,carry,work,fight,shoot,shoot-kneeling,die,fall-backward,fall-forward,tpose,all', default = 'walk'},
		{ name = 'createAnim', desc = 'Create the animation by duplicating the current animation or add to current animation', type = 'bool', default = 'true' },
		{ name = 'maxKeyFrames', desc = 'The maximum number of keyframes to create', type = 'int', default = 12, min = 1, max = 100},
		{ name = 'frameDuration', desc = 'How many frames does each key frame last', type = 'int', default = 10, min = 1, max = 1000},
		{ name = 'handAngleFactor', desc = 'How much the hand/arm should be rotated', type = 'float', default = 0.4, min = 0.0, max = 3.0},
		{ name = 'footAngleFactor', desc = 'How much the foot/leg should be rotated', type = 'float', default = 0.5, min = 0.0, max = 3.0},
		{ name = 'tposeInput', desc = 'Input model has arms in T-pose (horizontal). Arms are rotated to neutral (hanging) before animating.', type = 'bool', default = 'false' }
	}
end

function description()
	return "Animate a given scene if the nodes are named correctly. "
		.. "Node names must contain a body part keyword (belt/torso/waist/core/head/foot/toe/"
		.. "hand/arm/shoulder/leg/thigh/hip/knee/cover/cape) with optional left/right indicators. "
		.. "Supports upper/lower leg segments, and walking sticks parented to a hand. "
		.. "Supports walk, jog, run, idle, wave, jump, crouch, sneak, salute, cheer, carry, work, fight, shoot, shoot-kneeling, die, fall-backward, fall-forward and t-pose. "
		.. "Set tposeInput=true if the model's arms are extended horizontally."
end

---------------------------------------------------------------------------
-- Helper utilities
---------------------------------------------------------------------------

local function addOrGetKeyFrame(node, frame)
	return node:keyFrameForFrame(frame) or node:addKeyFrame(frame)
end

---------------------------------------------------------------------------
-- Body part identification (C++ g_scenegraph.identifyBodyPart)
---------------------------------------------------------------------------

local function identifyBodyPart(name)
	local lower = name:lower()
	if lower:find("walking stick",1,true) or lower:find("walking_stick",1,true)
		or lower:find("walkingstick",1,true) or lower:find("staff",1,true) then
		return "walking_stick"
	end
	return g_scenegraph.identifyBodyPart(name)
end

---------------------------------------------------------------------------
-- Base transform helpers.
--
-- Every animation composes DELTAS on top of the rest-pose transform so that
-- the parent-child local translations and orientations are preserved.
--
-- For T-pose input models (tposeInput=true), arm/shoulder/hand parts get
-- an additional Z rotation that brings the arms from horizontal to hanging
-- at the sides before any animation delta is applied.
---------------------------------------------------------------------------

-- Capture each node's frame-0 local translation and orientation (rest pose).
-- Must be called BEFORE clearing keyframes.
local function captureBaseTransforms(nodes)
	local base = {}
	for _, node in ipairs(nodes) do
		if node:hasKeyFrameForFrame(0) then
			local kf = node:keyFrameForFrame(0)
			local lt = kf:localTranslation()
			local lo = kf:localOrientation()
			base[node:id()] = {
				translation = { x = lt.x, y = lt.y, z = lt.z },
				orientation = lo,
				worldOrientation = kf:worldOrientation(),
			}
		end
	end
	return base
end

-- Return true if the part is an arm / shoulder / hand
local function isArmPart(part)
	return part == "left_shoulder" or part == "right_shoulder"
		or part == "left_arm" or part == "right_arm"
		or part == "left_hand" or part == "right_hand"
end

local function isLeftArm(part)
	return part == "left_shoulder" or part == "left_arm" or part == "left_hand"
end

-- In a segmented arm, rotate the shoulder, forearm and wrist independently.
local function armSegment(part, parentPart)
	if part:find("hand",1,true) then
		return "hand"
	end
	if parentPart and isArmPart(parentPart) then
		return "lower"
	end
	return "upper"
end

-- Compute the "neutral" orientation for a node.
-- For non-arm parts this is just the rest-pose orientation.
-- For arm parts of a T-pose model it additionally includes a Z rotation
-- that brings the arm from horizontal to hanging at the character's sides.
local function getNeutralQ(part, context, nodeId)
	local base = context.baseTransforms[nodeId]
	local baseQ = (base and base.orientation) or g_quat.new()

	if context.tposeInput and isArmPart(part) and armSegment(part, context.parents[nodeId]) == "upper" then
		if isLeftArm(part) then
			-- left arm extends -X, rotate +90 degree Z to hang down (-Y)
			return g_quat.rotateZ(math.pi / 2.0) * baseQ
		else
			-- right arm extends +X, rotate -90 degree Z to hang down (-Y)
			return g_quat.rotateZ(-math.pi / 2.0) * baseQ
		end
	end

	return baseQ
end

-- Compose a delta rotation on top of the keyframe's current orientation.
-- The kf was already initialized with the neutral orientation, so:
--   final = deltaQ * neutralQ
local function composeOrientation(kf, deltaQ)
	kf:setLocalOrientation(deltaQ * kf:localOrientation())
end

-- Add a translation offset to the keyframe's current translation.
-- The kf was already initialized with the base translation, so:
--   final = base + delta
local function addTranslation(kf, dx, dy, dz)
	local t = kf:localTranslation()
	kf:setLocalTranslation(t.x + dx, t.y + dy, t.z + dz)
end

-- Use the same cycle endpoints so the final frame joins the first one.
local function cycle(keyframe, context)
	return keyframe / math.max(1, context.maxKeyFrames - 1)
end

local function smoothstep(a, b, x)
	local t = math.max(0, math.min(1, (x-a)/(b-a)))
	return t*t*(3-2*t)
end

local function leftSide(part)
	return part:sub(1, 5) == "left_"
end

-- Solve the sagittal-plane leg chain. The knee always bends backwards,
-- while the ankle compensates to keep the foot flat on the support phase.
local function legAngles(forward, down, upper, lower)
	if down >= upper+lower and math.abs(forward) < 0.001 then return 0, 0 end
	local length = math.sqrt(forward*forward + down*down)
	local reach = math.max(math.abs(upper-lower)+0.01, math.min(upper+lower-0.01, length))
	local knee = -math.acos(math.max(-1, math.min(1, (reach*reach-upper*upper-lower*lower)/(2*upper*lower))))
	local hip = math.atan(forward,down) - math.atan(lower*math.sin(knee), upper+lower*math.cos(knee))
	return hip, knee
end

local function gaitPose(t, context, running, sneaking, sprinting)
	local length = context.upperLength + context.lowerLength
	local stride = math.min(length*0.42, length*context.footAngleFactor*(running and 0.88 or 0.62))
	local stance = running and 0.43 or 0.62
	if sprinting then
		stride = math.min(length*0.53, length*context.footAngleFactor*1.12)
		stance = 0.36
	elseif sneaking then
		stride = stride*0.68
		stance = 0.74
	end
	local rootDrop = length - math.sqrt(math.max(1, length*length-stride*stride)) + length*0.025
	local phase = t*2*math.pi
	local vertical = -rootDrop + length*0.014*(1-math.cos(phase*2))
	if sneaking then vertical = vertical-length*0.18 end
	if running then
		-- Compress during stance and peak between contacts, with one rise per step.
		local flightPhase = (stance+0.5)*math.pi*2
		local bob = length*(sprinting and 0.025 or 0.018)
		vertical = -rootDrop + bob*(math.cos(phase*2-flightPhase)-math.cos(flightPhase))
	end
	return stride, stance, vertical, phase
end

-- Keep the upper arm relaxed and hold the stick in front with a bent elbow.
local function staffArmPose(kf, segment, side, swing, lift)
	if segment == "upper" then
		composeOrientation(kf,g_quat.rotateX(0.20-0.10*swing)*g_quat.rotateZ(side*0.06))
	elseif segment == "lower" then
		composeOrientation(kf,g_quat.rotateX(0.95+0.26*lift))
	end
end

local function locomotion(node, kf, part, keyframe, context, running, sneaking, sprinting)
	local t = cycle(keyframe, context)
	local stride, stance, vertical, phase = gaitPose(t, context, running, sneaking, sprinting)
	local side = leftSide(part) and -1 or 1
	local step = (t + (side < 0 and 0.5 or 0)) % 1
	local swing = math.cos(step*2*math.pi)
	local parentPart = context.parts[node:parentId()]

	if part == "torso" then
		if parentPart ~= "torso" then
			addTranslation(kf, context.upperLength*0.018*math.sin(phase), vertical, 0)
			composeOrientation(kf, g_quat.rotateY(0.035*math.cos(phase)) * g_quat.rotateZ(0.022*math.sin(phase)))
			if not context.separateTorso then
				composeOrientation(kf, g_quat.rotateX(sneaking and -0.25 or (sprinting and -0.21 or (running and -0.10 or -0.025))))
			end
		else
			composeOrientation(kf, g_quat.rotateX(sneaking and -0.32 or (sprinting and -0.25 or (running and -0.13 or -0.025))) *
				g_quat.rotateY(-(running and 0.16 or 0.07)*math.cos(phase)) *
				g_quat.rotateZ(-0.035*math.sin(phase)))
		end
	elseif part == "head" then
		composeOrientation(kf, g_quat.rotateX((sneaking and 0.25 or (sprinting and 0.20 or (running and 0.10 or 0.015)))+0.025*math.cos(phase*2)) *
			g_quat.rotateY(0.045*math.cos(phase)))
	elseif part == "cover" then
		composeOrientation(kf, g_quat.rotateX((running and 0.10 or 0.025)*math.sin(phase-0.5)))
	elseif isArmPart(part) then
		local segment = armSegment(part, parentPart)
		if context.staffArms[node:id()] then
			local lift = 0
			if step >= stance then
				lift = math.sin(math.pi*(step-stance)/(1-stance))^2
			end
			staffArmPose(kf,segment,side,swing,lift)
		elseif segment == "upper" then
			composeOrientation(kf, g_quat.rotateX((sneaking and 0.30 or 0)-context.handAngleFactor*(sprinting and 2.15 or (running and 1.65 or 0.88))*swing) *
				g_quat.rotateZ(side*(running and 0.12 or 0.055)))
		elseif segment == "lower" then
			-- Elbows flex forward, particularly during the forward pump.
			local bend = sneaking and (0.55+0.08*swing) or (sprinting and (1.15+0.35*swing) or (running and (0.95+0.38*swing) or (0.27+0.13*swing)))
			composeOrientation(kf, g_quat.rotateX(bend))
		else
			composeOrientation(kf, g_quat.rotateX(-0.07*swing) *
				g_quat.rotateY(side*0.06*math.sin(phase)))
		end
	elseif part:find("leg", 1, true) or part:find("knee", 1, true) or part:find("foot", 1, true)
		or part:find("toe", 1, true) then
		local forward, lift, pitch
		if step < stance then
			local progress = step/stance
			forward = stride*(1-2*progress)
			lift = 0
			pitch = -0.24*smoothstep(0.72,1,progress)
				+ 0.12*(1-smoothstep(0,0.2,progress))
		else
			local progress = (step-stance)/(1-stance)
			forward = stride*(-1+2*smoothstep(0,1,progress))
			lift = (context.upperLength+context.lowerLength)*(sneaking and 0.075 or (sprinting and 0.30 or (running and 0.22 or 0.105)))*math.sin(math.pi*progress)^2
			pitch = -0.24*(1-smoothstep(0,0.35,progress)) + 0.12*smoothstep(0.72,1,progress)
				+ 0.20*math.sin(math.pi*progress)
		end
		local hip, knee = legAngles(forward, context.upperLength+context.lowerLength+vertical-lift,
			context.upperLength, context.lowerLength)
		if part:find("upper_leg",1,true) then
			composeOrientation(kf, g_quat.rotateX(hip))
		elseif part:find("lower_leg",1,true) or part:find("knee",1,true) then
			composeOrientation(kf, g_quat.rotateX(knee))
		elseif part:find("foot",1,true) then
			local angle = hip
			if parentPart and (parentPart:find("leg",1,true) or parentPart:find("knee",1,true)) then
				angle = pitch-hip-knee
			end
			composeOrientation(kf, g_quat.rotateX(angle))
		else
			composeOrientation(kf, g_quat.rotateX(pitch*0.35))
		end
	end
end

local function walkAnimation(node, kf, part, keyframe, context)
	locomotion(node, kf, part, keyframe, context, false)
end

local function jogAnimation(node, kf, part, keyframe, context)
	locomotion(node, kf, part, keyframe, context, true)
end

local function runAnimation(node, kf, part, keyframe, context)
	locomotion(node, kf, part, keyframe, context, true, false, true)
end

local function sneakAnimation(node, kf, part, keyframe, context)
	locomotion(node, kf, part, keyframe, context, false, true)
end

local function idleAnimation(node, kf, part, keyframe, context)
	local phase = cycle(keyframe,context)*2*math.pi
	local breath = math.sin(phase)
	local shift = math.sin(phase+0.7)
	local parentPart = context.parts[node:parentId()]
	if part == "torso" then
		if parentPart ~= "torso" then
			addTranslation(kf, context.upperLength*0.018*shift, context.upperLength*0.012*breath, 0)
			composeOrientation(kf, g_quat.rotateZ(0.015*shift))
		else
			composeOrientation(kf, g_quat.rotateX(0.025*breath) * g_quat.rotateY(0.025*shift))
		end
	elseif part == "head" then
		composeOrientation(kf, g_quat.rotateY(0.12*math.sin(phase))*g_quat.rotateX(0.035*math.sin(2*phase)))
	elseif isArmPart(part) then
		local side = leftSide(part) and -1 or 1
		local segment = armSegment(part,parentPart)
		if context.staffArms[node:id()] then
			staffArmPose(kf,segment,side,0.10*shift,0)
		elseif segment == "upper" then
			composeOrientation(kf, g_quat.rotateZ(side*(0.045+0.018*breath)) * g_quat.rotateX(0.025*shift))
		elseif segment == "lower" then
			composeOrientation(kf, g_quat.rotateX(0.10+0.035*breath))
		else
			composeOrientation(kf, g_quat.rotateZ(side*0.025*shift))
		end
	end
end

local function waveAnimation(node, kf, part, keyframe, context)
	local t = cycle(keyframe,context)
	local raise = smoothstep(0,0.18,t)*(1-smoothstep(0.78,1,t))
	local swing = math.sin(t*math.pi*8)*raise
	local parentPart = context.parts[node:parentId()]
	if isArmPart(part) and not leftSide(part) then
		local segment = armSegment(part,parentPart)
		if segment == "upper" then
			composeOrientation(kf, g_quat.rotateZ(raise*1.35+0.12*swing) * g_quat.rotateX(raise*0.35))
		elseif segment == "lower" then
			composeOrientation(kf, g_quat.rotateZ(raise*(1.15+0.27*math.sin(t*math.pi*8))))
		else
			composeOrientation(kf, g_quat.rotateZ(0.18*swing)*g_quat.rotateY(0.15*raise))
		end
	elseif part == "torso" then
		if parentPart ~= "torso" then
			addTranslation(kf, -context.upperLength*0.04*raise, 0, 0)
		else
			composeOrientation(kf, g_quat.rotateZ(-0.055*raise)*g_quat.rotateY(0.07*raise))
		end
	elseif part == "head" then
		composeOrientation(kf, g_quat.rotateY(-0.17*raise)*g_quat.rotateZ(0.04*swing))
	end
end

local function jumpAnimation(node, kf, part, keyframe, context)
	local t = cycle(keyframe,context)
	local length = context.upperLength+context.lowerLength
	local anticipation = smoothstep(0,0.18,t)*(1-smoothstep(0.18,0.29,t))
	local land = smoothstep(0.70,0.80,t)*(1-smoothstep(0.80,1,t))
	local air = math.max(0, math.min(1, (t-0.29)/0.41))
	local flight = 4*air*(1-air)
	local crouch = anticipation*0.16 + land*0.19
	local tuck = flight*0.16
	local parentPart = context.parts[node:parentId()]
	if part == "torso" then
		if parentPart ~= "torso" then
			addTranslation(kf, 0, length*(flight*0.34-crouch), 0)
		else
			composeOrientation(kf, g_quat.rotateX(-0.25*(anticipation+land)+0.06*flight))
		end
	elseif part == "head" then
		composeOrientation(kf, g_quat.rotateX(0.10*(anticipation+land)))
	elseif isArmPart(part) then
		local segment = armSegment(part,parentPart)
		if segment == "upper" then
			composeOrientation(kf, g_quat.rotateX(-0.8*anticipation+1.55*flight-0.30*land) *
				g_quat.rotateZ((leftSide(part) and -1 or 1)*0.20*flight))
		elseif segment == "lower" then
			composeOrientation(kf, g_quat.rotateX(0.65*flight+0.25*land))
		end
	elseif part:find("leg",1,true) or part:find("knee",1,true) or part:find("foot",1,true) then
		local hip,knee = legAngles(length*0.055*flight, length*(1-crouch-tuck), context.upperLength, context.lowerLength)
		if part:find("upper_leg",1,true) then
			composeOrientation(kf,g_quat.rotateX(hip))
		elseif part:find("lower_leg",1,true) or part:find("knee",1,true) then
			composeOrientation(kf,g_quat.rotateX(knee))
		elseif parentPart and parentPart:find("leg",1,true) then
			composeOrientation(kf,g_quat.rotateX(-hip-knee))
		end
	end
end

-- Keep the feet on the ground while lowering the pelvis.
local function bendLegs(node, kf, part, context, drop, forward)
	local parentPart = context.parts[node:parentId()]
	local length = context.upperLength+context.lowerLength
	local hip, knee = legAngles(forward or 0, length*(1-drop), context.upperLength, context.lowerLength)
	if part:find("upper_leg",1,true) then
		composeOrientation(kf, g_quat.rotateX(hip))
	elseif part:find("lower_leg",1,true) or part:find("knee",1,true) then
		composeOrientation(kf, g_quat.rotateX(knee))
	elseif part:find("foot",1,true) and parentPart and parentPart:find("leg",1,true) then
		composeOrientation(kf, g_quat.rotateX(-hip-knee))
	end
end

local function crouchAnimation(node, kf, part, keyframe, context)
	local t = cycle(keyframe,context)
	local crouch = smoothstep(0,0.28,t)*(1-smoothstep(0.72,1,t))
	local parentPart = context.parts[node:parentId()]
	if part == "torso" then
		if parentPart ~= "torso" then
			addTranslation(kf, 0, -(context.upperLength+context.lowerLength)*0.34*crouch, 0)
		else
			composeOrientation(kf, g_quat.rotateX(-0.45*crouch))
		end
	elseif part == "head" then
		composeOrientation(kf, g_quat.rotateX(0.33*crouch))
	elseif isArmPart(part) then
		local segment = armSegment(part,parentPart)
		if segment == "upper" then
			composeOrientation(kf, g_quat.rotateX(0.60*crouch))
		elseif segment == "lower" then
			composeOrientation(kf, g_quat.rotateX(0.50*crouch))
		end
	else
		bendLegs(node,kf,part,context,0.34*crouch)
	end
end

local function saluteAnimation(node, kf, part, keyframe, context)
	local t = cycle(keyframe,context)
	local raise = smoothstep(0,0.22,t)*(1-smoothstep(0.72,1,t))
	local parentPart = context.parts[node:parentId()]
	if isArmPart(part) and not leftSide(part) then
		local segment = armSegment(part,parentPart)
		if segment == "upper" then
			composeOrientation(kf, g_quat.rotateZ(raise*2.15)*g_quat.rotateX(raise*0.60))
		elseif segment == "lower" then
			composeOrientation(kf, g_quat.rotateZ(raise*1.90)*g_quat.rotateX(0.36*raise))
		else
			composeOrientation(kf, g_quat.rotateY(-0.18*raise))
		end
	elseif part == "head" then
		composeOrientation(kf, g_quat.rotateY(-0.10*raise)*g_quat.rotateX(0.06*raise))
	end
end

local function cheerAnimation(node, kf, part, keyframe, context)
	local t = cycle(keyframe,context)
	local raise = smoothstep(0,0.20,t)*(1-smoothstep(0.80,1,t))
	local pulse = math.sin(6*math.pi*t)*raise
	local dip = raise*(0.055+0.035*math.cos(6*math.pi*t))
	local parentPart = context.parts[node:parentId()]
	if part == "torso" then
		if parentPart ~= "torso" then
			addTranslation(kf, 0, -(context.upperLength+context.lowerLength)*dip, 0)
		else
			composeOrientation(kf, g_quat.rotateZ(0.06*pulse))
		end
	elseif part == "head" then
		composeOrientation(kf, g_quat.rotateX(-0.12*raise)*g_quat.rotateY(0.10*pulse))
	elseif isArmPart(part) then
		local segment = armSegment(part,parentPart)
		local side = leftSide(part) and -1 or 1
		if segment == "upper" then
			composeOrientation(kf, g_quat.rotateZ(side*(2.45*raise+0.18*pulse))*g_quat.rotateX(0.18*raise))
		elseif segment == "lower" then
			composeOrientation(kf, g_quat.rotateX(0.48*raise+0.20*pulse))
		else
			composeOrientation(kf, g_quat.rotateZ(side*0.12*pulse))
		end
	else
		bendLegs(node,kf,part,context,dip)
	end
end

-- Walk with the arms held in front of the chest to support a load.
local function carryAnimation(node, kf, part, keyframe, context)
	local t = cycle(keyframe,context)
	local phase = t*2*math.pi
	local parentPart = context.parts[node:parentId()]
	if isArmPart(part) then
		local segment = armSegment(part,parentPart)
		local side = leftSide(part) and -1 or 1
		if segment == "upper" then
			composeOrientation(kf, g_quat.rotateX(0.35+0.025*math.sin(phase))*g_quat.rotateZ(side*0.06))
		elseif segment == "lower" then
			composeOrientation(kf, g_quat.rotateX(1.05+0.035*math.sin(phase)))
		else
			composeOrientation(kf, g_quat.rotateX(-0.12))
		end
	elseif part == "torso" and parentPart == "torso" then
		composeOrientation(kf, g_quat.rotateX(-0.05+0.015*math.sin(phase)))
	elseif part == "head" then
		composeOrientation(kf, g_quat.rotateX(0.10+0.025*math.sin(phase)))
	else
		locomotion(node,kf,part,keyframe,context,false)
	end
end

-- A repeated tool stroke with anticipation, impact and recovery.
local function workAnimation(node, kf, part, keyframe, context)
	local t = cycle(keyframe,context)
	local lift = smoothstep(0,0.37,t)*(1-smoothstep(0.37,0.53,t))
	local impact = smoothstep(0.37,0.53,t)*(1-smoothstep(0.53,0.90,t))
	local dip = 0.06+0.09*impact
	local parentPart = context.parts[node:parentId()]
	if part == "torso" then
		if parentPart ~= "torso" then
			addTranslation(kf, 0, -(context.upperLength+context.lowerLength)*dip, 0)
		else
			composeOrientation(kf, g_quat.rotateX(-0.18-0.18*impact+0.12*lift)*g_quat.rotateY(-0.16*lift+0.13*impact))
		end
	elseif part == "head" then
		composeOrientation(kf, g_quat.rotateX(0.15+0.12*impact))
	elseif isArmPart(part) then
		local segment = armSegment(part,parentPart)
		if leftSide(part) then
			if segment == "upper" then composeOrientation(kf,g_quat.rotateX(0.25)*g_quat.rotateZ(-0.12)) end
			if segment == "lower" then composeOrientation(kf,g_quat.rotateX(0.75)) end
		elseif segment == "upper" then
			composeOrientation(kf,g_quat.rotateX(0.45+1.35*lift-0.25*impact)*g_quat.rotateZ(0.14+0.28*lift))
		elseif segment == "lower" then
			composeOrientation(kf,g_quat.rotateX(0.48+0.55*lift-0.35*impact))
		else
			composeOrientation(kf,g_quat.rotateX(-0.12-0.20*impact))
		end
	else
		bendLegs(node,kf,part,context,dip)
	end
end

local function fightAnimation(node, kf, part, keyframe, context)
	local t = cycle(keyframe,context)
	local side = leftSide(part) and -1 or 1
	local phase = t*2*math.pi
	local step = (t + (side < 0 and 0.5 or 0)) % 1
	local punch = smoothstep(0.10,0.22,step)*(1-smoothstep(0.27,0.46,step))
	local twist = math.sin(phase)
	local drop = 0.13+0.035*math.cos(phase*2)
	local parentPart = context.parts[node:parentId()]
	if part == "torso" then
		if parentPart ~= "torso" then
			addTranslation(kf, context.upperLength*0.055*twist, -(context.upperLength+context.lowerLength)*drop, 0)
			composeOrientation(kf,g_quat.rotateY(0.08*twist))
		else
			composeOrientation(kf,g_quat.rotateX(-0.15)*g_quat.rotateY(0.26*twist))
		end
	elseif part == "head" then
		composeOrientation(kf,g_quat.rotateX(0.12)*g_quat.rotateY(-0.15*twist))
	elseif isArmPart(part) then
		local segment = armSegment(part,parentPart)
		if segment == "upper" then
			composeOrientation(kf,g_quat.rotateX(0.45+1.05*punch)*g_quat.rotateZ(side*(0.16-0.09*punch)))
		elseif segment == "lower" then
			composeOrientation(kf,g_quat.rotateX(1.25*(1-punch)+0.15))
		else
			composeOrientation(kf,g_quat.rotateX(-0.12*(1-punch)))
		end
	else
		bendLegs(node,kf,part,context,drop,side*(context.upperLength+context.lowerLength)*0.12)
	end
end

local function shootPose(node, kf, part, keyframe, context, kneeling)
	local t = cycle(keyframe,context)
	local shot = (t*3+0.5)%1
	local recoil = smoothstep(0,0.08,shot)*(1-smoothstep(0.08,0.38,shot))
	local left = leftSide(part)
	local parentPart = context.parts[node:parentId()]
	local drop = 0.045
	if part == "torso" then
		if parentPart ~= "torso" then
			local offset = kneeling and context.lowerLength or (context.upperLength+context.lowerLength)*drop
			addTranslation(kf, 0, -offset, 0)
		else
			composeOrientation(kf,g_quat.rotateX(-0.06+0.035*recoil))
		end
	elseif part == "head" then
		composeOrientation(kf,g_quat.rotateX(0.06-0.035*recoil))
	elseif isArmPart(part) then
		local segment = armSegment(part,parentPart)
		local yaw = left and -0.90 or 0.75
		if segment == "upper" then
			composeOrientation(kf,g_quat.rotateY(yaw)*g_quat.rotateX(1.28+0.10*recoil))
		elseif segment == "lower" then
			composeOrientation(kf,g_quat.rotateX(0.35+0.10*recoil))
		else
			composeOrientation(kf,g_quat.rotateZ(yaw))
		end
	elseif kneeling then
		if part:find("upper_leg",1,true) then
			composeOrientation(kf,g_quat.rotateX(left and math.pi/2 or 0))
		elseif part:find("lower_leg",1,true) or part:find("knee",1,true) then
			composeOrientation(kf,g_quat.rotateX(-math.pi/2))
		elseif part:find("foot",1,true) then
			composeOrientation(kf,g_quat.rotateX(left and 0 or math.pi/2))
		end
	else
		bendLegs(node,kf,part,context,drop)
	end
end

local function shootAnimation(node, kf, part, keyframe, context)
	shootPose(node,kf,part,keyframe,context,false)
end

local function shootKneelingAnimation(node, kf, part, keyframe, context)
	shootPose(node,kf,part,keyframe,context,true)
end

-- Fall clips finish on the ground, retaining the impact pose at the final frame.
local function fallAnimation(node, kf, part, keyframe, context, direction)
	local t = cycle(keyframe,context)
	local dying = direction == 0
	local fall = smoothstep(dying and 0.25 or 0.08,0.68,t)
	local impact = smoothstep(0.60,0.72,t)*(1-smoothstep(0.72,0.92,t))
	local settle = smoothstep(0.72,1,t)
	local anticipation = smoothstep(0,dying and 0.25 or 0.10,t)*(1-fall)
	local length = context.upperLength+context.lowerLength
	local side = leftSide(part) and -1 or 1
	local parentPart = context.parts[node:parentId()]
	local angle = fall*math.pi/2
	if part == "torso" then
		if parentPart ~= "torso" then
			local height = dying and context.fallSideHeight or context.fallHeight
			local drop = math.max(0,length+context.footHeight-height)*(1-math.cos(angle))
			local displacement = length*0.52*math.sin(angle)
			addTranslation(kf, dying and -displacement or 0, -drop-length*(0.08*anticipation+0.025*impact),
				direction*displacement)
			if dying then
				composeOrientation(kf,g_quat.rotateZ(angle)*g_quat.rotateY(0.12*fall))
			else
				composeOrientation(kf,g_quat.rotateX(direction*angle))
			end
		else
			composeOrientation(kf,g_quat.rotateX(-0.25*anticipation+direction*0.10*impact))
		end
	elseif part == "head" then
		composeOrientation(kf,g_quat.rotateX(0.20*anticipation-direction*0.16*impact-0.06*settle)
			*g_quat.rotateZ(dying and 0.12*settle or 0))
	elseif isArmPart(part) then
		local segment = armSegment(part,parentPart)
		local brace = smoothstep(0.05,0.40,t)*(1-smoothstep(0.68,1,t))
		if segment == "upper" then
			if direction < 0 then
				composeOrientation(kf,g_quat.rotateX(2.35*fall+0.40*brace)*g_quat.rotateZ(side*0.17*fall))
			elseif direction > 0 then
				composeOrientation(kf,g_quat.rotateZ(side*(0.8*brace+0.65*settle))*g_quat.rotateX(0.55*brace))
			else
				composeOrientation(kf,g_quat.rotateZ(side*(0.18*fall+0.15*settle))*g_quat.rotateX(0.27*brace))
			end
		elseif segment == "lower" then
			composeOrientation(kf,g_quat.rotateX(0.55*brace+0.25*impact+0.13*settle))
		end
	elseif part:find("upper_leg",1,true) then
		composeOrientation(kf,g_quat.rotateX(0.40*anticipation+0.42*impact+0.12*settle)
			*g_quat.rotateZ(side*0.12*settle))
	elseif part:find("lower_leg",1,true) or part:find("knee",1,true) then
		composeOrientation(kf,g_quat.rotateX(-0.65*anticipation-0.55*impact-(dying and 0.28 or 0.10)*settle))
	end
end

local function dieAnimation(node, kf, part, keyframe, context)
	fallAnimation(node,kf,part,keyframe,context,0)
end

local function fallBackwardAnimation(node, kf, part, keyframe, context)
	fallAnimation(node,kf,part,keyframe,context,1)
end

local function fallForwardAnimation(node, kf, part, keyframe, context)
	fallAnimation(node,kf,part,keyframe,context,-1)
end

---------------------------------------------------------------------------
-- T-Pose
--
-- Creates a standard T-pose animation. Only needs a single keyframe.
-- Arms are forced horizontal; everything else keeps the rest pose.
-- Compose the outward rotation with each arm's rest orientation.
---------------------------------------------------------------------------
local function tposeAnimation(node, kf, part, keyframe, context)
	-- T-pose only needs frame 0
	if keyframe > 0 or context.tposeInput then
		return
	end

	if not isArmPart(part) or armSegment(part, context.parts[node:parentId()]) ~= "upper" then
		return
	end
	if not isLeftArm(part) then
		-- arm straight out to the right: rotate +90 degrees around Z
		composeOrientation(kf, g_quat.rotateZ(math.pi / 2.0))
	else
		-- arm straight out to the left: rotate -90 degrees around Z
		composeOrientation(kf, g_quat.rotateZ(-math.pi / 2.0))
	end
	-- Everything else: keep the base orientation and translation (already initialized)
end

---------------------------------------------------------------------------
-- All animation: create each motion as a separate named animation.
---------------------------------------------------------------------------
local animationMapping = {
	walk = walkAnimation,
	jog = jogAnimation,
	run = runAnimation,
	idle = idleAnimation,
	wave = waveAnimation,
	jump = jumpAnimation,
	crouch = crouchAnimation,
	sneak = sneakAnimation,
	salute = saluteAnimation,
	cheer = cheerAnimation,
	carry = carryAnimation,
	work = workAnimation,
	fight = fightAnimation,
	shoot = shootAnimation,
	["shoot-kneeling"] = shootKneelingAnimation,
	die = dieAnimation,
	["fall-backward"] = fallBackwardAnimation,
	["fall-forward"] = fallForwardAnimation,
	tpose = tposeAnimation,
}

-- Check if the animation is valid by checking if it is in the enum of the arguments
local function isValidAnimation(animation)
	local args = arguments()
	for _, arg in ipairs(args) do
		if arg.name == "animation" then
			for name in arg.enum:gmatch("[^,]+") do
				if name == animation then return true end
			end
		end
	end
	return false
end

-- Remove all keyframes except the first one for a given node
local function clearKeyFrames(node)
	local count = node:numKeyFrames()
	for i = count - 1, 1, -1 do
		node:removeKeyFrame(i)
	end
end

local function createAnimation(nodes, context, animName, animFunc)
	if context.createAnim then
		if not g_scenegraph.hasAnimation(animName) then
			g_scenegraph.duplicateAnimation(context.sourceAnimation, animName)
		end
		g_scenegraph.setAnimation(animName)
	end

	if context.createAnim then
		-- Clear pre-existing keyframes so the animation is rebuilt from scratch
		for _, node in ipairs(nodes) do
			clearKeyFrames(node)
		end
	end

	local maxKF = context.maxKeyFrames
	-- t-pose only needs 1 keyframe
	if animName == "tpose" then
		maxKF = 1
	end

	-- Preserve the input orientation for a T-pose output.
	local applyNeutral = (animName ~= "tpose")

	for _, node in ipairs(nodes) do
		local part = identifyBodyPart(node:name())
		if part ~= nil then
			-- Compute the neutral orientation used to initialize each keyframe
			local base = context.baseTransforms[node:id()]
			local neutralQ
			if applyNeutral then
				neutralQ = getNeutralQ(part, context, node:id())
			else
				neutralQ = (base and base.orientation) or g_quat.new()
			end

			for keyframe = 0, maxKF - 1 do
				local frame = keyframe * context.frameDuration
				local kf = addOrGetKeyFrame(node, frame)

				-- Initialize keyframe with base translation and neutral orientation
				if base then
					kf:setLocalTranslation(
						base.translation.x, base.translation.y, base.translation.z)
				end
				kf:setLocalOrientation(neutralQ)

				-- Apply animation-specific deltas
				animFunc(node, kf, part, keyframe, context)
			end
		end
	end
	if #context.staffs > 0 and (animName == "walk" or animName == "jog" or animName == "run" or animName == "sneak" or animName == "idle") then
		g_scenegraph.updateTransforms()
		for _, staff in ipairs(context.staffs) do
			local base = context.baseTransforms[staff:id()]
			local side = context.staffSides[staff:id()]
			for keyframe=0,maxKF-1 do
				local kf = staff:keyFrameForFrame(keyframe*context.frameDuration)
				local parentQ = kf:worldOrientation()*g_quat.conjugate(kf:localOrientation())
				local t = cycle(keyframe,context)+(side == "left" and 0.5 or 0)
				local angle=(animName == "idle" and 0 or (animName == "run" and 0.25 or 0.16))*math.cos(t*2*math.pi)
				local q = g_quat.conjugate(parentQ)*base.worldOrientation*g_quat.rotateX(angle)
				kf:setLocalOrientation(q)
				-- Shift the grip along the shaft as the bent elbow raises the hand.
				local offset = context.upperLength*0.45
				local x = 2*(q.x*q.y-q.z*q.w)
				local y = 1-2*(q.x*q.x+q.z*q.z)
				local z = 2*(q.y*q.z+q.x*q.w)
				kf:setLocalTranslation(base.translation.x-offset*x,base.translation.y-offset*y,base.translation.z-offset*z)
			end
		end
	end
end

function main(_, _, _, animation, createAnim, maxKeyFrames, frameDuration, handAngleFactor, footAngleFactor, tposeInput)
	if not isValidAnimation(animation) then
		error("Unknown animation: " .. animation)
	end

	local context = {
		createAnim = createAnim,
		animation = animation,
		maxKeyFrames = maxKeyFrames,
		frameDuration = frameDuration,
		handAngleFactor = handAngleFactor,
		footAngleFactor = footAngleFactor,
		tposeInput = tposeInput,
		baseTransforms = {},
	}

	-- Collect all nodes that can be animated
	local animatableNodes = {}
	local allNodeIds = g_scenegraph.nodeIds()
	for _, nodeId in ipairs(allNodeIds) do
		local node = g_scenegraph.get(nodeId)
		if node:isModel() or node:isReference() or node:isPoint() then
			local part = identifyBodyPart(node:name())
			if part ~= nil then
				animatableNodes[#animatableNodes + 1] = node
			else
				g_log.info(
					"Skipping " .. node:name() .. ": name not recognized. "
					.. "Node name must contain a body part keyword (belt/torso/waist/core/"
					.. "head/foot/toe/hand/arm/shoulder/leg/thigh/hip/knee/cover/cape) "
					.. "with optional left/right indicators."
				)
			end
		end
	end

	context.sourceAnimation = g_scenegraph.activeAnimation()
	g_scenegraph.updateTransforms()
	context.baseTransforms = captureBaseTransforms(animatableNodes)
	context.parts, context.parents = {}, {}
	for _, node in ipairs(animatableNodes) do context.parts[node:id()] = identifyBodyPart(node:name()) end
	context.staffs, context.staffArms, context.staffSides = {}, {}, {}
	for _, node in ipairs(animatableNodes) do
		if context.parts[node:id()] == "walking_stick" and context.baseTransforms[node:id()] then
			context.staffs[#context.staffs+1] = node
			local parentId = node:parentId()
			local parentPart = context.parts[parentId]
			context.staffSides[node:id()] = parentPart and leftSide(parentPart) and "left" or "right"
			while parentPart and isArmPart(parentPart) do
				context.staffArms[parentId] = true
				parentId = g_scenegraph.get(parentId):parentId()
				parentPart = context.parts[parentId]
			end
		end
	end
	local upper, lower, upperCount, lowerCount = 0, 0, 0, 0
	local rigScale = 1
	local headDepth, headWidth, footHeight = 0, 0, 0
	for _, node in ipairs(animatableNodes) do
		local id = node:id()
		local part = context.parts[id]
		local parentPart = context.parts[node:parentId()]
		context.parents[id] = parentPart
		if part == "torso" and parentPart == "torso" then context.separateTorso = true end
		local base = context.baseTransforms[id]
		if base then
			local t = base.translation
			local length = math.sqrt(t.x*t.x+t.y*t.y+t.z*t.z)
			if part:find("lower_leg",1,true) and length > 0.1 then
				upper, upperCount = upper+length, upperCount+1
			elseif part:find("foot",1,true) and parentPart and parentPart:find("lower_leg",1,true) and length > 0.1 then
				lower, lowerCount = lower+length, lowerCount+1
			end
			if node:isModel() then
				local region = node:region()
				if part == "torso" then
					rigScale = math.max(rigScale, region:height()*0.5)
				elseif part == "head" then
					headDepth = math.max(headDepth,region:depth())
					headWidth = math.max(headWidth,region:width())
				elseif part:find("foot",1,true) then
					footHeight = math.max(footHeight,region:height())
				end
			end
		end
	end
	context.upperLength = upperCount > 0 and upper/upperCount or rigScale
	context.lowerLength = lowerCount > 0 and lower/lowerCount or context.upperLength
	local length = context.upperLength+context.lowerLength
	context.fallHeight = headDepth > 0 and headDepth*0.5 or length*0.45
	context.fallSideHeight = headWidth > 0 and headWidth*0.5+length*0.12 or length*0.55
	context.footHeight = footHeight > 0 and footHeight or length*0.20
	if animation == "all" then
		-- Create each animation type as a separate named animation
		for name, func in pairs(animationMapping) do
			createAnimation(animatableNodes, context, name, func)
		end
	else
		local animFunc = animationMapping[animation]
		if animFunc == nil then
			error("No animation callback registered for: " .. animation)
		end
		createAnimation(animatableNodes, context, animation, animFunc)
	end

	g_scenegraph.updateTransforms()
end
