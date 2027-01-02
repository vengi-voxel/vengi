-- Y is up, the animal faces -Z. Legs have downward upper/lower segments and
-- their feet are parented to the lower legs. See animal.lua for the rig.
local clips = {"rest", "idle", "walk", "trot", "run", "jump", "graze", "die"}
local durations = {rest=1, idle=61, walk=33, trot=23, run=17, jump=37, graze=73, die=43}

function description()
	return "Animate a quadruped rig with walk, trot, gallop, idle, jump, graze, die and rest animations. "
		.. "Uses Body, Neck, Head, Tail and Front/Hind_Leg_Left/Right_u/_l/_foot nodes."
end

function arguments()
	return {
		{ name="animation", type="enum", enum=table.concat(clips,",")..",all", default="all", desc="Animation to create" },
		{ name="createAnim", type="bool", default="true", desc="Create named animations" },
		{ name="maxKeyFrames", type="int", default="0", min="0", max="100", desc="Keyframe count (0 uses the clip duration)" },
		{ name="frameDuration", type="int", default="1", min="1", max="1000", desc="Frames between keyframes" },
		{ name="stride", type="float", default="1", min="0.25", max="1.5", desc="Stride length factor" }
	}
end

local function capture(node)
	local kf = node:keyFrameForFrame(0)
	return {node=node, translation=kf:localTranslation(), orientation=kf:localOrientation(), scale=kf:localScale()}
end

local function pose(base, frame, pitch, yaw, roll, height, shiftX, shiftZ)
	local node, t = base.node, base.translation
	local kf = node:keyFrameForFrame(frame) or node:addKeyFrame(frame)
	kf:setLocalTranslation(t.x+(shiftX or 0),t.y+(height or 0),t.z+(shiftZ or 0))
	kf:setLocalOrientation(base.orientation*g_quat.rotateX(pitch or 0)*g_quat.rotateY(yaw or 0)*g_quat.rotateZ(roll or 0))
	kf:setLocalScale(base.scale)
end

local function length(t)
	return math.sqrt(t.x*t.x+t.y*t.y+t.z*t.z)
end

-- Solve the two bone leg in the sagittal plane, keeping the paw parallel to the ground.
local function legPose(leg, frame, forward, down)
	local a,b = leg.a,leg.b
	local distance = math.sqrt(forward*forward+down*down)
	distance = math.max(math.abs(a-b)+0.001,math.min(a+b-0.001,distance))
	local direction = math.atan(forward,down)
	local bend = -math.acos(math.max(-1,math.min(1,(distance*distance-a*a-b*b)/(2*a*b))))
	local hip = direction-math.atan(b*math.sin(bend),a+b*math.cos(bend))
	pose(leg.upper,frame,hip)
	pose(leg.lower,frame,bend)
	pose(leg.foot,frame,-hip-bend)
end

local gaits = {
	walk = {stance=0.72, step=0.40, lift=0.13, bob=0.022, offsets={0,0.5,0.75,0.25}},
	trot = {stance=0.58, step=0.56, lift=0.22, bob=0.036, offsets={0,0.5,0.5,0}},
	run = {stance=0.30, step=0.75, lift=0.33, bob=0.065, offsets={0.45,0.60,0,0.15}}
}

local function smooth(t)
	t = math.max(0,math.min(1,t))
	return t*t*(3-2*t)
end

