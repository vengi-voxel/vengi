local ballRadius = 0.51
local ballDiameterVoxels = 21

local themes = {
	desert = { { 183, 151, 102 }, { 201, 170, 119 }, { 119, 92, 66 } },
	jungle = { { 42, 124, 111 }, { 51, 145, 124 }, { 93, 110, 72 } },
	arcade = { { 36, 187, 198 }, { 42, 196, 205 }, { 132, 47, 166 } },
}

function description()
	return "Build the Clover Green round and embed its SceneScript"
end

function arguments()
	return {
		{ name = "rules", desc = "Path to the putting SceneScript", type = "string", default = "data/minigolf/putt.lua" },
		{ name = "players", desc = "Initial local player count", type = "int", default = "2", min = "1", max = "4" },
		{ name = "audio", desc = "Directory for the game's WAV clips", type = "string", default = "data/minigolf/audio" },
		{ name = "courses", desc = "Path to the course catalog", type = "string", default = "data/minigolf/courses.lua" },
		{ name = "hazards", desc = "Path to the course hazards module", type = "string", default = "data/minigolf/hazards.lua" },
		{ name = "windmill", desc = "Path to the voxel windmill generator", type = "string", default = "data/minigolf/windmill.lua" },
		{ name = "checkpoints", desc = "Path to the round checkpoint module", type = "string", default = "data/minigolf/checkpoints.lua" },
		{ name = "powerups", desc = "Path to the power-up rules", type = "string", default = "data/minigolf/powerups.lua" },
	}
end

local function coursePalette(theme)
	local palette = g_palette.new()
	palette:setSize(12)
	palette:setColor(0, 69, 150, 88)
	palette:setColor(1, 53, 121, 71)
	palette:setColor(2, 102, 71, 48)
	palette:setColor(3, 228, 198, 129)
	palette:setColor(4, 33, 48, 47)
	palette:setColor(5, 245, 245, 230)
	palette:setColor(6, 235, 119, 62)
	palette:setColor(7, 86, 175, 255)
	palette:setColor(8, 252, 130, 170)
	palette:setColor(9, 255, 223, 91)
	palette:setColor(10, 38, 110, 195)
	palette:setColor(11, 210, 77, 117)
	if themes[theme] then
		for i, rgb in ipairs(themes[theme]) do
			palette:setColor(i - 1, table.unpack(rgb))
		end
	end
	return palette
end

local function marker(name, position, course)
	local point = g_scenegraph.new(name, "Point", true, course:id())
	point:keyFrame(0):setLocalTranslation(position)
end

local function makeFlag(index, course, x, y, z)
	local flag = g_scenegraph.new("Golf Flag " .. index, g_region.new(-2, 0, 0, 11, 23, 1), index == 1, course:id())
	flag:setPalette(coursePalette())
	flag:setPivot(g_vec3.new(0), false)
	flag:setProperty("collision", "false")
	local frame = flag:keyFrame(0)
	frame:setLocalScale(g_vec3.new(0.125))
	frame:setLocalTranslation(g_vec3.new(x, y + 0.6, z))
	local volume = flag:volume()
	for height = 0, 23 do
		volume:setVoxel(0, height, 0, 5)
	end
	for u = 1, 11 do
		for height = 14 + math.floor(u / 4), 22 do
			volume:setVoxel(u, height, 0, height == 22 and 9 or 6)
		end
	end
end

local function makeSparkles(name, count, speed, life, r, g, b)
	local emitter = g_scenegraph.new(name, "ParticleEmitter", true, 0)
	local settings = {
		count = count, speed = speed, life = life, speed_variation = 0.4, life_variation = 0.2,
		size = 0.30, gravity = 15, spread = 75, shape = 2, aspect = 3, emission = 1,
		r = r, g = g, b = b, r_mid = r, g_mid = g, b_mid = b,
		r_end = r, g_end = g, b_end = b, a_end = 0,
		size_start = 0.8, size_mid = 0.55, size_end = 0.1,
	}
	for key, value in pairs(settings) do
		emitter:setProperty("particle." .. key, tostring(value))
	end
