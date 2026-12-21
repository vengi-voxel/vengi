local M = {
    {
        name = 'CLOVER GREEN',
        setting = 'station',
        hint = 'Follow the rails into the tunnel.',
        theme = 'ruins',
        par = 3,
        tee = { x = 14, z = 51 },
        cup = { x = 78, z = 15, tunnel = true },
        mole = { x = 44, z = 38 },
        outline = {
            {5,38},{17,15},{30,8},{51,14},{72,6},{87,8},{93,20},{84,44},
            {69,63},{54,68},{29,65},{12,59},{5,50},
        },
        walls = {
            {x=42,z=36,w=4,d=4},
            {x=74,z=12,w=2,d=6}, {x=80,z=12,w=2,d=6}, {x=76,z=12,w=4,d=1},
        },
        rotors = { { x = 53, z = 21, length = 6, radius = 0.75, omega = 0.82 } },
        bumpers = { { x = 65, z = 45, radius = 2, impulse = 14 } },
        speeders = { { x = 32, z = 54, w = 5, d = 6, angle = 1.45, speed = 19 } },
        pickups = {
            { x = 23, z = 33, item = 'boost', respawn = 10 },
            { x = 32, z = 21, item = 'focus' },
            { x = 63, z = 21, item = 'wild' },
            { x = 48, z = 56, item = 'sticky', respawn = 12 },
            { x = 75, z = 39, item = 'teleport', respawn = 12 },
        },
    },
    {
        name = 'SLUICE HOP',
        setting = 'freight',
        pond = {86, 62, 8, 4},
        wheel = {x=47, y=4, z=35, radius=10, omega=1.35},
        hint = 'Time the jump or take the pier.',
        theme = 'jungle',
        size = { x = 102, z = 72 },
        par = 2,
        tee = { x = 12, z = 35 },
        cup = { x = 85, z = 26 },
        open_edges = true,
        platforms = { {x=21,z=35,radius=17}, {x=74,z=35,radius=18}, {x=86,z=35,radius=14} },
        routes = { {15, {17,36}, {29,57}, {63,57}, {81,36}} },
        walls = { {x=29,z=62,w=36,d=2}, {x=93,z=27,w=2,d=17} },
        speeders = { { x = 32, z = 35, w = 8, d = 6, angle = math.pi / 2, speed = 15, jump = 10 } },
        pickups = { { x = 24, z = 41, item = 'scramble' }, { x = 47, z = 57, item = 'bumper' } },
    },
    {
        name = 'CLOCKWORK GATE',
        outline = {
            {1,23}, {3,18}, {7,15}, {16,15}, {27,1}, {61,1}, {71,15}, {80,15},
            {84,18}, {86,23}, {86,30}, {84,35}, {80,38}, {71,38}, {61,52},
            {27,52}, {16,38}, {7,38}, {3,35}, {1,30},
        },
        setting = 'clock',
        springs = { {x=29,z=6,length=9,angle=-0.35}, {x=29,z=47,length=9,angle=0.35} },
        theme = 'arcade',
        size = { x = 87, z = 54 },
        par = 3,
        tee = { x = 11, z = 26 },
        cup = { x = 75, z = 26 },
        walls = { {x=41,z=15,w=3,d=3}, {x=41,z=35,w=3,d=3} },
        rotors = { { x = 42, z = 26, length = 7, radius = 0.6, omega = 1.1, shape = 'cross' } },
        sand = { {x=48,z=5,w=9,d=8}, {x=48,z=42,w=9,d=8} },
        pickups = {
            { x = 20, z = 24, item = 'focus' }, { x = 30, z = 35, item = 'scramble' }, { x = 24, z = 15, item = 'wild' },
        },
    },
    {
        name = 'HARD HAT ALLEY',
        outline = {
            {2,15},{5,8},{12,5},{47,2},{55,8},{72,8},{78,2},{85,3},{91,10},
            {91,58},{87,65},{81,67},{47,69},{40,66},{37,60},{37,48},
            {22,58},{19,64},{12,67},{5,64},{2,57},
        },
        islands = {
            {{22,25},{37,23},{37,34},{22,44}},
            {{57,35},{71,26},{71,48},{57,49}},
        },
        setting = 'works',
        hint = 'Cut across or bank left.',
        arch = {x=32,z=12},
        springs = { {x=9,z=10,length=12,angle=-0.65}, {x=45,z=60,length=15,angle=-0.48} },
        theme = 'desert',
        speeders = { {x=20,z=53,w=5,d=6,angle=2.15,speed=23} },
        par = 3,
        tee = { x = 12, z = 57 },
        cup = { x = 81, z = 12 },
        walls = {},
        rotors = { { x = 45, z = 36, length = 6, radius = 0.75, omega = -1.1, shape = 'triangle' } },
        bumpers = { { x = 74, z = 54, radius = 2, impulse = 17 } },
        pickups = { {x=18,z=15,item='ice'}, {x=48,z=15,item='boost'}, {x=81,z=44,item='bumper'} },
    },
    {
        name = 'WATER GARDEN',
        outline = {
            {1,31},{4,24},{10,17},{18,13},{21,8},{75,8},{78,13},{86,16},{92,22},
            {95,30},{95,42},{92,50},{86,56},{78,59},{75,65},{21,65},{18,59},
            {10,55},{4,48},{1,41},
        },
        speeders = { {x=33,z=36,w=6,d=6,angle=math.pi/2,speed=16,jump=9.5} },
        sand = { {x=44,z=57,w=11,d=6} },
        setting = 'garden',
        hint = 'Jump the lilies and bank off the hedge.',
        theme = 'jungle',
        windmills = { { x = 71, z = 12, radius = 26, strength = 5, angle = 0.15, sweep = 0.45, rate = 0.4, base_radius = 2 } },
        par = 2,
        tee = { x = 12, z = 36 },
        cup = { x = 80, z = 22 },
        walls = { {x=26,z=11,w=5,d=11}, {x=68,z=51,w=5,d=12}, {x=88,z=30,w=3,d=14} },
        water = { x = 39, z = 15, w = 14, d = 42 },
        bumpers = { { x = 68, z = 30, radius = 2, impulse = 15 } },
        pickups = {
            { x = 24, z = 36, item = 'sticky', respawn = 10 },
            { x = 60, z = 12, item = 'boost', respawn = 12 },
            { x = 77, z = 36, item = 'tailwind', respawn = 12 },
        },
    },
    {
        name = 'ARCHWAY RUN',
        arch = { x = 53, z = 36 },
        setting = 'fort',
        pickups = { {x=14,z=39,item='boost'}, {x=48,z=36,item='focus'} },
        pond = {53, 57, 14, 5},
        theme = 'ruins',
        par = 3,
        outline = { {5,9},{10,5},{39,5},{44,10},{44,15},{59,29},{72,29},{77,32},{89,54},{89,61},{84,65},{77,65},{73,61},{65,44},{43,44},{37,59},{7,59} },
        islands = { { {17,20},{17,49},{30,49},{33,43},{29,40},{29,20} } },
        springs = { {x=39,z=10,length=9,angle=0.82} },
        tee = { x = 12, z = 12 },
        cup = { x = 81, z = 57 },
        walls = {},
    },
    {
        name = 'DESERT HORSESHOE',
        setting = 'dunes',
        pickups = { {x=26,z=12,item='focus'}, {x=62,z=59,item='boost'} },
        theme = 'desert',
        par = 3,
        outline = { {5,12},{10,7},{32,4},{69,4},{87,8},{90,14},{90,49},{68,68},{31,68},{5,57} },
        islands = { { {23,17},{23,45},{35,50},{61,50},{72,41},{72,18},{67,15},{34,15} } },
        rotors = { {x=48,z=9,length=5,radius=0.5,omega=1.65} },
        speeders = { {x=27,z=56,w=6,d=6,angle=1.42,speed=26} },
        tee = { x = 14, z = 15 },
        cup = { x = 81, z = 15 },
        walls = {},
        sand = { { x = 38, z = 60, w = 23, d = 6 } },
    },
    {
        name = 'COPPER BILLIARDS',
        outline = {
            {1,27},{2,20},{4,14},{8,9},{13,5},{19,2},{26,1},{32,2},{38,4},
            {43,7},{49,6},{56,5},{62,6},{68,8},{73,12},{77,17},{79,23},{80,29},
            {79,35},{77,41},{73,46},{68,50},{62,52},{56,53},{50,52},{41,49},
            {33,52},{26,53},{19,52},{13,49},{8,45},{4,40},{2,34},
        },
        eight = { x=39, z=26 },
        setting = 'pool',
        pickups = { {x=26,z=27,item='boost'}, {x=45,z=17,item='bumper'} },
        springs = { {x=18,z=39,length=17,angle=0.66}, {x=57,z=14,length=18,angle=0.43} },
        theme = 'felt',
        size = { x = 81, z = 57 },
        par = 2,
        tee = { x = 12, z = 15 },
        cup = { x = 65, z = 41 },
        walls = { {x=36,z=23,w=6,d=6} },
        bumpers = { {x=26,z=14,radius=2,impulse=11}, {x=42,z=36,radius=2,impulse=14}, {x=54,z=24,radius=2,impulse=11} },
    },
    {
        name = 'SPLIT SHIELD',
        outline = {
            {2,38},{3,32},{6,27},{11,23},{17,20},{20,17},{20,9},{24,5},
            {84,5},{88,9},{88,17},{91,20},{97,23},{101,28},{104,34},
            {104,42},{101,48},{97,53},{91,56},{88,59},{88,70},{84,74},
            {24,74},{20,70},{20,59},{17,56},{11,53},{6,49},{3,44},
        },
        islands = { {{35,20},{73,20},{73,56},{35,56}} },
        springs = { {x=24,z=14,length=12,angle=-0.65}, {x=84,z=70,length=7,angle=-0.6} },
        setting = 'regatta',
        hint = 'Time the gate or skirt the sand.',
        rotors = { {x=56,z=12,length=6,radius=0.65,omega=1.05} },
        pickups = { {x=32,z=14,item='tailwind'}, {x=71,z=66,item='focus'} },
        theme = 'ruins',
        size = { x = 105, z = 78 },
        par = 3,
        tee = { x = 12, z = 38 },
        cup = { x = 92, z = 38 },
        walls = { { x = 32, z = 21, w = 3, d = 33 }, { x = 72, z = 23, w = 3, d = 32 } },
        sand = { {x=36,z=59,w=29,d=7} },
        speeders = { { x = 41, z = 12, w = 5, d = 8, angle = math.pi / 2, speed = 19 } },
    },
    {
        name = 'TIDE COLLAR',
        speeders = { {x=26,z=57,w=6,d=6,angle=1.22,speed=22} },
        bumpers = { {x=35,z=14,radius=1.9,impulse=10}, {x=54,z=20,radius=1.9,impulse=12} },
        setting = 'reef',
        pond = {39, 39, 11, 9},
        theme = 'jungle',
        size = { x = 78, z = 78 },
        par = 3,
        tee = { x = 15, z = 39 },
        cup = { x = 62, z = 39 },
        open_edges = true,
        platforms = { { x = 39, z = 39, radius = 35 } },
        gaps = { { x = 39, z = 39, radius = 17 } },
        walls = { { x = 27, z = 8, w = 23, d = 2 }, { x = 39, z = 62, w = 3, d = 8 } },
        pickups = { { x = 42, z = 12, item = 'teleport' } },
    },
    {
        name = 'BIG TOP LOOP',
        setting = 'circus',
        pickups = { {x=21,z=21,item='boost'}, {x=54,z=35,item='focus'} },
        hint = 'Hit hard or take the side lane.',
        loop = {x=33,z=21,radius=5,span=10},
        springs = { {x=20,z=14,length=9,angle=0.4} },
        theme = 'desert',
        size = { x = 87, z = 47 },
        par = 2,
        tee = { x = 11, z = 21 },
        cup = { x = 74, z = 21 },
        open_edges = true,
        platforms = { {x=20,z=23,radius=20}, {x=68,z=23,radius=20} },
        routes = { {9, {23,21}, {68,21}}, {12, {23,30}, {41,39}, {66,32}} },
        walls = { {x=30,z=41,w=24,d=2} },
        sand = { {x=63,z=12,w=14,d=8}, {x=63,z=24,w=14,d=8}, {x=35,z=33,w=14,d=8} },
    },
    {
        name = 'PRISM PINBALL',
        setting = 'neon',
        hint = 'Aim at the gold kickout.',
        scoop = {x=32,z=30},
        rotors = {
            {x=56,z=27,length=5,radius=0.7,omega=2.8,swing=0.74},
            {x=56,z=38,length=5,radius=0.7,omega=-2.8,swing=0.74},
        },
        springs = { {x=18,z=23,length=11,angle=-0.68}, {x=18,z=39,length=11,angle=0.68}, {x=50,z=48,length=9,angle=-0.71} },
        theme = 'arcade',
        size = { x = 81, z = 63 },
        par = 2,
        tee = { x = 11, z = 30 },
        cup = { x = 68, z = 40 },
        outline = {
            {6,20},{11,15},{18,15},{23,10},{31,5},{41,3},{51,5},{59,10},
            {64,15},{70,15},{75,20},{75,43},{70,48},{65,48},{59,54},
            {51,59},{41,61},{31,59},{23,54},{17,48},{11,48},{6,43},
        },
        walls = { { x = 44, z = 26, w = 3, d = 12 } },
        bumpers = {
            { x = 32, z = 20, radius = 2.3, impulse = 12 },
            { x = 33, z = 41, radius = 2.3, impulse = 12 },
            { x = 54, z = 17, radius = 2.3, impulse = 13 },
        },
        pickups = { { x = 45, z = 45, item = 'sticky' } },
    },
    {
        name = 'DROP SHOT',
        setting = 'alpine',
        hint = 'Pick a ski run around the ridge.',
        theme = 'ice',
        size = { x = 87, z = 57 },
        par = 3,
        tee = { x = 14, z = 27 },
        cup = { x = 74, z = 33 },
        outline = {
            {5,12},{11,6},{27,6},{50,6},{76,6},{82,12},
            {82,45},{76,51},{50,51},{27,51},{11,51},{5,45},
        },
        ramp = { x = 27, run = 23, drop = 5, z = 7, depth = 43 },
        walls = { {x=21,z=21,w=6,d=15}, {x=53,z=23,w=5,d=14} },
        pickups = { {x=18,z=15,item='focus'}, {x=60,z=41,item='boost'} },
        springs = { {x=60,z=12,length=11,angle=0.55} },
        sand = { { x = 33, z = 39, w = 38, d = 12 } },
    },
    {
        name = 'CROSSWIND RUNWAY',
        runway = { x = 20, z = 27, length = 66 },
        setting = 'airfield',
        hint = 'Slalom or outer taxiway.',
        theme = 'ruins',
        size = { x = 108, z = 57 },
        par = 3,
        tee = { x = 12, z = 27 },
        cup = { x = 95, z = 27 },
        open_edges = true,
        platforms = {
            { x = 5, z = 17, w = 99, d = 24 },
            { x = 36, z = 9, w = 33, d = 39 },
            { x = 86, z = 12, w = 18, d = 33 },
        },
        walls = { {x=99,z=18,w=3,d=20}, {x=33,z=17,w=5,d=14}, {x=63,z=24,w=5,d=17} },
        banks = { {47, 36, 56, 29}, {75, 18, 84, 24} },
        routes = { {11, {26,30}, {41,50}, {74,50}, {90,36}} },
        speeders = { {x=45,z=50,w=5,d=6,angle=math.pi/2,speed=20} },
        windmills = { { x = 54, z = 12, angle = 0, radius = 29, strength = 7, sweep = 0.6 } },
        pickups = { { x = 75, z = 33, item = 'tailwind' } },
    },
    {
        name = 'POCKET FUNNEL',
        setting = 'volcano',
        pickups = { {x=23,z=27,item='focus'}, {x=44,z=48,item='bumper'} },
        hint = 'Let the crater pull you in.',
        springs = { {x=20,z=15,length=15,angle=0.63}, {x=20,z=48,length=15,angle=-0.63} },
        theme = 'desert',
        size = { x = 74, z = 65 },
        par = 3,
        tee = { x = 14, z = 32 },
        cup = { x = 55, z = 36, funnel = 9 },
        outline = {
            {5,15},{7,10},{12,7},{19,7},{31,9},{47,9},{53,14},{60,15},
            {66,18},{70,24},{72,32},{70,40},{66,46},{60,49},{53,50},
            {47,54},{31,55},{19,58},{12,58},{7,54},{5,49},
        },
        islands = {
            {{30,21},{41,21},{38,25},{30,25}},
            {{30,39},{38,39},{41,43},{30,43}},
        },
        walls = { {x=32,z=28,w=2,d=2}, {x=32,z=35,w=2,d=3} },
        bumpers = { {x=32,z=32,radius=2.6,impulse=12} },
    },
    {
        name = 'STEPPING STONES',
        routes = { {11, {20,42}, {41,51}, {74,51}, {95,42}} },
        bumpers = { {x=42,z=53,radius=1.6,impulse=15}, {x=72,z=50,radius=1.6,impulse=15} },
        setting = 'pirates',
        pond = {57, 69, 20, 6},
        theme = 'jungle',
        size = { x = 114, z = 84 },
        par = 3,
        tee = { x = 15, z = 42 },
        cup = { x = 99, z = 42 },
        open_edges = true,
        platforms = {
            { x = 20, z = 42, radius = 17 },
            { x = 54, z = 27, radius = 18 },
            { x = 95, z = 42, radius = 17 },
            { x = 27, z = 26, w = 18, d = 11 },
            { x = 65, z = 32, w = 21, d = 11 },
        },
        walls = { { x = 30, z = 26, w = 11, d = 2 }, { x = 68, z = 32, w = 15, d = 2 } },
        speeders = { { x = 30, z = 42, w = 6, d = 6, angle = math.atan(16, -5), speed = 11, jump = 7 } },
        pickups = { { x = 53, z = 35, item = 'boost' } },
    },
    {
        name = 'PIT LANE PANIC',
        setting = 'kart',
        hint = 'Watch for reversing karts.',
        theme = 'circuit',
        size = { x = 105, z = 72 },
        par = 2,
        tee = { x = 12, z = 36 },
        cup = { x = 93, z = 36 },
        outline = {
            {5,27},{17,9},{86,9},{101,24},{101,48},{89,62},{20,62},{5,47},
        },
        walls = {
            {x=38,z=20,w=9,d=11}, {x=38,z=44,w=9,d=11},
            {x=65,z=18,w=8,d=11}, {x=65,z=39,w=8,d=12},
        },
        karts = {
            { x=29, z=36, travel=20, rate=0.82, phase=0.2, color="red" },
            { x=56, z=36, travel=20, rate=1.02, phase=2.1, color="lemon" },
            { x=81, z=36, travel=20, rate=0.72, phase=4.4, color="sky" },
        },
        pickups = { {x=21,z=20,item="focus"}, {x=50,z=56,item="boost"}, {x=60,z=32,item="bumper"} },
    },
}

