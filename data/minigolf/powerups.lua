local M = {
	capacity = 3,
	maxBumpers = 12,
	pickupEdge = 5,
	pickupVoxelScale = 0.125,
	items = {
		{ key = "boost", label = "Overdrive", short = "Boost", duration = 8, multiplier = 1.4 },
		{ key = "sticky", label = "Sticky Shot", short = "Stick", target = "opponent" },
		{ key = "tailwind", label = "Tailwind", short = "Wind", target = "direction", duration = 9 },
		{ key = "teleport", label = "Teleport", short = "Warp", target = "ground", range = 14 },
		{ key = "bumper", label = "Place Bumper", short = "Bump", target = "ground", range = 16 },
		{ key = "ice", label = "Ice Field", short = "Ice", duration = 8, friction = 0.3 },
		{ key = "focus", label = "Steady Aim", short = "Focus" },
		{ key = "scramble", label = "Split Aim", short = "Split", target = "opponent" },
		{ key = "wild", label = "Wild Aim", short = "Wild", target = "opponent" },
	},
}

local itemIds = {}
M.aim = { normal = 0, focus = 1, split = 2 }
for i, item in ipairs(M.items) do
	itemIds[item.key] = i
end

function M.pickupName(hole, slot)
	return string.format("Golf Pickup %d.%d", hole, slot)
end

function M.bind(course, index, nodes)
	local pickups = {}
	for i, entry in ipairs(course.pickups or {}) do
		local node = assert(nodes[M.pickupName(index, i)])
		pickups[i] = { node = node, home = node:worldPosition(), item = assert(itemIds[entry.item]),
			respawn = entry.respawn or 12, availableAt = 0 }
	end
	return { pickups = pickups, bumpers = {}, iceUntil = 0, windUntil = 0, windX = 0, windZ = 0 }
end

function M.resetPlayer(player)
	player.items, player.boostUntil, player.powerRequest = {}, 0, nil
	player.sticky, player.nextPower = false, 0
	player.aimEffect = M.aim.normal
	player.wildAim = false
	if player.iced then
		player.node:physicsFriction(player.friction)
		player.iced = false
	end
end

function M.setIce(player, field, now)
	local iced = now < field.iceUntil
	if iced ~= (player.iced or false) then
		player.node:physicsFriction(iced and player.friction * M.items[6].friction or player.friction)
		player.iced = iced
	end
end

local function pickupPose(pickup, slot, time)
	return pickup.home.y + 0.125 * math.sin(time * 2 + slot), time + slot
end

local function touchesPickup(pickup, slot, position, now)
	local y, angle = pickupPose(pickup, slot, now)
	local sx, sz = math.sin(angle), math.cos(angle)
	local dx, dz = position.x - pickup.home.x, position.z - pickup.home.z
	local halfSize = (M.pickupEdge + 0.5) * M.pickupVoxelScale
	local x = math.max(0, math.abs(dx * sz - dz * sx) - halfSize)
	local z = math.max(0, math.abs(dx * sx + dz * sz) - halfSize)
	local vertical = math.max(0, math.abs(position.y - y) - halfSize)
	return x * x + vertical * vertical + z * z <= 0.51 ^ 2
end

