function description()
	return "Create an animated patrol, scout, mechanic and courier. Hold Space to stop the guard in Scene Player."
end

function arguments()
	return {
		{ name = "speed", desc = "Patrol speed in voxels per second", type = "int", default = "8", min = "1", max = "64" },
	}
end

local function block(name, x, y, z, width, height, depth, color, parent, pivot)
	local model = g_scenegraph.new(name, g_region.new(0, 0, 0, width - 1, height - 1, depth - 1), true, parent or 0)
	model:setPivot(0.5, pivot or 0, 0.5, false)
	local pal = model:palette()
	pal:setName("Patrol " .. name)
	pal:setSize(5)
	pal:setColor(1, color[1], color[2], color[3], 255)
	pal:setColor(2, 24, 39, 61, 255)
	pal:setColor(3, 210, 252, 255, 255)
	pal:setColor(4, 90, 119, 144, 255)
	model:volume():fill(1)
	model:setLocalPosition(x, y, z)
	return model
end

local function character(name, x, z, color)
	local root = g_scenegraph.new(name, "Group", true, 0)
	root:setLocalPosition(x, 0, z)
	root:setLocalScale(0.54, 0.54, 0.54)
	local body = block(name .. " torso", 0, 5, 0, 5, 5, 3, color, root:id())
	local head = block(name .. " helmet", 0, 5, 0, 6, 5, 5, color, body:id())
	for i = 0, 5 do
		for j = 0, 4 do
			if i == 0 or i == 5 or j == 4 then
				head:volume():setVoxel(i, 1, j, 2)
				head:volume():setVoxel(i, 2, j, 2)
			end
		end
	end
	for _, i in ipairs({1, 4}) do head:volume():setVoxel(i, 2, 4, 3) end
	for i = 0, 4 do body:volume():setVoxel(i, 2, 2, 3) end
	local rig = {body = body, head = head, arms = {}, legs = {}}
	for _, side in ipairs({-1, 1}) do
		local arm = block(name .. " arm " .. side, side * 3.5, 4, 0, 2, 5, 2, color, body:id(), 1)
		local leg = block(name .. " leg " .. side, side * 1.3, 5, 0, 2, 5, 3, color, root:id(), 1)
		for i = 0, 1 do
			for j = 0, 2 do
				leg:volume():setVoxel(i, 0, j, 2)
				leg:volume():setVoxel(i, 4, j, 2)
				if j < 2 then arm:volume():setVoxel(i, 0, j, 2) end
			end
		end
		rig.arms[side], rig.legs[side] = arm, leg
	end
	return rig
end

local function clips(rigs)
	local rest = g_scenegraph.activeAnimation()
	local function key(node, frame)
		return node:keyFrameForFrame(frame) or node:addKeyFrame(frame)
	end
	for _, clip in ipairs({"idle", "walk", "carry", "work", "wave"}) do
		assert(g_scenegraph.duplicateAnimation(rest, clip))
		assert(g_scenegraph.setAnimation(clip))
		for _, rig in ipairs(rigs) do
			for frame = 0, 24, 6 do
				local swing = math.sin(frame * math.pi / 12)
				local moving = clip == "walk" or clip == "carry"
				local lift = moving and math.abs(swing) * 0.45 or swing * 0.12
				key(rig.body, frame):setLocalTranslation(0, 5 + lift, 0)
				key(rig.head, frame):setLocalOrientation(g_quat.rotateXY(clip == "work" and 0.32 or 0, swing * 0.15))
				for _, side in ipairs({-1, 1}) do
					local stride = moving and swing * side * 0.56 or 0
					key(rig.legs[side], frame):setLocalOrientation(g_quat.rotateX(stride))
					local pitch, roll = -stride, side * 0.07
					if clip == "carry" then pitch = -1.32 end
					if clip == "work" then pitch = -1.15 + swing * side * 0.55 end
					if clip == "wave" and side == 1 then roll = 2.45 + swing * 0.45 end
					key(rig.arms[side], frame):setLocalOrientation(g_quat.rotateXZ(pitch, roll))
				end
			end
		end
	end
	assert(g_scenegraph.setAnimation(rest))
end