M.surfaceOffset = 2

local function inArea(rect, x, z)
    if rect.radius then
        return (x - rect.x) ^ 2 + (z - rect.z) ^ 2 <= rect.radius ^ 2
    end
    return x >= rect.x and x < rect.x + rect.w and z >= rect.z and z < rect.z + rect.d
end

function M.loopPoint(loop, angle)
    return loop.x + loop.span*angle/(2*math.pi) + loop.radius*math.sin(angle),
        loop.radius*(1-math.cos(angle)), loop.z + angle/math.pi
end

function M.dimensions(course)
    if course.size then
        return course.size.x, course.size.z
    end
    return 96, 72
end

local function inPolygon(points, x, z)
    local inside = false
    local a = points[#points]
    local px, pz = x + 0.5, z + 0.5
    for _, b in ipairs(points) do
        if (a[2] > pz) ~= (b[2] > pz) and px < a[1] + (b[1]-a[1])*(pz-a[2])/(b[2]-a[2]) then
            inside = not inside
        end
        a = b
    end
    return inside
end

function M.contains(course, x, z)
    local width, depth = M.dimensions(course)
    if x < 1 or x >= width - 1 or z < 1 or z >= depth - 1 then
        return false
    end
    if course.outline then
        if not inPolygon(course.outline, x, z) then return false end
        for _, island in ipairs(course.islands or {}) do
            if inPolygon(island, x, z) then return false end
        end
        return true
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
    end
    -- A route starts with its full width, followed by the centre line points.
    for _, route in ipairs(course.routes or {}) do
        for i = 3, #route do
            local a, b = route[i - 1], route[i]
            local dx, dz = b[1] - a[1], b[2] - a[2]
            local t = math.max(0, math.min(1, ((x-a[1])*dx + (z-a[2])*dz) / (dx*dx + dz*dz)))
            if (x-a[1]-dx*t)^2 + (z-a[2]-dz*t)^2 <= (route[1]/2)^2 then
                return true
            end
        end
    end
    return not course.routes and not course.platforms
end
function M.rampRise(ramp, x)
    return ramp.drop * math.max(0, math.min(1, (ramp.x + ramp.run - x) / ramp.run))
end

-- All heights describe actual collision surfaces in simulation units.
function M.height(course, x, z)
    if not M.contains(course, x, z) then
        return nil
    end
    if course.samples and course.samples[x .. ':' .. z] then
        return course.samples[x .. ':' .. z]
    end
    if course.ramp then
        return 3 + M.rampRise(course.ramp, x)
    end
    if course.cup.funnel then
        local r = math.sqrt((x-course.cup.x+0.5)^2 + (z-course.cup.z+0.5)^2)
        return math.min(3, 1 + math.floor(2*r/course.cup.funnel))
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
        course.springs or {},
        course.rotors or {},
        course.windmills or {},
        course.karts or {},
    }) do
        for _, object in ipairs(group) do
            object.y = M.height(course, object.x, object.z) or 3
        end
    end
    for _, kart in ipairs(course.karts or {}) do
        kart.radius, kart.length, kart.angle, kart.impulse = 1.5, 2.8, math.pi/2, 4
    end
    course.cushions = {}
    for _, bumper in ipairs(course.bumpers or {}) do
        table.insert(course.cushions, bumper)
    end
    for _, rail in ipairs(course.springs or {}) do
        rail.radius, rail.impulse = 0.56, 13
        table.insert(course.cushions, rail)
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