local function animateRig(rig, name, frames, interval, stride)
	local gait = gaits[name]
	-- Allocate the matching frames before changing parent transforms.
	for _, part in ipairs(rig.nodes) do
		for i=0,frames-1 do
			local frame = i*interval
			if not part.node:keyFrameForFrame(frame) then part.node:addKeyFrame(frame) end
		end
	end
	for i=0,frames-1 do
		local t = frames == 1 and 0 or i/(frames-1)
		local phase = 2*math.pi*t
		local frame = i*interval
		local height, neck, head, tail, yaw, roll = 0,0,0,0,0,0
		local tuck = 0
		if gait then
			local step = math.min(0.85,gait.step*stride)
			-- Lower the shoulders enough to allow a full stride without losing stance contact.
			height = rig.length*(math.sqrt(1-step*step/4)-1-gait.bob*(0.5+0.5*math.cos(phase*(name == "run" and 1 or 2))))
			if name == "run" then
				-- Both sets of legs have a brief suspension phase during the gallop.
				local flight = math.sin(math.pi*math.max(0,math.min(1,(t-0.30)/0.10)))
				height = height+rig.length*0.18*flight
			end
			neck = 0.045*math.sin(phase*2)
			head = -neck*0.6
			tail = 0.12*math.sin(phase)
			yaw = 0.18*math.sin(phase)
		elseif name == "idle" then
			height = -rig.length*0.012*(1-math.cos(phase))
			head = 0.055*math.sin(phase)
			yaw = 0.18*math.sin(phase)
		elseif name == "graze" then
			local reach = smooth(t*5)*smooth((1-t)*5)
			height = -rig.length*0.12*reach
			neck = -1.65*reach
			head = -0.45*reach+0.06*reach*math.sin(phase*5)
			yaw = 0.16*math.sin(phase)
		elseif name == "jump" then
			local launch = smooth((t-0.25)/0.5)
			local air = math.sin(math.pi*launch)
			local crouch = math.sin(math.pi*smooth(t/0.25))+math.sin(math.pi*smooth((t-0.75)/0.25))
			height = rig.length*(0.90*air-0.20*crouch)
			tuck = 0.52*air
			neck = 0.16*math.sin(phase)
			tail = -0.32*air
		elseif name == "die" then
			local fall = smooth((t-0.12)/0.75)
			height = -math.max(0,rig.body.translation.y-rig.width*0.5-1)*fall
			roll = math.pi*0.5*fall
			tuck = 0.35*fall
			head = -0.23*fall
		end
		pose(rig.body,frame,0,0,roll,height)
		if rig.neck then pose(rig.neck,frame,neck) end
		if rig.head then pose(rig.head,frame,head,0.04*math.sin(phase)*(name == "idle" and 1 or 0)) end
		if rig.tail then pose(rig.tail,frame,tail,yaw) end
		if rig.trunkTarget then
			for _, part in ipairs(rig.trunk) do pose(part,frame) end
			local lift, forward, sideways = 0,0,0
			if gait or name == "idle" then
				lift = 0.06+0.025*math.cos(phase)
				forward = 0.10+0.035*math.cos(phase)
				sideways = 0.10*math.sin(phase)
			elseif name == "graze" or name == "jump" then
				local reach = math.sin(math.pi*t)
				lift = 0.32*reach
				forward = 0.24*reach
			elseif name == "die" then
				lift = 0.24*smooth(t)
				forward = 0.12*smooth(t)
			end
			local scale = rig.trunkLength
			pose(rig.trunkTarget,frame,0,0,0,scale*lift,scale*sideways,-scale*forward)
		end
		for index, leg in ipairs(rig.legs) do
			if name == "rest" then
				pose(leg.upper,frame)
				pose(leg.lower,frame)
				pose(leg.foot,frame)
			else
				local total = leg.a+leg.b
				local forward, down = 0,total+math.min(0,height)-total*tuck
				if name == "die" then down = total*(1-tuck) end
				if gait then
					local step = math.min(0.85,gait.step*stride)*total
					local p = (t+gait.offsets[index])%1
					if p < gait.stance then
						forward = step*(0.5-p/gait.stance)
					else
						local swing = (p-gait.stance)/(1-gait.stance)
						forward = step*(smooth(swing)-0.5)
						down = down-total*gait.lift*math.sin(math.pi*swing)
					end
				end
				legPose(leg,frame,forward,down)
			end
		end
	end
end

