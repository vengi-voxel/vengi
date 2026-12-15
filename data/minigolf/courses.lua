local M = {
    {
        name = 'CLOVER GREEN',
        theme = 'ruins',
        speeders = { { x = 12, z = 24, w = 3, d = 4, angle = math.pi / 2, speed = 24 } },
        par = 3,
        tee = { x = 8, z = 8 },
        cup = { x = 54, z = 38 },
        walls = { { x = 29, z = 4, w = 2, d = 26 }, { x = 42, z = 28, w = 14, d = 2 } },
        rotors = { { x = 18, z = 24, length = 5, radius = 0.75, omega = 0.8 } },
        bumpers = { { x = 45, z = 15, radius = 1.5, impulse = 14 } },
        pickups = {
            { x = 12, z = 8, item = 'boost', respawn = 10 },
            { x = 16, z = 11, item = 'focus' },
            { x = 23, z = 13, item = 'wild' },
            { x = 23, z = 35, item = 'sticky', respawn = 12 },
            { x = 50, z = 20, item = 'teleport', respawn = 12 },
        },
    },
    {
        name = 'SLUICE HOP',
        theme = 'jungle',
        size = { x = 68, z = 48 },
        par = 4,
        tee = { x = 8, z = 23 },
        cup = { x = 57, z = 23 },
        open_edges = true,
        platforms = {
            { x = 3, z = 11, w = 22, d = 31 },
            { x = 37, z = 11, w = 28, d = 31 },
            { x = 24, z = 34, w = 14, d = 8 },
        },
        walls = { { x = 20, z = 41, w = 22, d = 1 }, { x = 63, z = 18, w = 1, d = 14 } },
        speeders = { { x = 21, z = 23, w = 5, d = 4, angle = math.pi / 2, speed = 25, jump = 10 } },
        pickups = { { x = 16, z = 27, item = 'scramble' }, { x = 31, z = 38, item = 'bumper' } },
    },
    {
        name = 'CLOCKWORK GATE',
        theme = 'arcade',
        size = { x = 58, z = 36 },
        par = 3,
        tee = { x = 7, z = 17 },
        cup = { x = 50, z = 17 },
        walls = { { x = 27, z = 1, w = 2, d = 11 }, { x = 27, z = 23, w = 2, d = 12 } },
        rotors = { { x = 28, z = 17, length = 4.5, radius = 0.6, omega = 1.1, shape = 'cross' } },
        sand = { { x = 35, z = 6, w = 12, d = 6 }, { x = 35, z = 24, w = 12, d = 6 } },
        pickups = {
            { x = 13, z = 16, item = 'focus' }, { x = 20, z = 23, item = 'scramble' }, { x = 16, z = 10, item = 'wild' },
        },
    },
    {
        name = 'THE BANK SHOT',
        theme = 'desert',
        speeders = { { x = 13, z = 38, w = 3, d = 4, angle = math.pi / 2, speed = 16, jump = 11 } },
        par = 4,
        tee = { x = 8, z = 38 },
        cup = { x = 54, z = 8 },
        walls = { { x = 19, z = 13, w = 2, d = 29 }, { x = 38, z = 4, w = 2, d = 29 }, { x = 48, z = 23, w = 7, d = 3 } },
        rotors = { { x = 29, z = 24, length = 5, radius = 0.75, omega = -1.1, shape = 'triangle' } },
        bumpers = { { x = 47, z = 37, radius = 1.5, impulse = 17 } },
        pickups = {
            { x = 12, z = 38, item = 'ice', respawn = 10 },
            { x = 29, z = 10, item = 'boost', respawn = 12 },
            { x = 52, z = 35, item = 'bumper', respawn = 12 },
        },
    },
    {
        name = 'WATER GARDEN',
        theme = 'jungle',
        windmills = { { x = 47, z = 8, radius = 17, strength = 5, angle = 0.15, sweep = 0.45, rate = 0.4, base_radius = 2 } },
        par = 4,
        tee = { x = 8, z = 24 },
        cup = { x = 54, z = 24 },
        walls = { { x = 14, z = 6, w = 3, d = 8 }, { x = 45, z = 34, w = 3, d = 8 } },
        water = { x = 26, z = 10, w = 9, d = 28 },
        bumpers = { { x = 45, z = 20, radius = 1.5, impulse = 15 } },
        pickups = {
            { x = 16, z = 24, item = 'sticky', respawn = 10 },
            { x = 40, z = 8, item = 'boost', respawn = 12 },
            { x = 51, z = 24, item = 'tailwind', respawn = 12 },
        },
    },
    {
        name = 'ARCHWAY RUN',
        theme = 'ruins',
        par = 4,
        width = 8,
        path = { { 8, 8 }, { 24, 8 }, { 24, 24 }, { 46, 24 }, { 54, 38 } },
        tee = { x = 8, z = 8 },
        cup = { x = 54, z = 38 },
        walls = {},
    },
    {
        name = 'DESERT HORSESHOE',
        theme = 'desert',
        par = 5,
        width = 10,
        path = { { 9, 10 }, { 9, 34 }, { 22, 39 }, { 43, 39 }, { 54, 30 }, { 54, 10 } },
        tee = { x = 9, z = 10 },
        cup = { x = 54, z = 10 },
        walls = {},
        sand = { { x = 25, z = 40, w = 15, d = 4 } },
    },
    {
        name = 'COPPER BILLIARDS',
        theme = 'desert',
        size = { x = 54, z = 38 },
        par = 3,
        tee = { x = 8, z = 10 },
        cup = { x = 43, z = 27 },
        walls = { { x = 24, z = 5, w = 3, d = 22 }, { x = 37, z = 26, w = 6, d = 2 } },
        bumpers = { { x = 18, z = 6, radius = 1.5, impulse = 11 } },
    },
    {
        name = 'SPLIT SHIELD',
        theme = 'ruins',
        size = { x = 70, z = 52 },
        par = 4,
        tee = { x = 8, z = 25 },
        cup = { x = 61, z = 25 },
        water = { x = 23, z = 13, w = 25, d = 24 },
        walls = { { x = 21, z = 14, w = 2, d = 22 }, { x = 48, z = 15, w = 2, d = 21 } },
        sand = { { x = 20, z = 39, w = 31, d = 10 } },
        speeders = { { x = 27, z = 8, w = 3, d = 5, angle = math.pi / 2, speed = 19 } },
    },
    {
        name = 'TIDE COLLAR',
        theme = 'jungle',
        size = { x = 52, z = 52 },
        par = 4,
        tee = { x = 10, z = 26 },
        cup = { x = 41, z = 26 },
        open_edges = true,
        platforms = { { x = 26, z = 26, radius = 23 } },
        gaps = { { x = 26, z = 26, radius = 11 } },
        walls = { { x = 18, z = 5, w = 15, d = 1 }, { x = 26, z = 41, w = 2, d = 5 } },
        pickups = { { x = 28, z = 8, item = 'teleport' } },
    },
    {
        name = 'SAND BRAKE',
        theme = 'desert',
        size = { x = 58, z = 31 },
        par = 3,
        tee = { x = 7, z = 14 },
        cup = { x = 49, z = 14 },
        open_edges = true,
        platforms = { { x = 3, z = 6, w = 52, d = 19 }, { x = 35, z = 3, w = 17, d = 25 } },
        walls = { { x = 27, z = 6, w = 2, d = 7 }, { x = 27, z = 17, w = 2, d = 8 } },
        sand = { { x = 43, z = 9, w = 8, d = 4 }, { x = 43, z = 17, w = 8, d = 5 } },
        speeders = { { x = 21, z = 14, w = 4, d = 3, angle = math.pi / 2, speed = 22 } },
    },
    {
        name = 'PRISM PINBALL',
        theme = 'arcade',
        size = { x = 54, z = 42 },
        par = 4,
        tee = { x = 7, z = 20 },
        cup = { x = 45, z = 20 },
        platforms = { { x = 4, z = 10, w = 46, d = 22 }, { x = 27, z = 21, radius = 19 } },
        walls = { { x = 29, z = 17, w = 2, d = 8 } },
        bumpers = {
            { x = 21, z = 13, radius = 1.8, impulse = 12 },
            { x = 22, z = 27, radius = 1.8, impulse = 12 },
            { x = 36, z = 11, radius = 1.8, impulse = 13 },
        },
        pickups = { { x = 30, z = 30, item = 'sticky' } },
    },
    {
        name = 'DROP SHOT',
        theme = 'ruins',
        size = { x = 58, z = 38 },
        par = 3,
        tee = { x = 9, z = 18 },
        cup = { x = 48, z = 18 },
        walls = { { x = 35, z = 7, w = 2, d = 8 }, { x = 35, z = 22, w = 2, d = 9 } },
        terraces = {
            { x = 1, z = 1, w = 17, d = 36, height = 8 },
            { x = 18, z = 1, w = 8, d = 36, height = 5 },
        },
        sand = { { x = 22, z = 26, w = 25, d = 8 } },
    },
    {
        name = 'CROSSWIND RUNWAY',
        theme = 'ruins',
        size = { x = 72, z = 38 },
        par = 4,
        tee = { x = 8, z = 18 },
        cup = { x = 63, z = 18 },
        open_edges = true,
        platforms = {
            { x = 3, z = 11, w = 66, d = 16 },
            { x = 24, z = 6, w = 22, d = 26 },
            { x = 57, z = 8, w = 12, d = 22 },
        },
        walls = { { x = 66, z = 12, w = 2, d = 13 } },
        windmills = { { x = 36, z = 8, angle = 0, radius = 19, strength = 7, sweep = 0.6 } },
        pickups = { { x = 47, z = 23, item = 'tailwind' } },
    },
    {
        name = 'POCKET FUNNEL',
        theme = 'desert',
        size = { x = 49, z = 43 },
        par = 3,
        tee = { x = 9, z = 21 },
        cup = { x = 40, z = 21 },
        platforms = {
            { x = 5, z = 5, w = 20, d = 33 },
            { x = 24, z = 10, w = 8, d = 23 },
            { x = 31, z = 15, w = 14, d = 13 },
        },
        walls = { { x = 33, z = 16, w = 7, d = 2 }, { x = 33, z = 25, w = 7, d = 2 } },
        sand = { { x = 40, z = 18, w = 3, d = 7 } },
    },
    {
        name = 'STEPPING STONES',
        theme = 'jungle',
        size = { x = 76, z = 56 },
        par = 5,
        tee = { x = 10, z = 28 },
        cup = { x = 66, z = 28 },
        open_edges = true,
        platforms = {
            { x = 13, z = 28, radius = 11 },
            { x = 36, z = 18, radius = 12 },
            { x = 63, z = 28, radius = 11 },
            { x = 18, z = 17, w = 12, d = 7 },
            { x = 43, z = 21, w = 14, d = 7 },
        },
        walls = { { x = 20, z = 17, w = 7, d = 1 }, { x = 45, z = 21, w = 10, d = 1 } },
        speeders = { { x = 20, z = 28, w = 4, d = 4, angle = math.atan(16, -5), speed = 22, jump = 9 } },
        pickups = { { x = 35, z = 23, item = 'boost' } },
    },
}
M.surfaceOffset = 2