end

local function makeBall(name, palette, normals, tee, color, active)
	local last = ballDiameterVoxels - 1
	local center = last / 2
	local radius = ballDiameterVoxels / 2
	local ball = g_scenegraph.new(name, g_region.new(0, 0, 0, last, last, last), active, 0)
	ball:setPalette(palette)
	ball:setNormalPalette(normals)
	local ballVolume = ball:volume()
	for z = 0, last do
		for y = 0, last do
			for x = 0, last do
				local dx, dy, dz = x - center, y - center, z - center
				local distanceSquared = dx * dx + dy * dy + dz * dz
				if distanceSquared <= radius ^ 2 then
					local normal
					-- The farthest face neighbor is one step along the largest component.
					if distanceSquared + 2 * math.max(math.abs(dx), math.abs(dy), math.abs(dz)) + 1 > radius ^ 2 then
						-- Voxel normal index zero means no normal.
						normal = normals:match(dx, dy, dz) + 1
					end
					ballVolume:setVoxel(x, y, z, color, normal)
				end
			end
		end
	end
	ball:setPivot(g_vec3.new(0.5, 0.5, 0.5), false)
	local ballScale = ballRadius / radius
	ball:keyFrame(0):setLocalScale(g_vec3.new(ballScale, ballScale, ballScale))
	ball:keyFrame(0):setLocalTranslation(tee)
	ball:physicsBodyType(active and "kinematic" or "none")
	ball:physicsColliderShape("sphere")
	ball:physicsStepUp(false)
	ball:physicsFriction(0.63)
	ball:physicsBounciness(0.55)
end

local function inside(x, z, rect)
	return x >= rect.x and x < rect.x + rect.w and z >= rect.z and z < rect.z + rect.d
end

local function obstacleTile(hole, x, z, tile)
	for _, bumper in ipairs(hole.bumpers or {}) do
		if (x - bumper.x) ^ 2 + (z - bumper.z) ^ 2 < bumper.radius ^ 2 then
			return 11
		end
	end
	return tile
end

local function makeSpeeders(index, hole, course, surfaceOffset)
	for i, pad in ipairs(hole.speeders or {}) do
		local width, depth = math.floor(pad.w * 2), math.floor(pad.d * 2)
		assert(width > 0 and depth > 0, "Invalid speeder dimensions")
		local model = g_scenegraph.new(string.format("Golf Speeder %d.%d", index, i),
			g_region.new(-width, 0, -depth, width - 1, 0, depth - 1), index == 1, course:id())
		local palette = g_palette.new()
		palette:setSize(2)
		palette:setColor(0, 35, 83, 104)
		if pad.jump then
			palette:setColor(1, 187, 137, 250)
		else
			palette:setColor(1, 255, 214, 85)
		end
		model:setPalette(palette)
		model:setProperty("golf_decoration_hole", tostring(index))
		model:setProperty("collision", "false")
		local frame = model:keyFrame(0)
		frame:setLocalScale(g_vec3.new(0.25, 0.06, 0.25))
		frame:setLocalOrientation(g_quat.rotateY(pad.angle))
		frame:setLocalTranslation(g_vec3.new(pad.x, pad.y + surfaceOffset + 0.015, pad.z))
		local volume = model:volume()
		for z = -depth, depth - 1 do
			for x = -width, width - 1 do
				local stripe = x > -width and x < width - 1 and z >= -depth + 2 and z <= depth - 2
					and (z + math.abs(x)) % 6 < 2
				volume:setVoxel(x, 0, z, stripe and 1 or 0)
			end
		end
	end
end