function main(_, _, _, animation, createAnim, maxKeyFrames, frameDuration, stride)
	assert(animation == "all" or durations[animation],"Unknown quadruped animation")
	assert(animation ~= "all" or createAnim,"All clips require named animations")
	local active = g_scenegraph.activeAnimation()
	local source = active
	if g_scenegraph.hasAnimation("rest") then source = "rest" end
	g_scenegraph.setAnimation(source)
	local children, bodies = {}, {}
	for _, id in ipairs(g_scenegraph.nodeIds()) do
		local node = g_scenegraph.get(id)
		local parent = node:parentId()
		children[parent] = children[parent] or {}
		children[parent][node:name():lower()] = node
		if node:name():lower() == "body" then bodies[#bodies+1] = node end
	end
	local function child(node, name)
		return (children[node:id()] or {})[name:lower()]
	end
	local rigs = {}
	for _, body in ipairs(bodies) do
		local rig = {body=capture(body), legs={}, nodes={}}
		local neck = child(body,"Neck")
		local head = neck and child(neck,"Head") or child(body,"Head")
		local tail = child(body,"Tail")
		rig.neck = neck and capture(neck)
		rig.head = head and capture(head)
		rig.tail = tail and capture(tail)
		local target = head and child(head,"Trunk_IK_Target")
		if target then
			local segment = child(head,"Trunk_01")
			local parts, trunkLength = {}, 0
			while segment do
				local part = capture(segment)
				if #parts > 0 then trunkLength = trunkLength+length(part.translation) end
				parts[#parts+1] = part
				local tip = child(segment,"Trunk_Tip")
				if tip then
					local tipPart = capture(tip)
					parts[#parts+1] = tipPart
					rig.trunkLength = trunkLength+length(tipPart.translation)
					rig.trunk, rig.trunkTarget = parts,capture(target)
					break
				end
				segment = child(segment,string.format("Trunk_%02d",#parts+1))
			end
		end
		local total = 0
		for _, endName in ipairs({"Front","Hind"}) do
			for _, side in ipairs({"Left","Right"}) do
				local name = endName.."_Leg_"..side
				local upper = child(body,name.."_u")
				local lower = upper and child(upper,name.."_l")
				local foot = lower and child(lower,name.."_foot")
				if foot then
					local leg = {upper=capture(upper),lower=capture(lower),foot=capture(foot)}
					leg.a = length(leg.lower.translation)
					leg.b = length(leg.foot.translation)
					if leg.a > 0 and leg.b > 0 then
						rig.legs[#rig.legs+1] = leg
						total = total+leg.a+leg.b
					end
				end
			end
		end
		if #rig.legs == 4 then
			rig.length = total/4
			rig.width = body:isModel() and body:region():width() or rig.length
			rig.nodes = {rig.body}
			for _, part in pairs({rig.neck,rig.head,rig.tail}) do rig.nodes[#rig.nodes+1] = part end
			if rig.trunkTarget then
				for _, part in ipairs(rig.trunk) do rig.nodes[#rig.nodes+1] = part end
				rig.nodes[#rig.nodes+1] = rig.trunkTarget
			end
			for _, leg in ipairs(rig.legs) do
				for _, part in ipairs({leg.upper,leg.lower,leg.foot}) do rig.nodes[#rig.nodes+1] = part end
			end
			rigs[#rigs+1] = rig
		end
	end
	assert(#rigs > 0,"No quadruped rig found; see animal.lua for node names and hierarchy")
	if not createAnim then g_scenegraph.setAnimation(active) end
	for _, name in ipairs(animation == "all" and clips or {animation}) do
		if createAnim then
			if not g_scenegraph.hasAnimation(name) then g_scenegraph.duplicateAnimation(source,name) end
			g_scenegraph.setAnimation(name)
			for _, rig in ipairs(rigs) do
				for _, part in ipairs(rig.nodes) do
					for k=part.node:numKeyFrames()-1,1,-1 do part.node:removeKeyFrame(k) end
				end
			end
		end
		local frames = name == "rest" and 1 or (maxKeyFrames == 0 and durations[name] or maxKeyFrames)
		local ik = false
		for _, rig in ipairs(rigs) do
			animateRig(rig,name,frames,frameDuration,stride)
			ik = ik or rig.trunkTarget ~= nil
		end
		if ik then g_scenegraph.updateTransforms() end
	end
	if animation == "all" then g_scenegraph.setAnimation("idle") end
	g_scenegraph.updateTransforms()
end