function main(_, _, _, speed)
	g_scenegraph.get(0):setProperty("ambient_color", "#c3d6e8")
	local floor = block("Track", 0, -2, 4, 39, 2, 33, {46, 65, 87})
	local mint, amber = {67, 229, 174}, {255, 169, 57}
	for x = 1, 37 do
		for _, z in ipairs({1, 8, 16, 24, 31}) do
			if z == 1 or z == 31 or x % 4 < 2 then floor:volume():setVoxel(x, 1, z, 4) end
		end
		if math.abs(x - 7) <= 2 or math.abs(x - 31) <= 2 then
			for _, row in ipairs({12, 28}) do
				for z = row - 2, row + 2 do floor:volume():setVoxel(x, 1, z, -1) end
			end
		end
	end
	block("West", -12, 0, 0, 5, 1, 5, mint, nil, 1)
	block("East", 12, 0, 0, 5, 1, 5, mint, nil, 1)
	block("Pickup", -12, 0, 16, 5, 1, 5, amber, nil, 1)
	block("Drop", 12, 0, 16, 5, 1, 5, amber, nil, 1)
	block("Workbench", 0, 0, -5, 7, 3, 2, {98, 137, 161})
	block("Panel", 0, 3, -5, 5, 1, 1, mint)
	local rigs = {
		character("Guard", 0, 0, amber),
		character("Scout", -12, 8, {48, 193, 252}),
		character("Mechanic", 0, -8, mint),
		character("Courier", 6, 16, {218, 112, 253})
	}
	block("Cargo", 0, 3, 4, 5, 4, 4, amber, rigs[4].body:id(), 0.5):hide()
	g_scenegraph.addData("Patrol", "application/x-lua", "local speed = " .. speed .. "\n" .. [[
		local bt = g_scenegraph.module("ai.tree")
		local scene = g_scenegraph.module("ai.scene")
		local zone = g_scenegraph.module("ai.zone").new("Patrol")
		local function spawn(name, root, board)
			board.actor = g_scenegraph.getByName(name)
			board.animate = scene.animator(board.actor)
			local agent = bt.agent(name, root, board)
			zone:add(agent)
			if board.speed then agent:expose("speed", 0, 64) end
			return agent
		end
		local east = g_scenegraph.getByName("East")
		local west = g_scenegraph.getByName("West")
		local patrol = bt.reactiveSelector {
			bt.condition("hold position", function() return g_input.down(g_input.KEY.SPACE) end),
			bt.sequence {
				scene.moveTo("speed"),
				bt.wait("delay"),
				bt.action("turn around", function(board)
					board.target = board.target == east and west or east
					board.destination = board.target:name()
					return bt.SUCCESS
				end)
			}
		}
		local guard = spawn("Guard", patrol, {target = east, destination = east:name(), speed = speed, delay = 1})
		guard:expose("delay", 0, 5)
		zone:join(1, guard)
		local c = g_scenegraph.module("ai.condition")
		local f = g_scenegraph.module("ai.filter")
		local movement = g_scenegraph.module("ai.movement")
		local scout = spawn("Scout", bt.reactiveSequence {
			bt.condition("follow enabled", function(board) return board.follow end),
			bt.condition("select leader", c.filter(f.leader(1))),
			movement.steer(movement.selection(false, 1, g_vec3.new(0, 0, 8)))
		}, {speed = 5, follow = true})
		scout:expose("follow")

		local function pose(name, seconds)
			return bt.action(name, function(board, dt, memory)
				board.pose = name
				memory.elapsed = (memory.elapsed or 0) + dt
				return memory.elapsed < seconds and bt.RUNNING or bt.SUCCESS
			end)
		end
		local mechanic = spawn("Mechanic", bt.reactiveSelector {
			bt.guard(function(board) return board.onDuty end, bt.sequence {
				pose("work", 4), pose("wave", 2)
			}, "on duty"),
			pose("idle", 1)
		}, {onDuty = true})
		mechanic:expose("onDuty")

		local pickup, drop = g_scenegraph.getByName("Pickup"), g_scenegraph.getByName("Drop")
		local cargo = g_scenegraph.getByName("Cargo")
		local function load(loaded)
			return bt.action(loaded and "collect" or "deliver", function(board)
				board.loaded = loaded
				cargo:setVisible(loaded)
				board.target = loaded and drop or pickup
				if not loaded then board.deliveries = board.deliveries + 1 end
				return bt.SUCCESS
			end)
		end
		spawn("Courier", bt.sequence {
			scene.moveTo("speed"), load(true), scene.moveTo("speed"), load(false), bt.wait(1)
		}, {target = pickup, speed = 10, loaded = false, deliveries = 0})

		local track = g_scenegraph.getByName("Track")
		local function update(agent, dt)
			local b = agent.board
			local before, time = b.actor:localPosition(), agent.time
			agent:tick(dt)
			local elapsed = agent.time - time
			if elapsed <= 0 then return end
			local delta = b.actor:localPosition() - before
			local distance = g_vec3.length(delta)
			local clip = b.pose or "idle"
			if distance > 0 then
				clip = "walk"
				b.orientation = math.atan(delta.x, delta.z)
				b.actor:setLocalOrientation(g_quat.rotateY(b.orientation))
			end
			if b.loaded then clip = "carry" end
			if clip ~= b.clip then b.clip, b.phase = clip, 0 end
			local advance = (clip == "walk" or clip == "carry") and distance / 6 or elapsed * (clip == "idle" and 0.5 or 1)
			b.phase = (b.phase + advance) % 1
			b.animate(clip, math.floor(b.phase * 24))
		end
		function tick(seconds)
			g_ui.frameCamera(track, nil, 0.32, 0.6)
			zone:each(function(agent) update(agent, seconds) end)
		end
	]], "scene-script")
	clips(rigs)
end