local function makeRotors(index, hole, course, surfaceOffset)
	local palette = g_palette.new()
	palette:setSize(2)
	palette:setColor(0, 220, 92, 134)
	palette:setColor(1, 255, 209, 137)
	for i, rotor in ipairs(hole.rotors or {}) do
		local length, radius = rotor.length * 4, rotor.radius * 4
		local extent = math.ceil(length + radius)
		local thickness = rotor.shape and extent or math.ceil(radius)
		local model = g_scenegraph.new(string.format("Golf Rotor %d.%d", index, i),
			g_region.new(-extent, 0, -thickness, extent, 4, thickness), index == 1, course:id())
		model:setPalette(palette)
		model:setPivot(g_vec3.new(0), false)
		model:physicsBodyType(index == 1 and "static" or "none")
		local frame = model:keyFrame(0)
		frame:setLocalScale(g_vec3.new(0.25))
		frame:setLocalTranslation(g_vec3.new(rotor.x, rotor.y + surfaceOffset, rotor.z))
		local volume = model:volume()
		for x = -extent, extent do
			local cap = x - math.max(-length, math.min(length, x))
			for z = -thickness, thickness do
				local inside = cap * cap + z * z <= radius * radius
				if rotor.shape == "cross" then
					local crossCap = z - math.max(-length, math.min(length, z))
					inside = inside or crossCap * crossCap + x * x <= radius * radius
				elseif rotor.shape == "triangle" then
					inside = x >= -length / 2 and math.abs(z) <= (length - x) / math.sqrt(3)
				end
				if inside then
					for y = 0, 4 do
						volume:setVoxel(x, y, z, math.abs(x) % 12 < 4 and 1 or 0)
					end
				end
			end
		end
	end
end

local function makeWindmills(windmill, course, index, windmills, surfaceOffset)
	for i, mill in ipairs(windmills or {}) do
		local position = g_vec3.new(mill.x, mill.y + surfaceOffset, mill.z)
		local tower, roof, sails = windmill.build(course, position, 0.25)
		roof:setName(string.format("Golf Mill Cap %d.%d", index, i))
		sails:setName(string.format("Golf Mill Sail %d.%d", index, i))
		roof:keyFrame(0):setLocalOrientation(g_quat.rotateY(mill.angle))
		tower:setProperty("golf_terrain_hole", tostring(index))
		roof:setProperty("golf_decoration_hole", tostring(index))
		sails:setProperty("golf_decoration_hole", tostring(index))
		tower:physicsBodyType("none")
		tower:hide()
		roof:hide()
		sails:hide()
	end
end

local function makePickups(powers, index, hole, offset, surfaceOffset)
	local palette = g_palette.new()
	palette:setSize(2)
	palette:setColor(0, 55, 145, 245, 95)
	palette:setColor(1, 245, 251, 255)
	local mark = { "01110", "11011", "00011", "00110", "00100", "00000", "00100" }
	local edge = powers.pickupEdge
	for slot, pickup in ipairs(hole.pickups or {}) do
		local y = pickup.y + surfaceOffset
		local size = edge * 2
		local node = g_scenegraph.new(powers.pickupName(index, slot), g_region.new(0, 0, 0, size, size, size), false, 0)
		node:setPalette(palette)
		node:setProperty("collision", "false")
		node:setPivot(g_vec3.new(0.5), false)
		local frame = node:keyFrame(0)
		frame:setLocalScale(g_vec3.new(powers.pickupVoxelScale))
		frame:setLocalTranslation(offset + g_vec3.new(pickup.x, y + 0.8, pickup.z))
		local volume = node:volume()
		for z = 0, size do
			for yCell = 0, size do
				for x = 0, size do
					if x == 0 or x == size or yCell == 0 or yCell == size or z == 0 or z == size then
						volume:setVoxel(x, yCell, z, 0)
					end
				end
			end
		end
		for row, bits in ipairs(mark) do
			for col = 1, #bits do
				if bits:sub(col, col) == "1" then
					local u, v = col - 3, edge + 4 - row
					volume:setVoxel(edge - u, v, 0, 1)
					volume:setVoxel(edge + u, v, size, 1)
					volume:setVoxel(0, v, edge + u, 1)
					volume:setVoxel(size, v, edge - u, 1)
				end
			end
		end
	end
end