local function inArea(rect, x, z)
    if rect.radius then
        return (x - rect.x) ^ 2 + (z - rect.z) ^ 2 <= rect.radius ^ 2
    end
    return x >= rect.x and x < rect.x + rect.w and z >= rect.z and z < rect.z + rect.d
end

function M.dimensions(course)
    if course.size then
        return course.size.x, course.size.z
    end
    return 64, 48
end

function M.contains(course, x, z)
    local width, depth = M.dimensions(course)
    if x < 1 or x >= width - 1 or z < 1 or z >= depth - 1 then
        return false
    end
    for _, gap in ipairs(course.gaps or {}) do
        if inArea(gap, x, z) then
            return false
        end
    end
    if course.platforms then
        for _, platform in ipairs(course.platforms) do
            if inArea(platform, x, z) then
                return true
            end
        end
        return false
    end
    if not course.path then
        return true
    end
    for i = 2, #course.path do
        local a, b = course.path[i - 1], course.path[i]
        local dx, dz = b[1] - a[1], b[2] - a[2]
        local t = math.max(0, math.min(1, ((x - a[1]) * dx + (z - a[2]) * dz) / (dx * dx + dz * dz)))
        if (x - a[1] - dx * t) ^ 2 + (z - a[2] - dz * t) ^ 2 <= (course.width / 2) ^ 2 then
            return true
        end
    end
    return false
end
-- All heights describe actual collision surfaces in simulation units.
function M.height(course, x, z)
    if not M.contains(course, x, z) then
        return nil
    end
    if course.samples and course.samples[x .. ':' .. z] then
        return course.samples[x .. ':' .. z]
    end
    local height = 3
    for _, area in ipairs(course.terraces or {}) do
        if inArea(area, x, z) then
            height = math.max(height, area.height)
        end
    end
    return height
end

function M.resistance(course, x, z)
    for _, patch in ipairs(course.sand or {}) do
        if inArea(patch, x, z) then
            return 3.5
        end
    end
    return 1
end

for _, course in ipairs(M) do
    for _, group in ipairs({
        course.pickups or {},
        course.speeders or {},
        course.bumpers or {},
        course.rotors or {},
        course.windmills or {},
    }) do
        for _, object in ipairs(group) do
            object.y = M.height(course, object.x, object.z) or 3
        end
    end
    for _, field in ipairs(course.windmills or {}) do
        field.radius = field.radius or 26
        field.strength = field.strength or 6
        field.sweep = field.sweep or 0.5
        field.rate = field.rate or 0.35
        field.base_radius = field.base_radius or 2
    end
end

return M
