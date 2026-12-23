local tree = g_scenegraph.module("ai.tree")
local scene = {}

function scene.within(radius)
    assert(radius >= 0, "expected non-negative radius")
    return tree.condition("within " .. radius, function(board)
        return board.actor and board.target and
               g_vec3.distance(board.actor:worldPosition(), board.target:worldPosition()) <= radius
    end)
end

function scene.moveTo(speed, priority)
    assert(type(speed) == "string" or speed > 0, "expected positive speed")
    return tree.action("moveTo", function(board, dt)
        local actor, target = board.actor, board.target
        if not actor or not target or actor:parentId() ~= target:parentId() then
            return tree.FAILURE
        end
        local pos = actor:localPosition()
        local delta = target:localPosition() - pos
        local distance = g_vec3.length(delta)
        local step = (type(speed) == "string" and board[speed] or speed) * dt
        if distance > 0 then
            local nextPos = pos + delta * math.min(1, step / distance)
            actor:setLocalPosition(nextPos.x, nextPos.y, nextPos.z)
        end
        return distance <= step and tree.SUCCESS or tree.RUNNING
    end, {resources = {"movement"}, priority = priority})
end

-- Keep root motion under AI control. Sample each joint on the actor's own clock.
function scene.animator(actor)
    local joints = {}
    for _, id in ipairs(actor:childIds(nil, true)) do
        joints[#joints + 1] = g_scenegraph.get(id)
    end
    return function(clip, frame)
        for _, joint in ipairs(joints) do
            local pos, rot, scale = joint:sampleLocalTransform(clip, frame)
            joint:setLocalPosition(pos.x, pos.y, pos.z)
            joint:setLocalOrientation(rot)
            joint:setLocalScale(scale.x, scale.y, scale.z)
        end
    end
end

return scene
