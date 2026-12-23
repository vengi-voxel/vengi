local aggro = {}

local function decay(self, mode, rate, minimum, id)
    local entry = self
    if id then entry = assert(self.byId[id], "unknown enemy") end
    assert(mode == "none" or mode == "value" or mode == "ratio", "invalid decay mode")
    assert(mode == "none" or rate >= 0 and (mode ~= "ratio" or rate <= 1), "invalid decay rate")
    entry.mode, entry.rate, entry.minimum = mode, rate, minimum or 0
end

local function add(self, id, amount)
    local entry = self.byId[id]
    if not entry then
        entry = {id = id, value = 0, mode = self.mode, rate = self.rate, minimum = self.minimum}
        self.byId[id] = entry
    end
    entry.value = math.max(0, entry.value + amount)
    if entry.value == 0 then self.byId[id] = nil end
    return entry.value
end

local function update(self, dt)
    for id, entry in pairs(self.byId) do
        if entry.mode == "value" then
            entry.value = entry.value - dt * entry.rate
        elseif entry.mode == "ratio" then
            entry.value = entry.value * (1 - entry.rate) ^ dt
        end
        if entry.value <= 0 or entry.value < entry.minimum then self.byId[id] = nil end
    end
end

local function higher(a, b)
    return a.value > b.value or (a.value == b.value and a.id < b.id)
end

local function highest(self)
    local best
    for _, entry in pairs(self.byId) do
        if not best or higher(entry, best) then best = entry end
    end
    if best then return best.id, best.value end
end

local function entries(self)
    local list = {}
    for _, entry in pairs(self.byId) do list[#list + 1] = entry end
    table.sort(list, higher)
    return list
end

local function clear(self, id)
    if id then self.byId[id] = nil else self.byId = {} end
end

function aggro.new()
    return {byId = {}, mode = "none", minimum = 0, decay = decay, add = add, update = update,
            highest = highest, entries = entries, clear = clear}
end

return aggro
