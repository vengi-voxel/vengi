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
	local wheel = course.wheel and assert(nodes["Golf Wheel " .. index])
	return { course = course, wheel = wheel, origin = group:worldPosition(), catalog = catalog, rotors = rotors, mills = mills }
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

-- Only the host advances a captive ball. The normal snapshots carry its position.
function M.guide(field, player, dt, x, y, z, vx, vz)
	local course, origin = field.course, field.origin
	local loop, scoop = course.loop, course.scoop
	if not loop and not scoop then return end
	local floor = origin.y + field.catalog.surfaceOffset + 3
	local px, pz = x - origin.x, z - origin.z
	local state = player.guide
	if not state then
		if y < floor or y > floor + 1 then return end
		if loop and px >= loop.x - 0.6 and px < loop.x + 0.6 and math.abs(pz-loop.z) < 1.1
				and vx > 1 and math.abs(vz) < vx * 0.4 then
			state = {angle = 0, speed = vx}
		elseif scoop and (px-scoop.x)^2 + (pz-scoop.z)^2 < 1.65^2 then
			state = {time = 0}
		else
			return
		end
		player.guide = state
	end
	local height
	local exitX, exitY = 0, 0
	if loop then
		-- Integrate gravity along the tangent, with rolling resistance on the track.
		local dx = loop.span/(2*math.pi) + loop.radius*math.cos(state.angle)
		local dy = loop.radius*math.sin(state.angle)
		local length = math.sqrt(dx*dx + dy*dy + 1/math.pi^2)
		state.speed = state.speed - dt * (9.81*dy/length + 0.1*state.speed)
		state.angle = state.angle + dt*state.speed/length
		if state.angle >= 2*math.pi or state.angle < 0 then
			state.angle = state.angle < 0 and 0 or 2*math.pi
			exitX = state.speed
			player.guide = nil
		end
		px, height, pz = field.catalog.loopPoint(loop, state.angle)
	else
		state.time = state.time + dt
		px, pz = scoop.x, scoop.z
		height = 0.75 - 0.45 * math.sin(math.pi * math.min(1, state.time / 0.42))
		if state.time >= 0.42 then
			exitX, exitY = 16, 8
			player.guide = nil
		end
	end
	local pos = g_vec3.new(origin.x+px, floor+0.53+height, origin.z+pz)
	assert(player.node:resetPhysicsBody(pos, nil, g_vec3.new(exitX,exitY,0)))
	return pos, player.guide == nil
end

local function rotorMotion(rotor, time)
	local angle = rotor.omega * time
	if rotor.swing then
		return rotor.swing * math.sin(angle), rotor.omega * rotor.swing * math.cos(angle)
	end
	return angle, rotor.omega
end

function M.rotateSweepers(hazards, time)
	if hazards.wheel then
		hazards.wheel:setLocalOrientation(g_quat.rotateX(hazards.course.wheel.omega*time))
	end
	for i, rotor in ipairs(hazards.course.rotors or {}) do
		hazards.rotors[i]:setLocalOrientation(g_quat.rotateY(-rotorMotion(rotor, time)))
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

-- A spring is a capsule. Resolve against its nearest point, including both rounded ends.
local function bumperKick(player, bumper, x, y, z, vx, vz)
	local bx, bz = x - bumper.x, z - bumper.z
	if bumper.length then
		local ax, az = math.cos(bumper.angle), math.sin(bumper.angle)
		local extent = bumper.length / 2 - 0.4
		local along = math.max(-extent, math.min(extent, bx * ax + bz * az))
		bx, bz = bx - ax * along, bz - az * along
	end
	local distance = math.sqrt(bx * bx + bz * bz)
	local inside = y >= bumper.y and y < bumper.y + 1.65 and distance < bumper.radius + 0.51
	if not entered(player, bumper, inside) then return end
	if distance < 0.0001 then
		return bumper.impulse, 0
	end
	local nx, nz = bx / distance, bz / distance
	local normal = vx * nx + vz * nz
	if normal > 0 then return end
	-- Preserve tangential motion. The spring adds energy once per contact.
	local rebound = math.min(44, math.sqrt((0.82 * normal)^2 + bumper.impulse^2))
	return (rebound - normal) * nx, (rebound - normal) * nz
end

