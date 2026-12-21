local pullDeadZone, maxPull = 6, 120
local aimCycle = 2 * math.pi
local restSpeed = 0.25
local maxCupSpeed = 8
local fallHeight, strokeLimit = 0, 12
local terrainLayer, ballLayer = 1, 2
local clubs = {
	{ name = "Putter", speed = 18.5, loft = 0 },
	{ name = "Driver", speed = 31.5, loft = 1.2 },
	{ name = "Wedge", speed = 14, loft = 6.5 },
}

local playerColors = { "White", "Blue", "Pink", "Gold" }
local players, playerCount
local holes, round, holeIndex, activeHole
local selected, turnTaken, simultaneous, collideBalls
local phase, drag, held, playTime
local courseDisplay, transferTime, courseOverview, ocean
local showTrajectory = false
local sounds
local hazards
local powers, bumperModels, armedPower
local checkpoints, pendingSave, saveNotice
local saveRound, loadRound, resumeRound
local networkMode, localPlayer, peers, sessionNotice
local menu, paused, maxPlayers = "main", false, 4
local offlinePlayerCount, offlineRound, offlineSimultaneous
local holeSerial, snapshotTime = 0, 0
local snapshotInterval = 1 / 20
local nextBallSound = 0
local networkPhases = { "lobby", "playing", "scorecard", "transfer" }
local protocol = "G10"
local coursePage = 1
local roundLength = 3
local recentEvents = {}
local eventLabels = { penalty = "Out of bounds", cup = "Holed", ace = "Hole in one", limit = "Stroke limit" }
local cupSparkles
local playerEffects

local tide, impacts = 0, {}

