local M = {}

function M.bind(catalog, index, group, nodes)
	local course = catalog[index]
	local rotors = {}
	for i in ipairs(course.rotors or {}) do
		rotors[i] = assert(nodes[string.format("Golf Rotor %d.%d", index, i)])
	end
	local mills = {}
	for i in ipairs(course.windmills or {}) do
		local cap = nodes[string.format("Golf Mill Cap %d.%d", index, i)]
		local sail = nodes[string.format("Golf Mill Sail %d.%d", index, i)]
		if cap and sail then
			mills[i] = { cap = cap, sail = sail }
		end
	end
	return { course = course, origin = group:worldPosition(), catalog = catalog, rotors = rotors, mills = mills }
end

function M.setVisible(hazards, visible, active)
	for _, node in ipairs(hazards.rotors) do
		node:setVisible(visible)
		node:physicsBodyType(active and "static" or "none")
	end
end

local function millAngle(mill, time)
	return mill.angle + mill.sweep * math.sin(time * mill.rate)
end

function M.rotateSweepers(hazards, time)
	for i, rotor in ipairs(hazards.course.rotors or {}) do
		hazards.rotors[i]:setLocalOrientation(g_quat.rotateY(-rotor.omega * time))
	end
end

function M.animateWindmills(hazards, time)
	for i, mill in pairs(hazards.mills) do
		mill.cap:setLocalOrientation(g_quat.rotateY(millAngle(hazards.course.windmills[i], time)))
		mill.sail:setLocalOrientation(g_quat.rotateZ(time * 2))
	end
end

function M.wind(course, x, z, time, powers)
	local wx, wz = 0, 0
	for _, mill in ipairs(course.windmills or {}) do
		local dx, dz = x - mill.x, z - mill.z
		local distance = math.sqrt(dx * dx + dz * dz)
		if distance < mill.radius then
			local angle = millAngle(mill, time)
			local strength = mill.strength * (1 - distance / mill.radius)
			wx, wz = wx + math.sin(angle) * strength, wz + math.cos(angle) * strength
		end
	end
	if powers and time < powers.windUntil then
		wx, wz = wx + powers.windX, wz + powers.windZ
	end
	return wx, wz
end

local function entered(player, obstacle, inside)
	if not inside then
		player.contacts[obstacle] = nil
		return false
	end
	if player.contacts[obstacle] then
		return false
	end
	player.contacts[obstacle] = true
	return true
end

local function bumperKick(player, bumper, x, y, z)
	local bx, bz = x - bumper.x, z - bumper.z
	local distance = math.sqrt(bx * bx + bz * bz)
	if entered(player, bumper, y >= bumper.y and y < bumper.y + 1.4 and distance < bumper.radius + 0.51) then
		if distance < 0.0001 then
			return bumper.impulse, 0
		end
		return bumper.impulse * bx / distance, bumper.impulse * bz / distance
	end
end

function M.step(hazards, player, dt, time, x, y, z, vx, vz, grounded, moving, powers)
	local course, origin = hazards.course, hazards.origin
	local dx, dy, dz = 0, 0, 0
	local hit = false
	for _, bumper in ipairs(powers and powers.bumpers or {}) do
		local bx, bz = bumperKick(player, bumper, x, y, z)
		if bx then
			dx, dz, hit = dx + bx, dz + bz, true
		end
	end
	x, y, z = x - origin.x, y - origin.y - hazards.catalog.surfaceOffset, z - origin.z
	for _, pad in ipairs(course.speeders or {}) do
		local sx, sz = math.sin(pad.angle), math.cos(pad.angle)
		local px, pz = x - pad.x, z - pad.z
		local across = math.max(0, math.abs(px * sz - pz * sx) - pad.w / 2)
		local along = math.max(0, math.abs(px * sx + pz * sz) - pad.d / 2)
		local onPad = grounded and y >= pad.y and y < pad.y + 1 and across * across + along * along < 0.51 ^ 2
		if entered(player, pad, onPad) then
			local boost = math.max(0, pad.speed - vx * sx - vz * sz)
			local lateral = (vx * sz - vz * sx) * 0.75
			dx, dy, dz = dx + boost * sx - lateral * sz, dy + (pad.jump or 0), dz + boost * sz + lateral * sx
			hit = hit or boost > 0 or lateral ~= 0 or dy > 0
		end
	end
	for _, bumper in ipairs(course.bumpers or {}) do
		local bx, bz = bumperKick(player, bumper, x, y, z)
		if bx then
			dx, dz, hit = dx + bx, dz + bz, true
		end
	end
	for _, rotor in ipairs(course.rotors or {}) do
		local angle = rotor.omega * time
		local rx, rz = math.cos(angle), math.sin(angle)
		local px, pz = x - rotor.x, z - rotor.z
		local along, across = px * rx + pz * rz, pz * rx - px * rz
		local reach = rotor.radius + 0.51
		local length = rotor.length
		local inside = math.max(0, math.abs(along) - length) ^ 2 + across ^ 2 < reach ^ 2
		if rotor.shape == "cross" then
			inside = inside or math.max(0, math.abs(across) - length) ^ 2 + along ^ 2 < reach ^ 2
		elseif rotor.shape == "triangle" then
			inside = along >= -length / 2 - 0.51 and math.sqrt(3) * math.abs(across) <= length - along + 1.02
		end
		if entered(player, rotor, y >= rotor.y and y < rotor.y + 1.4 and inside) then
			local swing = along * rotor.omega
			if rotor.shape or swing * across > 0 then
				if rotor.shape then
					dx, dz = dx - pz * rotor.omega * 2, dz + px * rotor.omega * 2
				else
					local speed = swing < 0 and -math.max(4, -swing * 2) or math.max(4, swing * 2)
					dx, dz = dx - rz * speed, dz + rx * speed
				end
				hit = true
			end
		end
	end
	if moving then
		local wx, wz = M.wind(course, x, z, time, powers)
		local scale = dt
		local force = math.sqrt(wx * wx + wz * wz)
		if grounded and force > 0 then
			scale = dt * math.min(0.8, 1.5 / force)
		end
		dx, dz = dx + wx * scale, dz + wz * scale
		if grounded then
			local drag = math.min(1, (hazards.catalog.resistance(course, x, z) - 1) * dt)
			dx, dz = dx - vx * drag, dz - vz * drag
		end
	end
	if dx ~= 0 or dy ~= 0 or dz ~= 0 then
		local mass = player.node:physicsMass()
		player.node:applyImpulse(dx * mass, dy * mass, dz * mass)
	end
	return hit
end

return M