function M.kartPose(kart, time)
	local a = time*kart.rate + kart.phase
	return kart.z + kart.travel*math.sin(a), kart.travel*kart.rate*math.cos(a)
end

function M.step(hazards, player, dt, time, x, y, z, vx, vz, grounded, moving, powers)
	local course, origin = hazards.course, hazards.origin
	local dx, dy, dz = 0, 0, 0
	local hit, cushion, rolling = false, nil, false
	for i, bumper in ipairs(powers and powers.bumpers or {}) do
		local bx, bz = bumperKick(player, bumper, x, y, z, vx, vz)
		if bx then
			dx, dz, hit, cushion = dx + bx, dz + bz, true, #course.cushions + i
		end
	end
	x, y, z = x - origin.x, y - origin.y - hazards.catalog.surfaceOffset, z - origin.z
	local wheel = course.wheel
	if wheel then
		local a = wheel.omega*time
		local h, l = y + hazards.catalog.surfaceOffset - wheel.y, z - wheel.z
		local up = h*math.cos(a) + l*math.sin(a)
		local side = l*math.cos(a) - h*math.sin(a)
		local blocked = h*h+l*l < (wheel.radius+0.51)^2 and up < math.abs(side)+0.72
		if entered(player, wheel, blocked and math.abs(x-wheel.x)<1.01) then
			dx, dy, hit = -1.25*vx, -3, true
		end
	end
	for _, kart in ipairs(course.karts or {}) do
		local center, speed = M.kartPose(kart, time)
		local bx, bz = bumperKick(player, kart, x, y, z + kart.z - center, vx, vz-speed)
		if bx then dx, dz, hit = dx + bx, dz + bz, true end
	end
	for _, pad in ipairs(course.speeders or {}) do
		local sx, sz = math.sin(pad.angle), math.cos(pad.angle)
		local px, pz = x - pad.x, z - pad.z
		local across = math.max(0, math.abs(px * sz - pz * sx) - pad.w / 2)
		local along = math.max(0, math.abs(px * sx + pz * sz) - pad.d / 2)
		local onPad = grounded and y >= pad.y and y < pad.y + 1 and across * across + along * along < 0.51 ^ 2
		if entered(player, pad, onPad) then
			local boost = pad.speed - vx * sx - vz * sz
			-- Jump pads need a fixed launch speed to reach the landing area.
			if not pad.jump then boost = math.max(pad.speed * 0.3, boost) end
			local lateral = (vx * sz - vz * sx) * (pad.jump and 0.9 or 0.75)
			dx, dy, dz = dx + boost * sx - lateral * sz, dy + (pad.jump or 0), dz + boost * sz + lateral * sx
			hit = hit or boost > 0 or lateral ~= 0 or dy > 0
		end
	end
	for i, bumper in ipairs(course.cushions) do
		local bx, bz = bumperKick(player, bumper, x, y, z, vx, vz)
		if bx then
			dx, dz, hit, cushion = dx + bx, dz + bz, true, i
		end
	end
	for _, rotor in ipairs(course.rotors or {}) do
		local angle, omega = rotorMotion(rotor, time)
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
			local swing = along * omega
			if rotor.shape or swing * across > 0 then
				if rotor.shape then
					dx, dz = dx - pz * omega * 2, dz + px * omega * 2
				else
					local speed = swing < 0 and -math.max(4, -swing * 2) or math.max(4, swing * 2)
					dx, dz = dx - rz * speed, dz + rx * speed
				end
				hit = true
			end
		end
	end
	local cup = course.cup
	if cup and cup.funnel and grounded then
		local fx, fz = cup.x - x, cup.z - z
		local r = math.sqrt(fx*fx + fz*fz)
		if r < cup.funnel and r > 0.01 then
			-- Pull downhill only inside the recessed bowl and damp tangential speed.
			local drag = math.min(1, 1.8 * dt)
			dx = dx + fx / r * 14 * dt - vx * drag
			dz = dz + fz / r * 14 * dt - vz * drag
			rolling = true
		end
	end
	local ramp = course.ramp
	if ramp and grounded and x >= ramp.x and x < ramp.x+ramp.run then
		-- Keep the ball rolling down the slope even below the engine sleep threshold.
		dx = dx + dt * 9.81 * ramp.drop/ramp.run
		rolling = true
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
	return hit, cushion, rolling
end

return M