local function bindScenery(hole, model)
	local cushion = tonumber(model:property("golf_cushion"))
	if cushion then hole.cushions[cushion] = model end
	local motion = model:property("golf_motion")
	if not motion or motion == "" then return end
	local actor = {node=model, kind=motion, base=model:localPosition()}
	if motion == "kart" then
		actor.kart = hole.hazards.course.karts[tonumber(model:property("golf_kart"))]
	elseif motion == "duck" then
		local x,z,i = model:property("golf_swim"):match("(%S+) (%S+) (%d+)")
		actor.rx, actor.rz, actor.order = tonumber(x), tonumber(z), tonumber(i)
	elseif motion == "steam" then
		actor.delay = tonumber(model:property("golf_delay"))
	end
	hole.actors[#hole.actors+1] = actor
end

local function animateScenery(hole, dt)
	tide = tide + dt
	local w,d = hole.hazards.catalog.dimensions(hole.hazards.course)
	for _,actor in ipairs(hole.actors) do
		local n,kind,p = actor.node,actor.kind,actor.base
		local t = tide
		if kind == "kart" then
			local z = hazards.kartPose(actor.kart, phase == "lobby" and tide or playTime)
			n:setLocalPosition(p.x,p.y,z)
		elseif kind == "duck" then
			-- Follow the tangent of the same ellipse at staggered intervals.
			local a = t*0.46 - actor.order*0.61
			local x,z = actor.rx*math.cos(a),actor.rz*math.sin(a)
			local yaw = math.atan(-actor.rz*math.cos(a),-actor.rx*math.sin(a))
			n:setLocalPosition(p.x+x,p.y+0.07*math.sin(5*t+a),p.z+z)
			n:setLocalOrientation(g_quat.rotateY(yaw)*g_quat.rotateZ(0.09*math.sin(t*4+a)))
		elseif kind == "koi" then
			local f = math.min(1, (t % 5.2) / 1.15)
			n:setLocalPosition(p.x,p.y-2.1+22*f*(1-f),p.z+4-8*f)
			n:setLocalOrientation(g_quat.rotateY(math.pi/2)*g_quat.rotateZ(math.atan(2.75*(1-2*f))))
		elseif kind == "peek" then
			local lift = math.max(0, math.min(1, 2*math.sin(1.35*t)))
			n:setVisible(lift > 0)
			n:setLocalPosition(p.x,p.y-2.8+2.55*lift,p.z)
			n:setLocalOrientation(g_quat.rotateY(0.5*math.sin(4*t)))
		elseif kind == "boat" then
			local a = t*0.32
			local reach = p.x>0 and 6 or d/2-11
			n:setLocalPosition(p.x+1.6*math.cos(a),p.y+0.1*math.sin(3*t),p.z+reach*math.sin(a))
			n:setLocalOrientation(g_quat.rotateY(math.atan(-reach*math.cos(a),-1.6*math.sin(a)))*
				g_quat.rotateX(0.07*math.sin(t*2)))
		elseif kind == "eight" then
			n:setLocalOrientation(g_quat.rotateY(0.85*math.sin(1.7*t)))
		elseif kind == "crane" then
			n:setLocalOrientation(g_quat.rotateY(-1.5+1.25*math.sin(t*0.52)))
		elseif kind == "digger" then
			n:setLocalOrientation(g_quat.rotateY(0.35*math.cos(1.7*t)))
		elseif kind == "lava" then
			local f=t%3.2/3.2
			n:setLocalPosition(p.x+5*f,p.y+4+40*f*(1-f),p.z)
		elseif kind == "train" then
			n:setLocalPosition(p.x+2+(w/2-13)*math.sin(t*0.39),p.y,p.z)
		elseif kind == "steam" then
			local a = (t*0.8+actor.delay)%1
			n:setLocalPosition(p.x-6*a*math.cos(t*0.39),p.y+13*a,p.z+1.5*math.sin(4*a))
			local scale = 0.08+1.35*math.sin(a*math.pi)
			n:setLocalScale(scale,scale,scale)
		elseif kind == "plane" then
			local a = t*0.44
			n:setLocalPosition(p.x+0.48*w*math.sin(a),p.y+1.25*math.sin(2*a),p.z-0.49*d*math.cos(a))
			n:setLocalOrientation(g_quat.rotateY(math.atan(-0.49*d*math.sin(a),0.48*w*math.cos(a)))*
				g_quat.rotateX(0.31+0.13*math.cos(2*a)))
		elseif kind == "prop" then
			n:setLocalOrientation(g_quat.rotateX(23*t))
		elseif kind == "buoy" then
			n:setLocalPosition(p.x,p.y+0.16*math.cos(t*2.7),p.z)
			n:setLocalOrientation(g_quat.rotateZ(0.19*math.sin(t*2.7)))
		elseif kind == "crab" then
			local step = math.sin(1.2*t)
			n:setLocalPosition(p.x+7*step,p.y+0.18*math.abs(math.sin(12*t)),p.z)
			n:setLocalOrientation(g_quat.rotateZ(0.12*math.sin(12*t)))
		end
	end
	for node, impact in pairs(impacts) do
		local f = math.min(1, (tide - impact.start) * 3)
		local scale = impact.scale
		local spring = 1 - 0.62 * math.sin(2 * math.pi * f) * (1 - f)
		node:setLocalScale(scale.x, scale.y * spring, scale.z)
		if f == 1 then impacts[node] = nil end
	end
end

local function reportEvent(slot, cue, item, position)
	local name = playerColors[slot]
	if not name then
		return
	end
	if cue == "bumper" and item and item > 0 then
		local node = activeHole.cushions[item] or bumperModels[item - #activeHole.cushions]
		if node then
			impacts[node] = impacts[node] or {scale = node:localScale()}
			impacts[node].start = tide
		end
	end
	local label = eventLabels[cue]
	local power = powers and powers.items[item]
	if power and cue == "pickup" then
		label = "Picked up " .. power.label
	elseif power and cue == "use" then
		label = "Used " .. power.label
	end
	local effect = cue == "use" and power and power.key or cue
	local emitter = cupSparkles[cue] or playerEffects[slot][effect]
	if not label and not emitter then
		return
	end
	if label then
		table.insert(recentEvents, 1, name .. ": " .. label)
		recentEvents[4] = nil
	end
	local origin = cupSparkles[cue] and activeHole.cup or position
	if emitter and origin then
		emitter:setLocalPosition(origin.x, origin.y + 0.4, origin.z)
		emitter:emitParticles()
	end
	if networkMode == "host" then
		local message = string.format("%s event %d %s %d", protocol, slot, cue, item or 0)
		if position then
			message = message .. string.format(" %.3f %.3f %.3f", position.x, position.y, position.z)
		end
		for _, peer in ipairs(peers) do
			g_net.send(peer, message)
		end
	end
end

local function drawEvents()
	if #recentEvents > 0 then
		g_ui.separator()
		for _, event in ipairs(recentEvents) do
			g_ui.text(event)
		end
	end
end

local function playSound(name)
	local sound = sounds[name]
	if sound then
		sound:playSound()
		if networkMode == "host" then
			for _, peer in ipairs(peers) do
				g_net.send(peer, protocol .. " sound " .. name)
			end
		end
	end
end

local function updateBallCollisionMask(player)
	player.node:physicsCollisionMask(collideBalls and not player.teeProtected and terrainLayer + ballLayer or terrainLayer)
end

local function releaseBall(player)
	if not player.teeProtected or player.finished or not player.position or player.strokes == 0
		or (player.strokes == 1 and not player.ready) then
		return
	end
	-- A protected shot or a checkpoint reset can leave two spheres overlapping.
	for i = 1, playerCount do
		local other = players[i]
		if other ~= player and not other.finished and other.position
			and g_vec3.distance(player.position, other.position) <= 2 * 0.51 + 0.001 then
			return
		end
	end
	player.teeProtected = false
	updateBallCollisionMask(player)
end

local function setBallCollisions(enabled)
	collideBalls = enabled
	for _, player in ipairs(players) do
		updateBallCollisionMask(player)
	end
end

local function showTerrain(hole, visible, active)
	hole.green:setVisible(visible)
	hole.green:physicsBodyType(active and "static" or "none")
	for _, model in ipairs(hole.terrain) do
		model:setVisible(visible)
		model:physicsBodyType(active and "static" or "none")
	end
	for _, decoration in ipairs(hole.decorations) do
		decoration:setVisible(visible)
	end
	if hole.flag then
		hole.flag:setVisible(visible)
	end
	if hazards then
		hazards.setVisible(hole.hazards, visible, active)
	end
end

local function showCourse(hole, display)
	if display == "playing" and courseOverview then display = "overview" end
	if activeHole == hole and courseDisplay == display then
		return
	end
	if activeHole and powers then
		powers.show(activeHole.powers, bumperModels, false, 0)
	end
	if activeHole ~= hole then
		if activeHole then activeHole.group:setProperty("render_gray", "true") end
		hole.group:setProperty("render_gray", "false")
	end
	activeHole, courseDisplay = hole, display
	if ocean then
		local field = hole.hazards
		local w,d = field.catalog.dimensions(field.course)
		local scale = display and 4 or 5
		ocean:setLocalScale(scale, 1, scale)
		ocean:setLocalPosition(field.origin.x + w/2, -4, field.origin.z + d/2)
		ocean:setVisible(display ~= "overview")
	end
	local visible = { [hole] = true }
	if display == "round" or display == "overview" then
		for _, index in ipairs(round) do
			visible[holes[index]] = true
		end
	end
	for _, entry in ipairs(holes) do
		showTerrain(entry, visible[entry] == true, entry == hole and networkMode ~= "client"
			and (display == "playing" or display == "overview"))
	end
end

local function startHole(index)
	holeSerial = holeSerial + 1
	holeIndex, selected, turnTaken, drag = index, 1, false, nil
	phase = "playing"
	courseOverview = false
	showCourse(holes[round[index]], "playing")
	armedPower = nil
	if powers then
		powers.reset(activeHole.powers)
	end
	for i, player in ipairs(players) do
		local active = i <= playerCount
		player.tee = activeHole.tees[i]
		player.node:physicsBodyType(active and "kinematic" or "none")
		player.node:setVisible(active)
		player.strokes, player.finished, player.holed, player.penaltyUntil = 0, false, false, 0
		player.checkpoint = player.tee
		player.position, player.ready = nil, false
		player.teeProtected = true
		updateBallCollisionMask(player)
		player.shot, player.restore, player.guide = nil, nil, nil
		player.contacts = {}
		player.speedSquared, player.verticalSpeed = 0, 0
		player.nextWallSound, player.nextLandingSound = 0, 0
		player.reset = active and not player.node:resetPhysicsBody(player.tee)
		if powers then
			powers.resetPlayer(player)
		end
	end
end

local function startRound()
	playTime = 0
	nextBallSound = 0
	for _, player in ipairs(players) do
		player.scores = {}
	end
	startHole(1)
end

local function returnToLobby()
	recentEvents = {}
	paused = false
	phase, drag, courseOverview = "lobby", nil, false
	showCourse(activeHole)
	selected, turnTaken = 1, false
	armedPower = nil
	if powers then
		powers.show(activeHole.powers, bumperModels, false, 0)
	end
	for _, player in ipairs(players) do
		player.node:hide()
		player.node:physicsBodyType("none")
		player.position, player.ready, player.shot, player.powerRequest = nil, false, nil, nil
		player.displayPosition, player.snapshotOrigin = nil, nil
	end
end

local function transferToNextHole()
	transferTime, phase = 0, "transfer"
	showCourse(activeHole, "round")
	for i = 1, playerCount do
		local player = players[i]
		player.node:physicsBodyType("none")
		player.node:show()
	end
end

local function moveToNextHole(dt)
	transferTime = math.min(1, transferTime + dt / 2.4)
	local nextHole = holes[round[holeIndex + 1]]
	local t = transferTime * transferTime * (3 - 2 * transferTime)
	for i = 1, playerCount do
		local player = players[i]
		local from = activeHole.cup + g_vec3.new((i - 1) % 2, 0.6, math.floor((i - 1) / 2))
		local position = from + (nextHole.tees[i] - from) * t + g_vec3.new(0, 14 * math.sin(math.pi * t), 0)
		player.position = position
		player.node:setLocalPosition(position.x, position.y, position.z)
	end
	if transferTime == 1 then
		startHole(holeIndex + 1)
	end
end

local function returnToMainMenu()
	g_ui.closeNetwork()
	menu, pendingSave, saveNotice, sessionNotice = "main", nil, nil, nil
	returnToLobby()
end

function init()
	players, holes, held, round = {}, {}, {}, {}
	sounds = {}
	local nodes = {}
	for _, id in ipairs(g_scenegraph.nodeIds()) do
		local node = g_scenegraph.get(id)
		nodes[node:name()] = node
	end
	for _, name in ipairs({ "shot", "cup", "ace", "bumper", "wall", "ball", "land", "pickup", "receive", "teleport" }) do
		sounds[name] = g_scenegraph.getByName("Golf sound " .. name)
	end
	cupSparkles = { cup = nodes["Golf Cup Sparkles"], ace = nodes["Golf Ace Sparkles"] }
	playerEffects = {}
	for i = 1, #playerColors do
		playerEffects[i] = {}
		for _, cue in ipairs({ "bumper", "pickup", "teleport", "sticky" }) do
			playerEffects[i][cue] = nodes["Golf " .. cue .. " FX " .. i]
		end
	end
	ocean = nodes["Open sea"]
	local count = tonumber(g_scenegraph.get(0):property("golf_course_count")) or 3
	local catalog
	if g_scenegraph.getByName("Golf Hazards") then
		catalog = g_scenegraph.module("Golf Course Catalog")
		hazards = g_scenegraph.module("Golf Hazards")
	end
	if g_scenegraph.getByName("Golf Checkpoints") then
		checkpoints = g_scenegraph.module("Golf Checkpoints")
	end
	if catalog and g_scenegraph.getByName("Golf Powerups") then
		powers = g_scenegraph.module("Golf Powerups")
		bumperModels = {}
		for i = 1, powers.maxBumpers do
			bumperModels[i] = assert(nodes["Golf Placed Bumper " .. i])
		end
	end
	for index = 1, count do
		local suffix = index == 1 and "" or " " .. index
		local group = assert(nodes["Hole" .. suffix])
		local tee = assert(nodes["Tee" .. suffix]):worldPosition()
		local tees = { tee }
		for i = 2, 4 do
			local marker = nodes["Tee" .. suffix .. "." .. i]
			tees[i] = marker and marker:worldPosition()
				or tee + g_vec3.new((i - 1) % 2 * 1.2, 0, math.floor((i - 1) / 2) * 1.2)
		end
		holes[index] = {
			name = group:property("name"),
			par = assert(tonumber(group:property("par"))),
			theme = catalog and catalog[index].setting or "classic",
			hint = catalog and catalog[index].hint,
			group = group,
			green = assert(nodes["Green" .. suffix]),
			tees = tees,
			cup = assert(nodes["Cup" .. suffix]):worldPosition(),
			flag = nodes["Golf Flag " .. index],
			flagBase = nodes["Golf Flag " .. index] and nodes["Golf Flag " .. index]:localPosition(),
			terrain = {},
			decorations = {},
			actors = {},
			cushions = {},
		}
		if hazards then
			holes[index].hazards = hazards.bind(catalog, index, group, nodes)
		end
		if powers then
			holes[index].powers = powers.bind(catalog[index], index, nodes)
		end
		if index <= 3 then
			round[index] = index
		end
	end
	for _, id in ipairs(g_scenegraph.modelIds(true)) do
		local model = g_scenegraph.get(id)
		local hole = holes[tonumber(model:property("golf_terrain_hole"))]
		if hole then
			hole.terrain[#hole.terrain + 1] = model
		end
		local decorationHole = holes[tonumber(model:property("golf_decoration_hole"))]
		if decorationHole then
			bindScenery(decorationHole, model)
			decorationHole.decorations[#decorationHole.decorations + 1] = model
		end
	end
	roundLength = #round
	networkMode, localPlayer, peers = "offline", 1, {}
	showCourse(holes[1])
	simultaneous, playerCount = false, 0
	for i = 1, 4 do
		local name = i == 1 and "Golf Ball" or "Golf Ball " .. i
		local node = assert(nodes[name])
		node:physicsCollisionLayers(ballLayer)
		players[i] = { node = node, club = clubs[1], scores = {}, items = {}, friction = node:physicsFriction() }
		if node:physicsBodyType() == "kinematic" then
			playerCount = playerCount + 1
		end
	end
	assert(playerCount > 0, "No active golf balls")
	offlinePlayerCount = playerCount
	setBallCollisions(true)
	returnToLobby()
end

local function pressed(key)
	local down = g_input.down(key)
	local edge = down and not held[key]
	held[key] = down
	return edge
end

local function selectNext()
	for i = 1, playerCount do
		local index = (selected + i - 1) % playerCount + 1
		if not players[index].finished then
			selected, turnTaken, drag = index, false, nil
			return
		end
	end
	phase, drag = "scorecard", nil
	for i = 1, playerCount do
		local player = players[i]
		player.scores[holeIndex] = player.strokes
	end
end

local function pointerOnPlane(height)
	local screen = g_input.mousePosition()
	local origin, direction = g_input.viewportRay()
	if not screen or not origin or math.abs(direction.y) < 0.00001 then
		return nil
	end
	local time = (height - origin.y) / direction.y
	if time < 0 then
		return nil
	end
	return screen, origin + direction * time
end

local function shotVelocity(player, club, direction, power)
	local multiplier = powers and powers.shotScale(player, playTime) or 1
	return (direction * club.speed + g_vec3.new(0, club.loft, 0)) * (power * multiplier)
end

local function aimDirections(player, direction, aimPhase)
	return powers and powers.aimDirections(player, direction, aimPhase) or { direction }
end

local function prepareShot(player, club, direction, power, aimPhase)
	local choices = aimDirections(player, direction, aimPhase)
	local heading = #choices > 1 and choices[math.random(#choices)] or choices[1]
	player.shot = shotVelocity(player, club, heading, power)
end

local function requestShot(player, direction, power, aimPhase)
	aimPhase = aimPhase or 0
	if networkMode == "client" then
		local club
		for i, entry in ipairs(clubs) do
			if player.club == entry then
				club = i
			end
		end
		g_net.send(g_net.HOST, string.format("%s shot %d %d %.6f %.6f %.4f %.6f",
			protocol, holeSerial, club, direction.x, direction.z, power, aimPhase))
	else
		prepareShot(player, player.club, direction, power, aimPhase)
	end
end

local function requestPower(player, item, x, z, opponent)
	if networkMode == "client" then
		g_net.send(g_net.HOST, string.format("%s power %d %d %.4f %.4f %d",
			protocol, holeSerial, item, x, z, opponent))
	elseif not player.powerRequest then
		player.powerRequest = { item = item, x = x, z = z, opponent = opponent }
	end
end

local function drawArrow(from, direction, length)
	local tip = from + direction * length
	local base = tip - direction * 0.7
	local side = g_vec3.new(-direction.z, 0, direction.x) * 0.35
	g_hud.worldLine(from, tip)
	g_hud.worldLine(tip, base + side)
	g_hud.worldLine(tip, base - side)
end

local function drawTargetCircle(x, y, z, radius)
	local previous = g_vec3.new(x + radius, y, z)
	for i = 1, 16 do
		local angle = i * 2 * math.pi / 16
		local point = g_vec3.new(x + math.cos(angle) * radius, y, z + math.sin(angle) * radius)
		g_hud.worldLine(previous, point)
		previous = point
	end
end

local function updatePowerTarget(player, canAct)
	if not armedPower then
		return false
	end
	if not canAct or armedPower.player ~= player or g_input.mousePressed(g_input.MOUSE.RIGHT) then
		armedPower = nil
		return true
	end
	if armedPower.target == "opponent" then
		return true
	end
	local x, z
	if armedPower.target == "ground" then
		local origin, direction = g_input.viewportRay()
		if origin then
			local endPoint = origin + direction * 512
			local id, _, wx, _, wz = g_scenegraph.raycast(origin.x, origin.y, origin.z,
				endPoint.x, endPoint.y, endPoint.z, player.node:id())
			if id then
				local y = powers.targetGround(activeHole, player, armedPower.item, wx, wz, players, playerCount)
				if y then
					local item = powers.items[armedPower.item]
					drawTargetCircle(wx, y + 0.05, wz, item.key == "bumper" and 1.5 or 0.51)
					x, z = wx, wz
				end
			end
		end
	else
		local _, world = pointerOnPlane(player.position.y)
		if world then
			local direction = world - player.position
			local length = math.sqrt(direction.x ^ 2 + direction.z ^ 2)
			if length >= 0.01 then
				drawArrow(player.position, g_vec3.new(direction.x / length, 0, direction.z / length), math.min(8, length))
				x, z = world.x, world.z
			end
		end
	end
	if x and g_input.mousePressed(g_input.MOUSE.LEFT) then
		requestPower(player, armedPower.item, x, z, 0)
		armedPower = nil
	end
	return true
end

local function aim(player, position, ready, dt)
	local buttons = g_input.MOUSE
	local screen, world = pointerOnPlane(position.y)
	if not ready or not screen or g_input.mousePressed(buttons.RIGHT) then
		drag = nil
		return nil, 0
	end
	if g_input.mousePressed(buttons.LEFT) then
		drag = { screen = screen, world = world, phase = 0 }
	end
	if not drag then
		return nil, 0
	end

	local dx, dz = drag.world.x - world.x, drag.world.z - world.z
	local distance = math.sqrt(dx * dx + dz * dz)
	local pixels = g_vec2.distance(drag.screen, screen)
	local power = math.min(1, math.max(0, (pixels - pullDeadZone) / (maxPull - pullDeadZone)))
	local speed = player.wildAim and 17 or 4
	drag.phase = (drag.phase + speed * dt) % aimCycle
	local direction
	if distance > 0.00001 and power > 0 then
		direction = g_vec3.new(dx / distance, 0, dz / distance)
	end
	if g_input.mouseReleased(buttons.LEFT) then
		if direction then
			requestShot(player, direction, power, drag.phase)
		end
		drag = nil
		return nil, 0
	end
	if not g_input.mouseDown(buttons.LEFT) then
		drag = nil
		return nil, 0
	end
	return direction, power
end

local function beginPanel(title, x, y, width, height, size)
	g_ui.pushStyleColor("ChildBg", 0.055, 0.10, 0.12, 1)
	g_ui.pushStyleColor("Text", 0.78, 0.95, 0.86)
	g_ui.pushStyleColor("Button", 0.09, 0.22, 0.24)
	g_ui.pushStyleColor("ButtonHovered", 0.15, 0.32, 0.31)
	g_ui.pushStyleVar("WindowPadding", 18, 14)
	g_ui.beginWindow(title, x, y, width, height, size)
end

local function endPanel()
	g_ui.endWindow()
	g_ui.popStyleVar()
	g_ui.popStyleColor()
	g_ui.popStyleColor()
	g_ui.popStyleColor()
	g_ui.popStyleColor()
end

local function selectionButton(id, label, highlighted, width, height)
	if highlighted then
		g_ui.pushStyleColor("Button", 0.18, 0.36, 0.33)
	end
	local clicked = g_ui.button(id, label, width, height)
	if highlighted then
		g_ui.popStyleColor()
	end
	return clicked
end

local function setRoundLength(length)
	roundLength = length
	while #round > length do
		table.remove(round)
	end
	local picked = {}
	for _, index in ipairs(round) do
		picked[index] = true
	end
	for index = 1, #holes do
		if #round == length then
			break
		end
		if not picked[index] then
			round[#round + 1] = index
		end
	end
end

local function toggleCourse(index, order)
	showCourse(holes[index])
	if order then
		table.remove(round, order)
	else
		round[math.min(#round + 1, roundLength)] = index
	end
end

local function courseOrder(index, courses)
	for order, course in ipairs(courses) do
		if course == index then
			return order
		end
	end
	return nil
end

local function courseButton(index, label, order, width, height)
	if selectionButton("golf-course-" .. index, label, order ~= nil, width, height) then
		toggleCourse(index, order)
	end
end

local function coursePreview(index, order, width, height)
	local editable = networkMode ~= "client" and not pendingSave
	local id = editable and ("golf-preview-" .. index) or nil
	if g_ui.thumbnail(holes[index].group, width, height, id, order ~= nil) then
		toggleCourse(index, order)
		return courseOrder(index, round)
	end
	return order
end

local function drawCourseGrid(first, last, width, height)
	for row = first, last, 4 do
		local rowEnd = math.min(row + 3, last)
		for i = row, rowEnd do
			if i > row then
				g_ui.sameLine()
			end
			coursePreview(i, courseOrder(i, round), width, height)
		end
		for i = row, rowEnd do
			if i > row then
				g_ui.sameLine()
			end
			local hole = holes[i]
			local order = courseOrder(i, round)
			local label = string.format("%s%s\nPar %d | %s", order and order .. ". " or "", hole.name, hole.par, hole.theme)
			courseButton(i, label, order, width, 42)
		end
	end
end

local function drawLobby(start, width, height, sidebar)
	local left = sidebar + 12
	local right = math.max(1, width - left - 12)
	local sideBySide = right >= 660
	local grid = right >= 986 and height >= 565 and networkMode ~= "client" and not pendingSave
	local listWidth = grid and math.min(790, right - 322) or (sideBySide and 344 or right)
	local listHeight = sideBySide and math.max(1, height - 24) or math.min(318, math.max(1, height * 0.52))
	if sideBySide then
		g_ui.setViewport(left + listWidth + 12, 12, right - listWidth - 12, listHeight)
	else
		g_ui.setViewport(left, listHeight + 24, right, math.max(1, height - listHeight - 36))
	end
	beginPanel(menu == "multiplayer" and "MULTIPLAYER" or "QUICK ROUND", 0, 0, sidebar, height,
		sidebar >= 255 and 20 or 14)
	local canStart = menu == "quick" or (networkMode == "host" and playerCount > 1)
	if g_ui.button("golf-main-menu", "Main menu") then
		returnToMainMenu()
		endPanel()
		return
	end
	if sessionNotice then
		g_ui.text(sessionNotice)
	end
	if saveNotice then
		g_ui.text(saveNotice)
	end
	if menu == "quick" then
		g_ui.text("LOCAL PLAYERS", 16)
		local buttonWidth = math.max(0, math.floor((sidebar - 70) / 4))
		for i = 1, #players do
			if i > 1 then
				g_ui.sameLine()
			end
			if selectionButton("golf-player-count-" .. i, tostring(i), i == playerCount, buttonWidth, 34) then
				playerCount = i
			end
		end
	else
		if networkMode ~= "client" then
			g_ui.text("MAX PLAYERS", 16)
			local first = networkMode == "host" and math.max(2, playerCount) or 2
			local buttonWidth = math.max(0, math.floor((sidebar - 70) / 3))
			for count = first, #players do
				if count > first then
					g_ui.sameLine()
				end
				if selectionButton("golf-max-players-" .. count, tostring(count), count == maxPlayers, buttonWidth, 32) then
					maxPlayers = count
				end
			end
		end
		g_ui.networkSetup()
		if networkMode == "host" then
			g_ui.text(string.format("%d / %d players", playerCount, maxPlayers))
		elseif networkMode == "client" then
			g_ui.text(localPlayer and ("Playing as " .. playerColors[localPlayer]) or "Waiting for a player slot.")
		end
	end
	if pendingSave then
		local enoughPlayers = networkMode == "host" and playerCount == #pendingSave.players
		local canResume = pendingSave.networked and enoughPlayers or
			(not pendingSave.networked and menu == "quick")
		g_ui.text(string.format("Saved round / Hole %d of %d", pendingSave.hole, #pendingSave.round))
		if canResume then
			if g_ui.button("golf-resume", "Resume round") or start then
				resumeRound()
				endPanel()
				return
			end
		elseif pendingSave.networked then
			g_ui.text(string.format("Host and gather %d players to resume.", #pendingSave.players))
		else
			g_ui.text("Resume local rounds from Quick round.")
		end
		if g_ui.button("golf-cancel-resume", "Cancel resume") then
			pendingSave = nil
		end
	elseif networkMode ~= "client" then
		simultaneous = g_ui.checkbox("golf-simultaneous", "Simultaneous play", simultaneous)
		local collisions = g_ui.checkbox("golf-collisions", "Ball collisions", collideBalls)
		if collisions ~= collideBalls then
			setBallCollisions(collisions)
		end
		g_ui.separator()
		if canStart and #round == roundLength then
			start = g_ui.button("golf-start", "START ROUND", math.max(0, sidebar - 36), 42) or start
		elseif canStart then
			g_ui.text(string.format("Choose %d holes to start.", roundLength))
		end
		if checkpoints and powers and g_ui.button("golf-load-round", "Load saved round") then
			loadRound()
			start = false
		end
	end
	endPanel()
	beginPanel("COURSES / ROUND ORDER", left, 12, listWidth, listHeight, 19)
	local shownRound = pendingSave and pendingSave.round or round
	if not pendingSave and networkMode ~= "client" and #holes >= 9 then
		for i, length in ipairs({ 3, 6, 9 }) do
			if i > 1 then
				g_ui.sameLine()
			end
			if selectionButton("golf-round-length-" .. length, length .. " holes", length == roundLength) then
				setRoundLength(length)
			end
		end
	end
	local thumbnailSize = listWidth >= 172 and math.min(sideBySide and 92 or 64, math.floor(listWidth * 0.28)) or 0
	local rowHeight = math.max(29, thumbnailSize)
	local coursesPerPage = grid and 12 or math.max(1, math.min(6, math.floor((listHeight - 125) / (rowHeight + 5))))
	local pages = math.ceil(#holes / coursesPerPage)
	coursePage = math.min(coursePage, pages)
	if pages > 1 then
		if g_ui.button("golf-courses-prev", "Previous") then
			coursePage = math.max(1, coursePage - 1)
		end
		g_ui.sameLine()
		if g_ui.button("golf-courses-next", "Next") then
			coursePage = math.min(pages, coursePage + 1)
		end
		g_ui.sameLine()
		g_ui.text(string.format("Page %d / %d", coursePage, pages))
	end
	g_ui.pushStyleColor("CheckMark", 1, 0.81, 0.33)
	local first = (coursePage - 1) * coursesPerPage + 1
	local last = math.min(coursePage * coursesPerPage, #holes)
	if grid then
		local cardWidth = math.floor((listWidth - 64) / 4)
		local previewHeight = math.min(cardWidth, math.floor((listHeight - 126) / 4) - 50)
		drawCourseGrid(first, last, cardWidth, previewHeight)
	else
		for i = first, last do
			local hole = holes[i]
			local order = courseOrder(i, shownRound)
			if thumbnailSize > 0 then
				order = coursePreview(i, order, thumbnailSize, thumbnailSize)
				g_ui.sameLine()
			end
			local label = string.format("%s%s\nPar %d | %s", order and order .. ". " or "", hole.name, hole.par, hole.theme)
			if networkMode == "client" or pendingSave then
				g_ui.text(label, 15)
			else
				courseButton(i, label, order, math.min(340, math.max(0, listWidth - thumbnailSize - 52)), rowHeight)
			end
		end
	end
	g_ui.popStyleColor()
	if #round == 0 then
		g_ui.text("Select at least one hole.")
	end
	endPanel()
	if not pendingSave and canStart and start and #round == roundLength then
		startRound()
	end
end

local function drawAim(player, direction, power)
	local choices = aimDirections(player, direction, drag.phase)
	if showTrajectory and #choices == 1 then
		local impulse = shotVelocity(player, player.club, choices[1], power) * player.node:physicsMass()
		local steps = player.club.loft > 0 and 144 or 30
		local path = player.node:physicsTrajectory(impulse.x, impulse.y, impulse.z, steps)
		if path then
			for i = 2, #path, 2 do
				g_hud.worldLine(path[i - 1], path[i])
			end
		end
	end
	local tip = player.position - direction * 0.6
	g_hud.worldArrow(tip, player.position + direction * 8, 8 + power * 64, true, "band")
	for _, heading in ipairs(choices) do
		local target = player.position + heading * 8
		for distance = 19, 63, 11 do
			g_hud.worldArrow(player.position, target, distance, false, "marker")
		end
	end
end

local function drawHud(status, player, direction, power, sidebar, height, canAct)
	beginPanel("CLOVER / MINIGOLF", 0, 0, sidebar, height, sidebar >= 255 and 22 or 14)
	g_ui.text(string.format("HOLE %d / %d", holeIndex, #round), 20)
	g_ui.text(activeHole.name, 16)
	g_ui.pushStyleColor("Text", 1, 0.78, 0.45)
	g_ui.text("PAR " .. activeHole.par, 16)
	g_ui.popStyleColor()
	local mode = simultaneous and "Simultaneous" or networkMode == "offline" and "Hot seat" or "Online turns"
	g_ui.text(mode)
	if activeHole.hint and sidebar >= 240 then g_ui.text(activeHole.hint) end
	if hazards and player.position then
		local field = activeHole.hazards
		local x, z = hazards.wind(field.course, player.position.x - field.origin.x,
			player.position.z - field.origin.z, playTime, activeHole.powers)
		if x ~= 0 or z ~= 0 then
			g_ui.text(string.format("WIND  %+.1f X  %+.1f Z", x, z))
			if not armedPower and not direction then
				local strength = math.sqrt(x * x + z * z)
				drawArrow(player.position + g_vec3.new(0, 0.7, 0),
					g_vec3.new(x / strength, 0, z / strength), 1.5 + math.min(4, strength))
			end
		end
	end
	g_ui.separator()
	g_ui.text("PLAYERS / STROKES", 16)
	local buttonWidth = math.max(0, sidebar - 36)
	local choose
	for i = 1, playerCount do
		local entry = players[i]
		local result = entry.holed and " (holed)" or (entry.finished and " (limit)" or "")
		local name = (i == selected and "> " or "") .. playerColors[i]
		if networkMode ~= "offline" and i == localPlayer then
			name = name .. " (you)"
		end
		local label = string.format("%s: %d%s", name, entry.strokes, result)
		if networkMode == "offline" and simultaneous and not entry.finished then
			if selectionButton("golf-player-" .. i, label, i == selected, buttonWidth, 32) then
				choose = i
			end
		else
			g_ui.text(label, 15)
		end
	end
	g_ui.separator()
	g_ui.text("CLUB BAG", 16)
	local clubChoice
	for i, club in ipairs(clubs) do
		local label = string.format("%d. %s", i, club.name)
		if selectionButton("golf-club-" .. i, label, club == player.club, buttonWidth, 32) then
			clubChoice = club
		end
	end
	if powers then
		g_ui.separator()
		g_ui.text(string.format("POWER-UPS / %d OF %d", #player.items, powers.capacity), 16)
		local slotWidth = math.max(1, math.floor((buttonWidth - 8 * (powers.capacity - 1)) / powers.capacity))
		for i, id in ipairs(player.items) do
			local item = powers.items[id]
			if i > 1 then
				g_ui.sameLine()
			end
			local label = slotWidth < 35 and item.short:sub(1, 2) or item.short
			if selectionButton("golf-power-" .. i, label, armedPower and armedPower.item == id, slotWidth, 32)
				and canAct then
				if not item.target then
					requestPower(player, id, 0, 0, 0)
					armedPower = nil
				else
					armedPower = { player = player, item = id, target = item.target }
				end
				drag = nil
			end
		end
		if armedPower and armedPower.target == "opponent" then
			for i = 1, playerCount do
				if players[i] ~= player and not players[i].finished
					and g_ui.button("golf-power-target-" .. i, "Target " .. playerColors[i]) then
					requestPower(player, armedPower.item, 0, 0, i)
					armedPower = nil
					break
				end
			end
		end
	end
	g_ui.separator()
	g_ui.text(string.format("POWER %d%%", math.floor(power * 100 + 0.5)), 20)
	showTrajectory = g_ui.checkbox("golf-trajectory", "Trajectory", showTrajectory)
	if powers and player.aimEffect == powers.aim.focus then
		g_ui.text("Steady aim")
	elseif powers and player.aimEffect == powers.aim.split then
		g_ui.text("Split aim")
	end
	if player.wildAim then
		g_ui.text("Wild aim for next shot")
	end
	if armedPower and armedPower.target == "direction" then
		g_ui.text("Click to set the wind direction.")
	elseif armedPower and armedPower.target == "ground" then
		g_ui.text("Click a spot on the green.")
	else
		g_ui.text(status)
	end
	drawEvents()
	g_ui.separator()
	if networkMode ~= "client" and checkpoints and powers and g_ui.button("golf-save-round", "Save round") then
		saveRound()
	end
	if saveNotice then
		g_ui.text(saveNotice)
	end
	endPanel()
	if choose and choose ~= selected then
		selected, drag = choose, nil
	elseif clubChoice and clubChoice ~= player.club then
		player.club, drag = clubChoice, nil
	elseif direction then
		drawAim(player, direction, power)
	end
end

local function playContactSound(player, now, x, y, z, exchanged)
	if exchanged then
		if now >= nextBallSound then playSound("ball") end
		nextBallSound = now + 0.12
	elseif (x or z) and player.speedSquared > 1 and now >= player.nextWallSound then
		player.nextWallSound = now + 0.12
		playSound("wall")
	elseif y and player.verticalSpeed < -2.5 and now >= player.nextLandingSound then
		player.nextLandingSound = now + 0.15
		playSound("land")
	end
end

local function updateBall(player, slot, now, dt)
	local x, y, z, vx, vy, vz, grounded = player.node:physicsState()
	if not x then
		return
	end
	if player.restore then
		local saved = player.restore
		player.reset, player.restore = false, nil
		assert(player.node:resetPhysicsBody(saved.position, saved.orientation, saved.velocity, saved.angularVelocity))
		return saved.position, false
	end
	if player.reset then
		player.reset = false
		assert(player.node:resetPhysicsBody(player.tee))
		return
	end
	if hazards then
		local guided, released = hazards.guide(activeHole.hazards, player, dt, x, y, z, vx, vz)
		if guided then
			if released then
				playSound("bumper")
				reportEvent(slot, "bumper", nil, guided)
			end
			return guided, false
		end
	end
	local speedSquared = vx * vx + vz * vz
	local hitX, hitY, hitZ, exchanged = player.node:physicsContacts()
	playContactSound(player, now, hitX, hitY, hitZ, exchanged)
	player.speedSquared, player.verticalSpeed = speedSquared, vy
	local cup = activeHole.cup
	local dx, dz = x - cup.x, z - cup.z
	local goal = hazards and activeHole.hazards.course.cup
	local inCup = y < cup.y - 0.1 and math.abs(dx) < 2 and math.abs(dz) < 2
	local inTunnel = goal and goal.tunnel and math.abs(dx) < 2 and math.abs(dz) < 2.5 and y < cup.y + 1.2
	player.holed = y > fallHeight and (inTunnel or (inCup and (speedSquared < maxCupSpeed * maxCupSpeed
		or y < cup.y - 1)))
	local ready = grounded and speedSquared + vy * vy < restSpeed * restSpeed
	if player.sticky and not exchanged and (hitX or hitZ) and not player.holed and y >= fallHeight then
		player.node:resetPhysicsBody(g_vec3.new(x, y, z))
		player.sticky = false
		ready = grounded
		playSound("receive")
		reportEvent(slot, "sticky", nil, g_vec3.new(x, y, z))
	elseif not player.holed and y < fallHeight then
		assert(player.node:resetPhysicsBody(player.checkpoint))
		player.teeProtected = true
		updateBallCollisionMask(player)
		player.strokes = math.min(player.strokes + 1, strokeLimit)
		player.penaltyUntil = now + 1.5
		x, y, z = player.checkpoint.x, player.checkpoint.y, player.checkpoint.z
		ready = true
		player.contacts = {}
		reportEvent(slot, "penalty")
	elseif not player.holed and hazards then
		local hit, cushion, rolling = hazards.step(activeHole.hazards, player, dt, now, x, y, z, vx, vz,
			grounded, speedSquared >= restSpeed * restSpeed, activeHole.powers)
		if rolling or hit then ready = false end
		if hit then
			playSound("bumper")
			reportEvent(slot, "bumper", cushion, g_vec3.new(x, y, z))
		end
	end
	player.finished = player.holed or (ready and player.strokes >= strokeLimit)
	if player.finished then
		if player.holed then
			local cue = player.strokes == 1 and "ace" or "cup"
			playSound(cue)
			reportEvent(slot, cue)
		else
			reportEvent(slot, "limit")
		end
		player.node:hide()
		player.node:physicsBodyType("none")
	end
	local position = g_vec3.new(x, y, z)
	if powers and not player.finished and powers.collect(activeHole.powers, player, position, now) then
		playSound("pickup")
		reportEvent(slot, "pickup", player.items[#player.items], position)
	end
	return position, ready
end

local function drawResults(advance, width, height)
	local moreHoles = holeIndex < #round
	local cardWidth, cardHeight = math.min(420, width), math.min(320, height)
	beginPanel(moreHoles and "HOLE COMPLETE" or "ROUND COMPLETE",
		(width - cardWidth) / 2, (height - cardHeight) / 2, cardWidth, cardHeight, 20)
	g_ui.text(string.format("Hole %d / %d  |  %s", holeIndex, #round, activeHole.name))
	g_ui.text("Player  |  Strokes per hole  |  Total")
	g_ui.separator()
	for i = 1, playerCount do
		local scores = players[i].scores
		local total = 0
		for _, strokes in ipairs(scores) do
			total = total + strokes
		end
		local first = math.max(1, holeIndex - 5)
		local recent = table.concat(scores, " / ", first, holeIndex)
		g_ui.text(string.format("%s  |  %s%s  |  %d", playerColors[i], first > 1 and "... / " or "", recent, total))
	end
	g_ui.separator()
	if networkMode == "client" then
		g_ui.text("Waiting for the host.")
	elseif moreHoles then
		advance = g_ui.button("golf-continue", "Next hole") or advance
		g_ui.sameLine()
	end
	local leave = networkMode ~= "client" and g_ui.button("golf-results-lobby", "Main menu")
	if networkMode ~= "client" and checkpoints and powers then
		if g_ui.button("golf-save-results", "Save round") then
			saveRound()
		end
		if saveNotice then
			g_ui.text(saveNotice)
		end
	end
	drawEvents()
	endPanel()
	if networkMode == "client" then
		return
	end
	if leave then
		returnToMainMenu()
	elseif advance and moreHoles then
		transferToNextHole()
	end
end

function fixedTick(dt)
	if phase ~= "playing" or networkMode == "client" then
		return
	end
	playTime = playTime + dt
	if hazards then
		hazards.rotateSweepers(activeHole.hazards, playTime)
	end
	for i = 1, playerCount do
		local player = players[i]
		if not player.finished then
			if powers then
				powers.setIce(player, activeHole.powers, playTime)
			end
			player.position, player.ready = updateBall(player, i, playTime, dt)
		end
	end
	for i = 1, playerCount do
		releaseBall(players[i])
	end
	local player = players[selected]
	if player.finished or (playerCount > 1 and not simultaneous and turnTaken and player.ready) then
		selectNext()
	end
	if phase ~= "playing" then
		return
	end
	for i = 1, playerCount do
		player = players[i]
		local request = player.powerRequest
		player.powerRequest = nil
		if powers and request and not player.finished and (simultaneous or i == selected) then
			local used = powers.use(activeHole, player, request.item, request.x, request.z,
				request.opponent, players, playerCount, playTime)
			if used then
				playSound(used == "teleport" and "teleport" or "receive")
				reportEvent(i, "use", request.item, used == "teleport" and player.position or nil)
			end
		end
		local shot = player.shot
		player.shot = nil
		if shot and player.ready and not player.finished and (simultaneous or i == selected) then
			local impulse = shot * player.node:physicsMass()
			player.node:applyImpulse(impulse.x, impulse.y, impulse.z)
			if powers then
				player.aimEffect = powers.aim.normal
				player.wildAim = false
			end
			player.checkpoint = player.position
			player.strokes = player.strokes + 1
			player.ready = false
			turnTaken = true
			playSound("shot")
		end
	end
end

saveRound = function()
	for i = 1, playerCount do
		if players[i].guide then
			saveNotice = "Wait for the ball to leave the track."
			return
		end
	end
	local state = {
		networked = networkMode == "host", scorecard = phase == "scorecard", hole = holeIndex,
		selected = selected, turnTaken = turnTaken, simultaneous = simultaneous, collideBalls = collideBalls,
		playTime = playTime, round = round, players = {},
	}
	for i = 1, playerCount do
		local player = players[i]
		local x, y, z, vx, vy, vz = player.node:physicsState()
		local orientation, angularVelocity = player.node:physicsRotation()
		local club
		for j, entry in ipairs(clubs) do
			if player.club == entry then
				club = j
				break
			end
		end
		state.players[i] = {
			strokes = player.strokes, finished = player.finished, holed = player.holed, club = club or 1,
			penaltyUntil = player.penaltyUntil, boostUntil = player.boostUntil, sticky = player.sticky,
			nextPower = player.nextPower, aimEffect = player.aimEffect, wildAim = player.wildAim,
			position = x and g_vec3.new(x, y, z) or player.position or player.checkpoint,
			velocity = x and g_vec3.new(vx, vy, vz) or g_vec3.new(0, 0, 0),
			orientation = orientation or player.node:worldOrientation(),
			angularVelocity = angularVelocity or g_vec3.new(0, 0, 0),
			checkpoint = player.checkpoint, items = player.items, scores = player.scores,
		}
	end
	local field = activeHole.powers
	state.field = { iceUntil = field.iceUntil, windUntil = field.windUntil, windX = field.windX, windZ = field.windZ,
		bumpers = field.bumpers, pickups = {} }
	for i, pickup in ipairs(field.pickups) do
		state.field.pickups[i] = pickup.availableAt
	end
	saveNotice = g_scenegraph.saveState(checkpoints.encode(state)) and "Round saved." or "Could not save the round."
end

loadRound = function()
	local data, err = g_scenegraph.loadState()
	if not data then
		saveNotice = err and "Could not read the save." or "No saved round."
		return
	end
	pendingSave = checkpoints.decode(data, holes, #clubs, strokeLimit, powers)
	saveNotice = not pendingSave and "Invalid or unsupported save." or nil
	if pendingSave then
		if pendingSave.restartHole then saveNotice = "Layout changed. Restart current hole." end
		showCourse(holes[pendingSave.round[pendingSave.hole]])
	end
end

resumeRound = function()
	local state = pendingSave
	pendingSave, saveNotice = nil, nil
	round, roundLength = state.round, #state.round
	playerCount, playTime = #state.players, state.playTime
	simultaneous = state.simultaneous
	setBallCollisions(state.collideBalls)
	startHole(state.hole)
	if state.restartHole then
		for i, saved in ipairs(state.players) do players[i].scores = saved.scores end
		return
	end
	selected, turnTaken = state.selected, state.turnTaken
	phase = state.scorecard and "scorecard" or "playing"
	for i, saved in ipairs(state.players) do
		local player = players[i]
		player.strokes, player.finished, player.holed = saved.strokes, saved.finished, saved.holed
		player.club, player.penaltyUntil = clubs[saved.club], saved.penaltyUntil
		player.boostUntil, player.sticky, player.nextPower = saved.boostUntil, saved.sticky, saved.nextPower
		player.aimEffect = saved.aimEffect
		player.wildAim = saved.wildAim
		player.checkpoint = g_vec3.new(saved.checkpoint.x, saved.checkpoint.y, saved.checkpoint.z)
		player.items, player.scores = saved.items, saved.scores
		if player.finished then
			player.node:hide()
			player.node:physicsBodyType("none")
		else
			player.restore = {
				position = g_vec3.new(saved.position.x, saved.position.y, saved.position.z),
				velocity = g_vec3.new(saved.velocity.x, saved.velocity.y, saved.velocity.z),
				orientation = saved.orientation,
				angularVelocity = g_vec3.new(saved.angularVelocity.x, saved.angularVelocity.y, saved.angularVelocity.z),
			}
		end
	end
	local field, savedField = activeHole.powers, state.field
	field.iceUntil, field.windUntil = savedField.iceUntil, savedField.windUntil
	field.windX, field.windZ, field.bumpers = savedField.windX, savedField.windZ, savedField.bumpers
	for i, pickup in ipairs(field.pickups) do
		pickup.availableAt = savedField.pickups[i] or 0
	end
	for _, bumper in ipairs(field.bumpers) do
		bumper.radius, bumper.impulse = 1.5, 18
	end
end

local function sendSnapshot(peer, slot)
	local phaseId = 1
	for i, name in ipairs(networkPhases) do
		if name == phase then
			phaseId = i
		end
	end
	local values = { protocol .. " state", holeSerial, phaseId, phase == "lobby" and 0 or holeIndex,
		selected or 1, slot, playerCount, simultaneous and 1 or 0, #round, playTime or 0 }
	for _, course in ipairs(round) do
		values[#values + 1] = course
	end
	for i = 1, playerCount do
		local player = players[i]
		local position = player.position
		values[#values + 1] = string.format("%d %.4f %.4f %.4f %d %d %d",
			position and (phase == "transfer" or not player.finished) and 1 or 0, position and position.x or 0,
			position and position.y or 0, position and position.z or 0, player.ready and 1 or 0,
			player.strokes or 0, player.holed and 2 or (player.finished and 1 or 0))
		for h = 1, #round do
			values[#values + 1] = player.scores[h] or 0
		end
		for slotIndex = 1, 3 do
			values[#values + 1] = player.items[slotIndex] or 0
		end
		values[#values + 1] = player.boostUntil or 0
		values[#values + 1] = player.aimEffect or 0
		values[#values + 1] = player.wildAim and 1 or 0
	end
	local field = phase ~= "lobby" and activeHole.powers
	local mask = 0
	if field then
		for i, pickup in ipairs(field.pickups) do
			if playTime < pickup.availableAt then
				mask = mask + 2 ^ (i - 1)
			end
		end
	end
	values[#values + 1] = string.format("%d %.4f %.4f %.4f %d", mask, field and field.windUntil or 0,
		field and field.windX or 0, field and field.windZ or 0, field and #field.bumpers or 0)
	if field then
		for _, bumper in ipairs(field.bumpers) do
			values[#values + 1] = string.format("%.4f %.4f %.4f", bumper.x, bumper.y, bumper.z)
		end
	end
	g_net.send(peer, table.concat(values, " "))
end

local function integer(value, low, high)
	return value and value >= low and value <= high and value % 1 == 0
end

local function readSnapshot(payload)
	local values = {}
	for token in payload:gmatch("%S+") do
		local value = tonumber(token)
		if not value or value ~= value or math.abs(value) > 1000000000 then
			return
		end
		values[#values + 1] = value
	end
	local serial, phaseId, hole, turn, slot, count, party, numHoles, time = table.unpack(values, 1, 9)
	if not integer(serial, holeSerial, 1000000000) or not integer(phaseId, 1, #networkPhases)
		or not integer(count, 1, #players) or not integer(slot, 1, count) or not integer(turn, 1, count)
		or not integer(party, 0, 1) or not integer(numHoles, 0, #holes)
		or not integer(hole, phaseId == 1 and 0 or 1, phaseId == 1 and 0 or numHoles)
		or not time or time < 0 then
		return
	end
	local courses = {}
	for i = 1, numHoles do
		local index = values[9 + i]
		if not integer(index, 1, #holes) then
			return
		end
		courses[i] = index
	end
	local stride = 13 + numHoles
	local fieldOffset = 9 + numHoles + count * stride
	local mask, windUntil, wx, wz, numBumpers = table.unpack(values, fieldOffset + 1, fieldOffset + 5)
	if not integer(numBumpers, 0, powers and powers.maxBumpers or 0)
		or #values ~= fieldOffset + 5 + numBumpers * 3 or not integer(mask, 0, 65535) then
		return
	end
	for i = fieldOffset + 6, #values do
		if math.abs(values[i]) > 1048576 then
			return
		end
	end
	for i = 1, count do
		local offset = 9 + numHoles + (i - 1) * stride + 7 + numHoles
		for j = 1, 3 do
			if not integer(values[offset + j], 0, powers and #powers.items or 0) then
				return
			end
		end
		if not integer(values[offset + 5], 0, powers and powers.aim.split or 0)
			or not integer(values[offset + 6], 0, 1) then
			return
		end
	end
	local newHole = phase ~= networkPhases[phaseId] or serial ~= holeSerial
	if newHole then
		drag, armedPower = nil, nil
	end
	holeSerial, phase, holeIndex, selected = serial, networkPhases[phaseId], hole, turn
	localPlayer, playerCount, simultaneous, round, playTime = slot, count, party == 1, courses, time
	if hole > 0 then
		showCourse(holes[courses[hole]], phase == "transfer" and "round" or "playing")
	else
		showCourse(activeHole)
	end
	for i, player in ipairs(players) do
		local offset = 9 + numHoles + (i - 1) * stride
		local visible = (phase == "playing" or phase == "transfer") and i <= count and values[offset + 1] == 1
		player.node:setVisible(visible)
		if i <= count then
			local strokes, finished = values[offset + 6], values[offset + 7]
			player.strokes, player.finished, player.holed = strokes, finished ~= 0, finished == 2
			player.ready = phase == "playing" and values[offset + 5] == 1
			if visible then
				local x, y, z = values[offset + 2], values[offset + 3], values[offset + 4]
				if not player.position or math.abs(x - player.position.x) >= 0.00005
					or math.abs(y - player.position.y) >= 0.00005 or math.abs(z - player.position.z) >= 0.00005 then
					player.position = g_vec3.new(x, y, z)
					local display = player.displayPosition
					if not display or newHole or player.ready
						or (phase ~= "transfer" and (x - display.x) ^ 2 + (y - display.y) ^ 2 + (z - display.z) ^ 2 > 64) then
						player.displayPosition, player.snapshotOrigin = player.position, nil
						player.node:setLocalPosition(x, y, z)
					else
						player.snapshotOrigin, player.snapshotAge = display, 0
					end
				elseif (newHole or player.ready) and player.snapshotOrigin then
					player.displayPosition, player.snapshotOrigin = player.position, nil
					player.node:setLocalPosition(x, y, z)
				end
			else
				player.position, player.displayPosition, player.snapshotOrigin = nil, nil, nil
			end
			local scored = (phase == "scorecard" or phase == "transfer") and hole or math.max(0, hole - 1)
			for h = 1, scored do
				player.scores[h] = values[offset + 7 + h]
			end
			for h = #player.scores, scored + 1, -1 do
				player.scores[h] = nil
			end
			player.items = {}
			for j = 1, 3 do
				local item = values[offset + 7 + numHoles + j]
				if item > 0 then
					player.items[#player.items + 1] = item
				end
			end
			player.boostUntil = values[offset + 11 + numHoles]
			player.aimEffect = values[offset + 12 + numHoles]
			player.wildAim = values[offset + 13 + numHoles] == 1
		else
			player.position, player.displayPosition, player.snapshotOrigin = nil, nil, nil
		end
	end
	if powers and hole > 0 then
		local field = activeHole.powers
		field.windUntil, field.windX, field.windZ = windUntil, wx, wz
		for i, pickup in ipairs(field.pickups) do
			pickup.availableAt = math.floor(mask / 2 ^ (i - 1)) % 2 == 1 and math.huge or 0
		end
		for i = 1, numBumpers do
			local offset = fieldOffset + 5 + (i - 1) * 3
			field.bumpers[i] = { x = values[offset + 1], y = values[offset + 2], z = values[offset + 3] }
		end
		for i = #field.bumpers, numBumpers + 1, -1 do
			field.bumpers[i] = nil
		end
	end
end

local function readShot(slot, payload)
	if phase ~= "playing" or (not simultaneous and selected ~= slot) then
		return
	end
	local player = players[slot]
	if player.finished or not player.ready or player.shot then
		return
	end
	local serial, club, x, z, power, aimPhase = payload:match("^(%d+) (%d+) ([%d.-]+) ([%d.-]+) ([%d.]+) ([%d.]+)$")
	serial, club = tonumber(serial), clubs[tonumber(club)]
	x, z, power, aimPhase = tonumber(x), tonumber(z), tonumber(power), tonumber(aimPhase)
	if serial ~= holeSerial or not club or not x or not z or not power or power <= 0 or power > 1
		or not aimPhase or aimPhase > aimCycle + 0.000001 then
		return
	end
	if math.abs(x * x + z * z - 1) < 0.0001 then
		prepareShot(player, club, g_vec3.new(x, 0, z), power, aimPhase)
	end
end

local function readPower(slot, payload)
	if not powers or phase ~= "playing" or (not simultaneous and selected ~= slot) then
		return
	end
	local serial, item, x, z, opponent = payload:match("^(%d+) (%d+) ([%d.-]+) ([%d.-]+) (%d+)$")
	serial, item, x, z, opponent = tonumber(serial), tonumber(item), tonumber(x), tonumber(z), tonumber(opponent)
	local player = players[slot]
	if serial == holeSerial and integer(item, 1, #powers.items) and integer(opponent, 0, playerCount)
		and x and math.abs(x) <= 1048576 and z and math.abs(z) <= 1048576
		and powers.inventoryIndex(player, item) and not player.powerRequest then
		player.powerRequest = { item = item, x = x, z = z, opponent = opponent }
	end
end

local function updateNetworkMode()
	local mode = g_net.status()
	if mode == networkMode then
		return
	end
	sessionNotice = nil
	if networkMode == "offline" then
		offlinePlayerCount = playerCount
	elseif networkMode == "client" then
		round, simultaneous = offlineRound, offlineSimultaneous
		offlineRound, offlineSimultaneous = nil, nil
		if mode == "offline" then
			sessionNotice = "Connection to host closed."
		end
	end
	if mode == "client" then
		offlineRound, offlineSimultaneous = round, simultaneous
		pendingSave, saveNotice = nil, nil
	end
	if mode ~= "offline" then
		menu = "multiplayer"
	end
	networkMode, peers, holeSerial, snapshotTime = mode, {}, 0, 0
	localPlayer = mode ~= "client" and 1 or nil
	playerCount = mode == "offline" and offlinePlayerCount or 1
	returnToLobby()
end

local function updateNetwork(dt)
	updateNetworkMode()
	if networkMode == "offline" then
		return
	end
	for _ = 1, 32 do
		local event, peer, message = g_net.receive()
		if not event then
			break
		end
		if networkMode == "host" then
			if event == "connected" then
				if phase == "lobby" and playerCount < maxPlayers then
					peers[#peers + 1] = peer
					playerCount = 1 + #peers
					snapshotTime = 0
				else
					g_net.send(peer, protocol .. " unavailable")
				end
			else
				for i, remote in ipairs(peers) do
					if remote == peer then
						if event == "disconnected" then
							table.remove(peers, i)
							playerCount = 1 + #peers
							sessionNotice = "A guest left the game."
							returnToLobby()
							snapshotTime = 0
						elseif event == "message" and #message <= 128 and message:sub(1, #protocol + 6) == protocol .. " shot " then
							readShot(i + 1, message:sub(#protocol + 7))
						elseif event == "message" and #message <= 128 and message:sub(1, #protocol + 7) == protocol .. " power " then
							readPower(i + 1, message:sub(#protocol + 8))
						end
						break
					end
				end
			end
		elseif event == "disconnected" then
			localPlayer, sessionNotice = nil, "Host disconnected."
			returnToLobby()
		elseif event == "message" and peer == g_net.HOST then
			if message == protocol .. " unavailable" then
				sessionNotice = "Round in progress or lobby full."
			elseif #message <= 32 and message:sub(1, #protocol + 7) == protocol .. " sound " then
				playSound(message:sub(#protocol + 8))
			elseif #message <= 96 and message:sub(1, #protocol + 7) == protocol .. " event " and phase ~= "lobby" then
				local slot, cue, item, rest = message:sub(#protocol + 8):match("^(%d) (%l+) (%d+)(.*)$")
				if slot then
					local x, y, z = rest:match("^ ([%d%.%-]+) ([%d%.%-]+) ([%d%.%-]+)$")
					x, y, z = tonumber(x), tonumber(y), tonumber(z)
					if rest == "" or (x and y and z and math.max(math.abs(x), math.abs(y), math.abs(z)) <= 1048575) then
						reportEvent(tonumber(slot), cue, tonumber(item), x and g_vec3.new(x, y, z))
					end
				end
			elseif #message <= 4096 and message:sub(1, #protocol + 7) == protocol .. " state " then
				readSnapshot(message:sub(#protocol + 8))
			elseif phase == "lobby" and message:match("^G%d+ state ") then
				sessionNotice = "Different course catalog. Open the same scene as the host."
			end
		end
	end
	if networkMode == "host" then
		snapshotTime = snapshotTime - dt
		if snapshotTime <= 0 then
			for i, peer in ipairs(peers) do
				sendSnapshot(peer, i + 1)
			end
			snapshotTime = snapshotInterval
		end
	end
end

local function interpolatePlayers(dt)
	for _, player in ipairs(players) do
		if player.snapshotOrigin then
			player.snapshotAge = player.snapshotAge + dt
			local alpha = math.min(1, player.snapshotAge / snapshotInterval)
			local origin = player.snapshotOrigin
			local display = origin + (player.position - origin) * alpha
			player.node:setLocalPosition(display.x, display.y, display.z)
			player.displayPosition = display
			if alpha == 1 then
				player.snapshotOrigin = nil
			end
		end
	end
end

local function drawMainMenu(width, height)
	local panelWidth = math.min(320, width)
	local panelHeight = math.min(230, height)
	local buttonWidth = math.max(1, panelWidth - 38)
	local left = (width - panelWidth) / 2
	if width >= 820 then
		left = 18
		g_ui.setViewport(panelWidth + 32, 0, width - panelWidth - 32, height)
	end
	beginPanel("CLOVER / MINIGOLF", left, (height - panelHeight) / 2,
		panelWidth, panelHeight, 22)
	if g_ui.button("golf-quick-round", "Quick round", buttonWidth, 38) then
		menu = "quick"
	elseif g_ui.button("golf-multiplayer", "Multiplayer", buttonWidth, 38) then
		menu = "multiplayer"
	elseif g_ui.button("golf-quit", "Quit", buttonWidth, 38) then
		g_ui.leaveGame()
	end
	endPanel()
end

local function drawPauseMenu(width, height)
	local panelWidth = math.min(320, width)
	local panelHeight = math.min(230, height)
	local buttonWidth = math.max(1, panelWidth - 38)
	beginPanel(networkMode == "offline" and "PAUSED" or "ROUND MENU",
		(width - panelWidth) / 2, (height - panelHeight) / 2, panelWidth, panelHeight, 22)
	if g_ui.button("golf-resume-play", "Resume game", buttonWidth, 38) then
		paused = false
	elseif g_ui.button("golf-end-round", "End round", buttonWidth, 38) then
		returnToMainMenu()
	elseif g_ui.button("golf-quit-round", "Quit", buttonWidth, 38) then
		g_ui.leaveGame()
	end
	endPanel()
	if paused and networkMode == "offline" then
		g_ui.pauseSimulation()
	end
end

function tick(dt)
	g_ui.useGameMenu()
	updateNetwork(dt)
	local animate = not paused and (phase == "playing" or phase == "lobby")
	if animate and #activeHole.actors > 0 then animateScenery(activeHole, dt) end
	if networkMode == "client" then
		interpolatePlayers(dt)
	end
	if powers then
		powers.show(activeHole.powers, bumperModels, phase == "playing", playTime or 0)
	end
	if hazards and phase == "playing" then
		hazards.animateWindmills(activeHole.hazards, playTime)
		if networkMode == "client" then
			hazards.rotateSweepers(activeHole.hazards, playTime)
		end
	end
	if animate and activeHole.flag then
		local base = activeHole.flagBase
		activeHole.flag:setLocalPosition(base.x, base.y + 0.22 * math.sin((playTime or 0) * 3), base.z)
	end
	local advance = pressed(g_input.KEY.RETURN)
	local restart = pressed(g_input.KEY.R)
	local switch = pressed(g_input.KEY.TAB)
	local escape = pressed(g_input.KEY.ESCAPE)
	local size = g_ui.size()
	local width, height = math.max(1, size.x), math.max(1, size.y)
	local sidebar = math.min(286, math.max(1, width * 0.44))
	if phase == "lobby" then
		if escape and menu ~= "main" then
			returnToMainMenu()
		end
		if menu == "main" then
			drawMainMenu(width, height)
		else
			drawLobby(advance, width, height, sidebar)
		end
		g_ui.frameCamera(activeHole.green, nil, 0.42, 0.81)
		return
	end
	local overview = courseOverview and phase == "playing"
	if phase == "playing" then showCourse(activeHole, "playing") end
	local x, y = overview and 12 or sidebar + 12, 120
	local viewWidth, viewHeight = math.max(1, width - x - 18), math.max(1, height - y - 22)
	g_ui.setViewport(x, y, viewWidth, viewHeight)
	if overview then
		g_ui.frameCamera()
	else
		local follow = phase == "transfer" and players[localPlayer or 1].node or nil
		if follow and ocean then
			local p = follow:worldPosition()
			ocean:setLocalPosition(p.x, -4, p.z)
		end
		g_ui.frameCamera(follow and activeHole.group or activeHole.green, follow, 0.41, 0.94)
	end
	if escape then
		paused, drag, armedPower = not paused, nil, nil
	end
	if paused then
		drawPauseMenu(width, height)
		return
	end
	if phase == "scorecard" then
		drawResults(advance, width, height)
		return
	end
	if phase == "transfer" then
		if networkMode ~= "client" then
			moveToNextHole(dt)
		end
		beginPanel("NEXT HOLE", x, 12, viewWidth, 102, 16)
		g_ui.text(holes[round[math.min(holeIndex + (phase == "transfer" and 1 or 0), #round)]].name)
		endPanel()
		return
	end
	beginPanel("CAMERA CONTROLS", x, 12, viewWidth, 102, 16)
	g_ui.text("Right drag: orbit  |  Middle drag: pan  |  Wheel: zoom")
	g_ui.text("Touch: drag to putt  |  Two fingers: cancel, orbit and zoom")
	local openMenu = g_ui.button("golf-pause", "Menu")
	g_ui.sameLine()
	if g_ui.button("golf-overview", courseOverview and "Active hole" or "Course") then
		courseOverview, drag = not courseOverview, nil
	end
	endPanel()
	if openMenu then
		paused, drag, armedPower = true, nil, nil
		drawPauseMenu(width, height)
		return
	end
	if restart and networkMode ~= "client" then
		returnToMainMenu()
		return
	end
	if courseOverview then
		return
	end
	if networkMode == "offline" and simultaneous and switch then
		selectNext()
	end
	local controller = networkMode == "offline" and selected or localPlayer
	local player = players[controller or selected]
	for i, key in ipairs({ g_input.KEY.NUM_1, g_input.KEY.NUM_2, g_input.KEY.NUM_3 }) do
		if pressed(key) then
			player.club, drag = clubs[i], nil
		end
	end
	local direction, power = nil, 0
	local status = "Waiting for ball physics."
	local turn = simultaneous or controller == selected
	local canAct = controller and turn and player.position and player.ready and not player.shot and not player.finished
		and (simultaneous or playerCount == 1 or not turnTaken)
	local targeting = updatePowerTarget(player, canAct)
	if player.position then
		if not targeting then
			direction, power = aim(player, player.position, canAct, dt)
		end
		if canAct and not drag and player.strokes == 0 then
			drawTargetCircle(player.position.x, player.position.y - 0.38, player.position.z, 0.86)
		end
		status = player.ready and "Drag back and release to putt." or "Ball rolling"
		if not turn then
			status = "Waiting for " .. playerColors[selected] .. " to play."
		elseif player.penaltyUntil and playTime < player.penaltyUntil and not drag then
			status = "Out of bounds. One penalty stroke."
		end
	elseif player.finished then
		status = "Waiting for the other players."
	end
	drawHud(status, player, direction, power, sidebar, height, canAct)
end
