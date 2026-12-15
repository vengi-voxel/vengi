local M = {}

local stone, mortar, plaster, oak, iron, tile, tileLight, linen, linenShade = 0, 1, 2, 3, 4, 5, 6, 7, 8

local function palette()
	local colors = {
		{ 160, 151, 129 },
		{ 101, 96, 83 },
		{ 237, 211, 157 },
		{ 104, 60, 33 },
		{ 49, 45, 37 },
		{ 132, 51, 35 },
		{ 182, 77, 48 },
		{ 247, 234, 194 },
		{ 207, 183, 142 },
	}
	local result = g_palette.new()
	result:setSize(#colors)
	for i, rgb in ipairs(colors) do
		result:setColor(i - 1, table.unpack(rgb))
	end
	return result
end

local function box(volume, x0, y0, z0, x1, y1, z1, color)
	for z = z0, z1 do
		for y = y0, y1 do
			for x = x0, x1 do
				volume:setVoxel(x, y, z, color)
			end
		end
	end
end

local function makeTower(volume)
	for y = 0, 23 do
		local half = y < 5 and 8 or 7
		for z = -half, half do
			for x = -half, half do
				if math.abs(x) + math.abs(z) <= half + 4 then
					local color = plaster
					if y < 5 then
						color = (y == 0 or y == 4 or (x + z + 2 * math.floor(y / 2)) % 5 == 0) and mortar or stone
					elseif y == 5 or y == 13 or y >= 22
						or (math.abs(x) >= 4 and math.abs(z) >= 4 and math.abs(x) + math.abs(z) == 11) then
						color = oak
					end
					volume:setVoxel(x, y, z, color)
				end
			end
		end
	end
	box(volume, -2, 4, 8, 2, 10, 8, oak)
	box(volume, -1, 4, 9, 1, 9, 9, iron)
	volume:setVoxel(1, 6, 9, stone)
	box(volume, -2, 15, 8, 2, 19, 8, oak)
	box(volume, -1, 16, 9, 1, 18, 9, iron)
	box(volume, 8, 15, -2, 8, 19, 2, oak)
	box(volume, 9, 16, -1, 9, 18, 1, iron)
end

local function makeRoof(volume)
	for y = 0, 10 do
		local half = 9 - math.floor(y * 0.8)
		for z = -half, half do
			for x = -half, half do
				if math.abs(x) + math.abs(z) <= half + math.floor(half / 2) then
					local color = y == 0 and oak or ((x + z + y) % 4 == 0 and tileLight or tile)
					volume:setVoxel(x, y, z, color)
				end
			end
		end
	end
	box(volume, -1, 11, -1, 1, 11, 1, oak)
end

local function makeSails(volume)
	for turn = 0, 3 do
		for y = 2, 17 do
			local width = y < 6 and 0 or math.min(5, y - 5)
			for x = -1, width do
				local u, v = x, y
				for _ = 1, turn do
					u, v = -v, u
				end
				local border = x == -1 or x == width or y == 17
				local color = border and oak or (y % 4 == 0 and linenShade or linen)
				volume:setVoxel(u, v, 0, color)
				if x == -1 then
					volume:setVoxel(u, v, -1, oak)
				end
			end
		end
	end
	box(volume, -2, -2, -3, 2, 2, 1, oak)
	box(volume, -1, -1, 2, 1, 1, 2, iron)
end

function M.build(parent, position, voxelSize)
	local stand = g_scenegraph.new("Windmill", "Group", true, parent:id())
	stand:keyFrame(0):setLocalTranslation(position)
	stand:keyFrame(0):setLocalScale(g_vec3.new(voxelSize))
	local colors = palette()
	local tower = g_scenegraph.new("Tower", g_region.new(-8, 0, -8, 9, 23, 9), true, stand:id())
	tower:setPalette(colors)
	tower:setPivot(g_vec3.new(0), false)
	makeTower(tower:volume())
	tower:physicsColliderBounds(-8, 0, -8, 9, 24, 9)
	tower:physicsBodyType("static")

	local roof = g_scenegraph.new("Roof", g_region.new(-9, 0, -9, 9, 11, 9), true, stand:id())
	roof:setPalette(colors)
	roof:setPivot(g_vec3.new(0), false)
	roof:setProperty("collision", "false")
	roof:keyFrame(0):setLocalTranslation(g_vec3.new(0, 24, 0))
	makeRoof(roof:volume())

	local sails = g_scenegraph.new("Sails", g_region.new(-17, -17, -3, 17, 17, 2), true, roof:id())
	sails:setPalette(colors)
	sails:setPivot(g_vec3.new(0), false)
	sails:setProperty("collision", "false")
	sails:keyFrame(0):setLocalTranslation(g_vec3.new(0, 5, 10))
	makeSails(sails:volume())
	return tower, roof, sails
end

if ... == "module" then
	return M
end

function description()
	return "Build a voxel windmill with a separate roof and rotor"
end

function arguments()
	return {
		{ name = "voxelSize", desc = "World units per voxel", type = "float", default = "1", min = "0.1", max = "4" },
	}
end

function main(_, region, _, voxelSize)
	local mins = region:mins()
	M.build(g_scenegraph.get(0), g_vec3.new(mins.x, mins.y, mins.z), voxelSize)
end
