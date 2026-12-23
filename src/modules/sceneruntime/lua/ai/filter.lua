local position = g_scenegraph.module("ai.zone").position
local filter = {}

function filter.empty() return {} end
function filter.all(agent) return agent.selection end

-- Filter expressions build one ordered selection. SelectEmpty clears prior results.
function filter.chain(sources)
    return function(agent)
        local result = {}
        for _, source in ipairs(sources) do
            if source == filter.empty then
                result = {}
            elseif source ~= filter.all then
                for _, id in ipairs(source(agent)) do result[#result + 1] = id end
            end
        end
        return result
    end
end

function filter.zone(agent)
    local ids = {}
    if agent.zone then
        for i, member in ipairs(agent.zone.agents) do ids[i] = member.id end
    end
    return ids
end

function filter.leader(id)
    return function(agent)
        local leader = agent.zone and agent.zone:leader(id)
        return leader and {leader.id} or {}
    end
end

function filter.members(id)
    return function(agent)
        local ids = {}
        local group = agent.zone and agent.zone.groups[id]
        if group then
            for i, member in ipairs(group) do ids[i] = member.id end
        end
        return ids
    end
end

function filter.highestAggro(agent)
    local id = agent.aggro:highest()
    return id and {id} or {}
end

function filter.nearby(radius)
    assert(radius >= 0, "negative radius")
    return function(agent)
        local pos, ids = position(agent), {}
        if pos and agent.zone then
            for _, member in ipairs(agent.zone.agents) do
                local other = position(member)
                if member ~= agent and other and g_vec3.distance(pos, other) <= radius then
                    ids[#ids + 1] = member.id
                end
            end
        end
        return ids
    end
end

function filter.first(select)
    return function(agent) return {select(agent)[1]} end
end

function filter.last(select)
    return function(agent)
        local ids = select(agent)
        return {ids[#ids]}
    end
end

function filter.random(n, select)
    assert(math.tointeger(n) and n >= 0, "invalid sample size")
    return function(agent)
        local ids, result = {}, {}
        for i, id in ipairs(select(agent)) do ids[i] = id end
        for i = 1, math.min(n, #ids) do
            local j = math.random(i, #ids)
            ids[j], ids[i] = ids[i], ids[j]
            result[i] = ids[i]
        end
        return result
    end
end

local function combine(mode, sources)
    assert(#sources > 0, "expected filters")
    return function(agent)
        local order, counts, result = {}, {}, {}
        for i, select in ipairs(sources) do
            local seen = {}
            for _, id in ipairs(select(agent)) do
                if not seen[id] then
                    if not counts[id] and (i == 1 or mode == "union") then order[#order + 1] = id end
                    counts[id] = (counts[id] or 0) + 1
                    seen[id] = true
                end
            end
        end
        for _, id in ipairs(order) do
            if mode == "union" or counts[id] == (mode == "intersection" and #sources or 1) then
                result[#result + 1] = id
            end
        end
        return result
    end
end

function filter.union(sources) return combine("union", sources) end
function filter.intersection(sources) return combine("intersection", sources) end
function filter.difference(sources) return combine("difference", sources) end
function filter.complement(select) return filter.difference {filter.zone, select} end

return filter