local function makeBumperPool(powers, palette)
	for i = 1, powers.maxBumpers do
		local node = g_scenegraph.new("Golf Placed Bumper " .. i, g_region.new(-1, 0, -1, 1, 1, 1), false, 0)
		node:setPalette(palette)
		node:setProperty("collision", "false")
		local volume = node:volume()
		for z = -1, 1 do
			for x = -1, 1 do
				volume:setVoxel(x, 0, z, 11)
				if x == 0 or z == 0 then
					volume:setVoxel(x, 1, z, 6)
				end
			end
		end
	end
end

local function makeHole(index, hole, courses, windmill, powers, cellWidth, cellDepth)
	local width, depth = courses.dimensions(hole)
	local turfOffset = courses.surfaceOffset
	local active = index == 1
	local suffix = active and "" or " " .. index
	local teeX, teeZ = hole.tee.x, hole.tee.z
	local cupX, cupZ = hole.cup.x, hole.cup.z
	local cupY = assert(courses.height(hole, cupX, cupZ)) + turfOffset
	local course = g_scenegraph.new("Hole" .. suffix, "Group", true, 0)
	course:setProperty("name", hole.name:gsub("(%a)([%a'-]*)", function(first, rest)
		return first .. rest:lower()
	end))
	course:setProperty("par", tostring(hole.par))
	local row = math.floor((index - 1) / 4)
	local column = (index - 1) % 4
	if row % 2 == 1 then
		column = 3 - column
	end
	local offset = g_vec3.new(column * cellWidth + (64 - width) / 2, 0, row * cellDepth + (48 - depth) / 2)
	course:keyFrame(0):setLocalTranslation(offset)
	local green = g_scenegraph.new("Green" .. suffix,
		g_region.new(0, -2, 0, width - 1, 13, depth - 1), active, course:id())
	green:setPalette(coursePalette(hole.theme))
	green:physicsBodyType(active and "static" or "none")
	local volume = green:volume()

	for z = 0, depth - 1 do
		for x = 0, width - 1 do
			local cup = x >= cupX - 2 and x < cupX + 2 and z >= cupZ - 2 and z < cupZ + 2
			local height = courses.height(hole, x, z)
			if hole.water and inside(x, z, hole.water) then
				volume:setVoxel(x, -2, z, 10)
			elseif cup then
				volume:setVoxel(x, math.floor(cupY - 5), z, 4)
			elseif height then
				local surface = height + turfOffset - 1
				for y = 2, surface - 1 do
					volume:setVoxel(x, y, z, 2)
				end
				local tile = (math.floor(x / 4) + math.floor(z / 4)) % 2
				if math.abs(x - teeX) <= 1 and math.abs(z - teeZ) <= 1 then
					tile = 6
				end
				if courses.resistance(hole, x, z) > 1 then
					tile = 3
				end
				volume:setVoxel(x, surface, z, obstacleTile(hole, x, z, tile))
				local edge = not hole.open_edges and (not courses.contains(hole, x - 1, z)
					or not courses.contains(hole, x + 1, z) or not courses.contains(hole, x, z - 1)
					or not courses.contains(hole, x, z + 1))
				local wall = false
				for _, rect in ipairs(hole.walls) do
					wall = wall or inside(x, z, rect)
				end
				if wall or edge then
					for y = surface + 1, surface + 3 do
						volume:setVoxel(x, y, z, 3)
					end
				end
			end
		end
	end

	local tee
	for i = 1, 4 do
		local x, z = teeX + (i - 1) % 2 * 1.2, teeZ + math.floor((i - 1) / 2) * 1.2
		local y = (courses.height(hole, x, z) or courses.height(hole, teeX, teeZ)) + turfOffset
		local position = g_vec3.new(x, y + ballRadius + 0.02, z)
		local name = i == 1 and "Tee" .. suffix or "Tee" .. suffix .. "." .. i
		marker(name, position, course)
		tee = tee or position
	end
	marker("Cup" .. suffix, g_vec3.new(cupX, cupY, cupZ), course)
	makeFlag(index, course, cupX, cupY, cupZ)
	makeRotors(index, hole, course, turfOffset)
	makeSpeeders(index, hole, course, turfOffset)
	makeWindmills(windmill, course, index, hole.windmills, turfOffset)
	makePickups(powers, index, hole, offset, turfOffset)
	return offset + tee
