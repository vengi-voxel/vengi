local M = {}
local version = "clover-7"
local oldPickupCounts = {5,2,3,3,3,0,0,0,0,1,0,1,0,1,0,1}

function M.encode(state)
	local parts = { version }
	local function write(...)
		for i = 1, select("#", ...) do
			parts[#parts + 1] = select(i, ...)
		end
	end
	local function vec(v)
		write(v.x, v.y, v.z)
	end
	write(state.networked and 1 or 0, state.scorecard and 1 or 0, state.hole, state.selected,
		state.turnTaken and 1 or 0, state.simultaneous and 1 or 0, state.collideBalls and 1 or 0,
		state.playTime, #state.round, #state.players)
	write(table.unpack(state.round))
	for _, player in ipairs(state.players) do
		write(player.strokes, player.finished and 1 or 0, player.holed and 1 or 0, player.club,
			player.penaltyUntil, player.boostUntil, player.sticky and 1 or 0, player.nextPower, player.aimEffect or 0,
			player.wildAim and 1 or 0)
		vec(player.position)
		vec(player.velocity)
		vec(player.orientation)
		write(player.orientation.w)
		vec(player.angularVelocity)
		vec(player.checkpoint)
		write(#player.items)
		write(table.unpack(player.items))
		write(table.unpack(player.scores))
	end
	local field = state.field
	write(field.iceUntil, field.windUntil, field.windX, field.windZ)
	write(table.unpack(field.pickups))
	write(#field.bumpers)
	for _, bumper in ipairs(field.bumpers) do
		vec(bumper)
	end
	return table.concat(parts, " ")
end

function M.decode(payload, holes, clubCount, strokeLimit, powers)
	local nextToken = payload:gmatch("%S+")
	local savedVersion = nextToken()
	if savedVersion ~= version and savedVersion ~= "clover-5" and savedVersion ~= "clover-6" then
		return nil
	end
	local valid = true
	local function number(minimum, maximum, integer)
		local token = nextToken()
		local value = tonumber(token)
		if not value or value ~= value or value < minimum or value > maximum or (integer and value % 1 ~= 0) then
			valid = false
			return minimum
		end
		return value
	end
	local function flag()
		return number(0, 1, true) == 1
	end
	local function vec(limit)
		return { x = number(-limit, limit), y = number(-limit, limit), z = number(-limit, limit) }
	end
	local function time()
		return number(0, 1000000000)
	end
	local function orientation()
		local q = vec(1.00001)
		q.w = number(-1.00001, 1.00001)
		local lengthSquared = q.x ^ 2 + q.y ^ 2 + q.z ^ 2 + q.w ^ 2
		valid = valid and math.abs(lengthSquared - 1) <= 0.0001
		return q
	end
	local function spin()
		local speed = vec(30.000003)
		valid = valid and speed.x ^ 2 + speed.y ^ 2 + speed.z ^ 2 <= 30.000003 ^ 2
		return speed
	end
	local state = {
		networked = flag(), scorecard = flag(), hole = number(1, #holes, true),
		selected = number(1, 4, true), turnTaken = flag(), simultaneous = flag(), collideBalls = flag(),
		playTime = time(), round = {}, players = {},
	}
	local count, playerCount = number(1, math.min(9, #holes), true), number(1, 4, true)
	if not valid or state.hole > count or state.selected > playerCount then
		return nil
	end
	local seen = {}
	for i = 1, count do
		local hole = number(1, #holes, true)
		if seen[hole] then
			return nil
		end
		seen[hole], state.round[i] = true, hole
	end
	local scored = state.scorecard and state.hole or state.hole - 1
	for i = 1, playerCount do
		local player = {
			strokes = number(0, strokeLimit, true), finished = flag(), holed = flag(),
			club = number(1, clubCount, true), penaltyUntil = time(), boostUntil = time(),
			sticky = flag(), nextPower = time(), aimEffect = number(0, powers.aim.split, true), wildAim = flag(),
			position = vec(1048575), velocity = vec(128),
			orientation = orientation(), angularVelocity = spin(), checkpoint = vec(1048575), items = {}, scores = {},
		}
		if (state.scorecard or player.holed) and not player.finished then
			return nil
		end
		for j = 1, number(0, powers.capacity, true) do
			player.items[j] = number(1, #powers.items, true)
		end
		for j = 1, scored do
			player.scores[j] = number(0, strokeLimit, true)
		end
		state.players[i] = player
	end
	local field = { iceUntil = time(), windUntil = time(), windX = number(-128, 128),
		windZ = number(-128, 128), pickups = {}, bumpers = {} }
	local index = state.round[state.hole]
	local pickupCount = #holes[index].powers.pickups
	if savedVersion ~= version then
		pickupCount = oldPickupCounts[index]
		if not pickupCount then return nil end
	end
	for i = 1, pickupCount do
		field.pickups[i] = time()
	end
	for i = 1, number(0, powers.maxBumpers, true) do
		field.bumpers[i] = vec(1048575)
	end
	state.field = field
	state.restartHole = savedVersion ~= version and not state.scorecard
	if valid and nextToken() == nil then
		return state
	end
end

return M