function M.collect(field, player, position, now)
	if #player.items >= M.capacity then
		return false
	end
	for slot, pickup in ipairs(field.pickups) do
		if now >= pickup.availableAt and touchesPickup(pickup, slot, position, now) then
			local owned = false
			for _, id in ipairs(player.items) do
				owned = owned or id == pickup.item
			end
			if not owned then
				player.items[#player.items + 1] = pickup.item
				pickup.availableAt = now + pickup.respawn
				return true
			end
		end
	end
	return false
end

function M.show(field, bumperModels, playing, now)
	for i, pickup in ipairs(field.pickups) do
		local visible = playing and now >= pickup.availableAt
		pickup.node:setVisible(visible)
		if visible then
			local position = pickup.home
			local y, angle = pickupPose(pickup, i, now)
			pickup.node:setLocalPosition(position.x, y, position.z)
			pickup.node:setLocalOrientation(g_quat.rotateY(angle))
		end
	end
	for i, node in ipairs(bumperModels) do
		local bumper = playing and field.bumpers[i] or nil
		node:setVisible(bumper ~= nil)
		if bumper then
			node:setLocalPosition(bumper.x, bumper.y, bumper.z)
		end
	end
end

function M.reset(field)
	for _, pickup in ipairs(field.pickups) do
		pickup.availableAt = 0
	end
	field.bumpers = {}
	field.iceUntil, field.windUntil, field.windX, field.windZ = 0, 0, 0, 0
end

function M.shotScale(player, now)
	return now < (player.boostUntil or 0) and M.items[1].multiplier or 1
end

local function aimDirection(direction, angle)
	local c, s = math.cos(angle), math.sin(angle)
	return g_vec3.new(direction.x * c - direction.z * s, 0, direction.x * s + direction.z * c)
end

function M.aimDirections(player, direction, phase)
	if player.aimEffect == M.aim.focus then
		return { direction }
	end
	local sway = math.rad(player.wildAim and 55 or 6) * math.sin(phase)
	if player.aimEffect == M.aim.split then
		local spread = math.rad(17)
		return { aimDirection(direction, sway - spread), aimDirection(direction, sway), aimDirection(direction, sway + spread) }
	end
	return { aimDirection(direction, sway) }
end

local function ground(hole, player, x, z, range)
	local position, cup = player.position, hole.cup
	if (position.x - x) ^ 2 + (position.z - z) ^ 2 > range ^ 2
		or (cup.x - x) ^ 2 + (cup.z - z) ^ 2 < 9 then
		return
	end
	local hazard = hole.hazards
	local course = hazard.course
	local localX, localZ = x - hazard.origin.x, z - hazard.origin.z
	local height = hazard.catalog.height(course, localX, localZ)
	local water = course.water
	if not height or (water and localX >= water.x and localX < water.x + water.w
		and localZ >= water.z and localZ < water.z + water.d) then
		return
	end
	height = height + hazard.catalog.surfaceOffset + hazard.origin.y
	local top = height + 0.25
	local hit, _, _, y, _, _, normalY = g_scenegraph.raycast(x, top, z, x, height - 0.25, z, player.node:id())
	if not hit or normalY < 0.9 then
		return
	end
	if hit == hole.green:id() then
		return y
	end
	for _, model in ipairs(hole.terrain) do
		if hit == model:id() then
			return y
		end
	end
end

function M.targetGround(hole, player, itemId, x, z, players, playerCount)
	local item = M.items[itemId]
	local y = ground(hole, player, x, z, item.range)
	if not y then
		return nil
	end
	if item.key == "teleport" then
		for i = 1, playerCount do
			local other = players[i]
			local position = not other.finished and other ~= player and other.position
			if position and math.abs(position.y - y) < 1.6 and (position.x - x) ^ 2 + (position.z - z) ^ 2 < 2.25 then
				return nil
			end
		end
	else
		if #hole.powers.bumpers >= M.maxBumpers then
			return nil
		end
		for i = 1, playerCount do
			local position = not players[i].finished and players[i].position
			if position and (position.x - x) ^ 2 + (position.z - z) ^ 2 < 4 then
				return nil
			end
		end
	end
	return y
end

function M.inventoryIndex(player, itemId)
	for i, id in ipairs(player.items) do
		if id == itemId then
			return i
		end
	end
end

function M.use(hole, player, itemId, x, z, target, players, playerCount, now)
	local item = M.items[itemId]
	local inventoryIndex = M.inventoryIndex(player, itemId)
	if not inventoryIndex or not player.ready or not player.position or now < player.nextPower then
		return
	end
	local field = hole.powers
	if item.key == "boost" then
		player.boostUntil = now + item.duration
	elseif item.key == "ice" then
		field.iceUntil = now + item.duration
	elseif item.key == "focus" then
		if player.aimEffect == M.aim.focus then
			return
		end
		player.aimEffect = M.aim.focus
	elseif item.key == "scramble" then
		local opponent = players[target]
		if not opponent or target > playerCount or opponent == player or opponent.finished
			or opponent.aimEffect ~= M.aim.normal then
			return
		end
		opponent.aimEffect = M.aim.split
	elseif item.key == "wild" then
		local opponent = players[target]
		if not opponent or target > playerCount or opponent == player or opponent.finished or opponent.wildAim then
			return
		end
		opponent.wildAim = true
	elseif item.key == "sticky" then
		local opponent = players[target]
		if not opponent or target > playerCount or opponent == player or opponent.finished or opponent.sticky then
			return
		end
		opponent.sticky = true
	elseif item.key == "tailwind" then
		local dx, dz = x - player.position.x, z - player.position.z
		local length = math.sqrt(dx * dx + dz * dz)
		if length < 0.01 then
			return
		end
		field.windX, field.windZ = 2.8 * dx / length, 2.8 * dz / length
		field.windUntil = now + item.duration
	else
		local y = M.targetGround(hole, player, itemId, x, z, players, playerCount)
		if not y then
			return
		end
		if item.key == "teleport" then
			local destination = g_vec3.new(x, y + 0.55, z)
			if not player.node:resetPhysicsBody(destination) then
				return
			end
			player.position, player.checkpoint, player.contacts = destination, destination, {}
			player.ready = false
		else
			field.bumpers[#field.bumpers + 1] = { x = x, y = y, z = z, radius = 1.5, impulse = 18 }
		end
	end
	table.remove(player.items, inventoryIndex)
	player.nextPower = now + 0.6
	return item.key
end

return M