end

local function readAsset(path)
	local stream = assert(g_io.open(path, "r"))
	local source = stream:readString(false)
	stream:close()
	assert(#source > 0, "Empty asset: " .. path)
	return source
end

function main(_, _, _, rules, players, audio, catalog, hazards, windmillPath, checkpoints, powerups)
	assert(not g_scenegraph.getByName("Hole"), "Clover Green already exists")
	assert(not g_scenegraph.getByName("Scene Script"), "This scene already has a script")
	local source = readAsset(rules)
	local courseSource = readAsset(catalog)
	local courses = assert(load(courseSource, "@" .. catalog))()
	local powerSource = readAsset(powerups)
	local powers = assert(load(powerSource, "@" .. powerups))()
	local windmill = assert(load(readAsset(windmillPath), "@" .. windmillPath))("module")
	local root = g_scenegraph.get(0)
	root:setProperty("golf_course_count", tostring(#courses))
	root:setProperty("ambient_color", "#858D99")
	local sun = g_scenegraph.new("Course Sun", "Light", true, 0)
	sun:setProperty("light_type", "directional")
	sun:setProperty("light_intensity", "1.1")
	sun:keyFrame(0):setLocalOrientation(g_quat.rotateXY(-math.rad(55), math.rad(25)))

	local palette = coursePalette()
	local maxWidth, maxDepth = 0, 0
	for _, course in ipairs(courses) do
		local width, depth = courses.dimensions(course)
		maxWidth, maxDepth = math.max(maxWidth, width), math.max(maxDepth, depth)
	end
	local tee
	for index, course in ipairs(courses) do
		local position = makeHole(index, course, courses, windmill, powers, maxWidth + 12, maxDepth + 12)
		tee = tee or position
	end
	makeBumperPool(powers, palette)
	makeSparkles("Golf Cup Sparkles", 24, 8, 0.7, 1, 0.8, 0.28)
	makeSparkles("Golf Ace Sparkles", 80, 14, 1.15, 1, 0.65, 0.20)

	local ballNormals = g_normalpalette.new()
	ballNormals:load("built-in:slab6")
	for i, color in ipairs({ 5, 7, 8, 9 }) do
		local name = i == 1 and "Golf Ball" or "Golf Ball " .. i
		local start = tee + g_vec3.new((i - 1) % 2 * 1.2, 0, math.floor((i - 1) / 2) * 1.2)
		makeBall(name, palette, ballNormals, start, color, i <= players)
		makeSparkles("Golf bumper FX " .. i, 18, 12, 0.5, 0.25, 0.95, 0.85)
		makeSparkles("Golf pickup FX " .. i, 20, 9, 0.65, 0.3, 0.65, 1)
		makeSparkles("Golf teleport FX " .. i, 24, 10, 0.65, 0.7, 0.35, 1)
		makeSparkles("Golf sticky FX " .. i, 12, 5, 0.5, 1, 0.35, 0.65)
	end

	g_scenegraph.addData("Scene Script", "application/x-lua", source, "scene-script")
	g_scenegraph.addData("Golf Course Catalog", "application/x-lua", courseSource, "scene-module")
	g_scenegraph.addData("Golf Hazards", "application/x-lua", readAsset(hazards), "scene-module")
	g_scenegraph.addData("Golf Checkpoints", "application/x-lua", readAsset(checkpoints), "scene-module")
	g_scenegraph.addData("Golf Powerups", "application/x-lua", powerSource, "scene-module")
	for _, name in ipairs({ "shot", "cup", "ace", "bumper", "wall", "ball", "land", "pickup", "receive", "teleport" }) do
		local clip = readAsset(audio .. "/" .. name .. ".wav")
		g_scenegraph.addData("Golf sound " .. name, "audio/wav", clip)
	end
	g_scenegraph.updateTransforms()
end
