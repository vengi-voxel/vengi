local bt = g_scenegraph.module("ai.tree")
local position = g_scenegraph.module("ai.zone").position
local movement = {}

local function direction(target, flee)
    return function(agent, speed, dt)
        local pos, goal = position(agent), target(agent)
        if not pos or not goal then return end
        local delta = goal - pos
        local distance = g_vec3.length(delta)
        if distance == 0 then return delta end
        local length = flee and -speed or math.min(speed, distance / math.max(dt, 1e-9))
        return delta * (length / distance)
    end
end

function movement.target(point, flee)
    return direction(function() return point end, flee)
end

function movement.group(id, flee)
    return direction(function(agent) return agent.zone and agent.zone:center(id) end, flee)
end

function movement.selection(flee, index, offset)
    return direction(function(agent)
        local target = agent.zone and agent.zone:get(agent.selection[index or 1])
        local pos = target and position(target)
        if pos and offset then return pos + offset end
        return pos
    end, flee)
end

function movement.wander(rotation)
    assert(not rotation or type(rotation) == "number", "invalid rotation")
    return function(agent, speed)
        local angle = agent.board.orientation or 0
        return g_vec3.new(math.sin(angle) * speed, 0, math.cos(angle) * speed),
               (math.random() - math.random()) * (rotation or math.rad(10))
    end
end

function movement.weighted(parts, weights)
    assert(#parts > 0 and (not weights or #weights == #parts), "expected steering weights")
    for _, weight in ipairs(weights or {}) do assert(weight > 0 and weight < math.huge, "invalid weight") end
    return function(agent, speed, dt)
        local sum, turn, total = g_vec3.new(0, 0, 0), 0, 0
        for i, part in ipairs(parts) do
            local v, rate = part(agent, speed, dt)
            if v then
                local weight = weights and weights[i] or 1
                sum = sum + v * weight
                turn = turn + (rate or 0) * weight
                total = total + weight
            end
        end
        if total > 0 then return sum * (1 / total), turn / total end
    end
end

function movement.steer(steering, priority)
    return bt.action("steer", function(board, dt, _, agent)
        local pos = position(agent)
        if not pos or board.actor and board.actor:parentId() ~= 0 then return bt.FAILURE end
        local v, angular = steering(agent, board.speed or 1, dt)
        if not v then return bt.FAILURE end
        local nextPos = pos + v * dt
        local angle = board.orientation or 0
        if angular and angular ~= 0 then
            angle = (angle + angular * dt) % (2 * math.pi)
        elseif v.x ~= 0 or v.z ~= 0 then
            angle = math.atan(v.x, v.z)
        end
        board.orientation = angle
        if board.actor then
            board.actor:setLocalPosition(nextPos.x, nextPos.y, nextPos.z)
            board.actor:setLocalOrientation(g_quat.rotateY(angle))
        else
            board.position = nextPos
        end
        return bt.SUCCESS
    end, {resources = {"movement"}, priority = priority})
end

return movement
