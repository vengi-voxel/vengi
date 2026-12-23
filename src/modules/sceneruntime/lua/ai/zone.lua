local zone = {}

local function add(self, agent)
    if agent.zone then return false end
    self.joined = self.joined + 1
    agent.zone, agent.joined = self, self.joined
    self.byId[agent.id] = agent
    self.agents[#self.agents + 1] = agent
    return true
end

local function get(self, id) return self.byId[id] end

local function join(self, id, agent)
    assert(agent.zone == self, "agent outside zone")
    if self:contains(id, agent) then return false end
    local group = self.groups[id] or {}
    group[#group + 1] = agent
    self.groups[id] = group
    return true
end

local function leave(self, id, agent)
    local group = self.groups[id]
    if not group then return false end
    for i, member in ipairs(group) do
        if member == agent then
            table.remove(group, i)
            if #group == 0 then self.groups[id] = nil end
            return true
        end
    end
    return false
end

local function leaveAll(self, agent)
    for id in pairs(self.groups) do leave(self, id, agent) end
end

local function contains(self, id, agent)
    if not id then
        for key in pairs(self.groups) do
            if contains(self, key, agent) then return true end
        end
    elseif self.groups[id] then
        for _, member in ipairs(self.groups[id]) do
            if member == agent then return true end
        end
    end
    return false
end

local function leader(self, id)
    local group = self.groups[id]
    return group and group[1]
end

local function position(agent)
    local board = agent.board
    return board.actor and board.actor:worldPosition() or board.position
end

local function center(self, id)
    local sum, count = g_vec3.new(0, 0, 0), 0
    for _, member in ipairs(self.groups[id] or {}) do
        local pos = position(member)
        if pos then sum, count = sum + pos, count + 1 end
    end
    if count > 0 then return sum * (1 / count) end
end

local function remove(self, agent)
    if agent.zone ~= self then return false end
    leaveAll(self, agent)
    self.byId[agent.id], agent.zone = nil, nil
    for i, member in ipairs(self.agents) do
        if member == agent then
            table.remove(self.agents, i)
            break
        end
    end
    for _, member in ipairs(self.agents) do
        member.aggro:clear(agent.id)
        for i = #member.selection, 1, -1 do
            if member.selection[i] == agent.id then table.remove(member.selection, i) end
        end
    end
    agent.selection = {}
    return true
end

local function destroy(self, id)
    local agent = self:get(id)
    if not agent then return false end
    agent:reset()
    return remove(self, agent)
end

local function each(self, fn)
    -- Joiners start on the next pass. Removed agents cannot run later in this pass.
    local batch, joined = {}, self.joined
    for i, member in ipairs(self.agents) do batch[i] = member end
    for _, member in ipairs(batch) do
        if member.zone == self and member.joined <= joined and fn(member) == false then break end
    end
end

local function tick(self, dt)
    each(self, function(member) member:tick(dt) end)
end

function zone.new(name)
    assert(type(name) == "string" and name:match("^[%w_%-]+$"), "expected zone identifier")
    return {name = name, joined = 0, byId = {}, agents = {}, groups = {}, add = add, remove = remove, destroy = destroy,
            get = get, join = join, leave = leave, leaveAll = leaveAll, contains = contains, leader = leader,
            center = center, each = each, tick = tick}
end

zone.position = position
return zone
