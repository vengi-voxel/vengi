local zone = g_scenegraph.module("ai.zone")
local condition = {}

function condition.always() return true end
function condition.never() return false end

function condition.all(tests)
    return function(board, agent)
        for _, test in ipairs(tests) do
            if not test(board, agent) then return false end
        end
        return true
    end
end

function condition.any(tests)
    return function(board, agent)
        for _, test in ipairs(tests) do
            if test(board, agent) then return true end
        end
        return false
    end
end

function condition.negate(test)
    return function(board, agent) return not test(board, agent) end
end

function condition.property(key, expected, field)
    assert(type(key) == "string" and #key > 0 and #key < 65535 and not key:find("%z"), "invalid property key")
    if expected ~= nil then expected = tostring(expected) end
    return function(board)
        local node = board[field or "actor"]
        if type(node) ~= "userdata" or type(node.property) ~= "function" then return false end
        local value = node:property(key)
        return value ~= nil and (expected == nil or value == expected)
    end
end

function condition.hasEnemies(minimum)
    assert(not minimum or math.tointeger(minimum) and minimum >= 0, "invalid enemy count")
    return function(_, agent)
        local remaining = minimum or 1
        for _ in pairs(agent.aggro.byId) do
            remaining = remaining - 1
            if remaining <= 0 then return true end
        end
        return remaining <= 0
    end
end

function condition.inGroup(id)
    return function(_, agent) return agent.zone and agent.zone:contains(id, agent) end
end

function condition.isLeader(id)
    return function(_, agent) return agent.zone and agent.zone:leader(id) == agent end
end

function condition.closeToGroup(id, radius)
    assert(radius >= 0, "negative radius")
    return function(_, agent)
        local center = agent.zone and agent.zone:center(id)
        local pos = zone.position(agent)
        return center and pos and g_vec3.distance(pos, center) <= radius
    end
end

function condition.filter(select)
    return function(_, agent)
        agent.selection = select(agent)
        return #agent.selection > 0
    end
end

return condition
