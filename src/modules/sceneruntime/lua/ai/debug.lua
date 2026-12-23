local agents, uuid = ...
-- Leave room for the agent list and board in a 64 KiB frame.
local pageSize = 48

local function label(value)
    local text = tostring(value):sub(1, 256):gsub("%c", "?")
    return text == "" and " " or text
end

local function summary(agent)
    return string.format("%d %s %s ticks=%d %s", agent.id, label(agent.name),
                         agent.paused and "paused" or "active", agent.ticks, agent.root.status or "idle")
end

local function zone(agent)
    return agent.zone and agent.zone.name or "-"
end

local function describe(agent, lines, graphical, page, known)
    local pages = (#agent.nodes - 1) // pageSize + 1
    if page > pages or page < 1 then page = 1 end
    local first = (page - 1) * pageSize + 1
    local last = math.min(first + pageSize - 1, #agent.nodes)
    local revision
    if graphical then
        agent.revision = agent.revision or uuid()
        revision = agent.revision .. ":" .. page
        lines[#lines + 1] = table.concat({"tree", agent.id, revision, page, pages}, "\t")
    elseif pages > 1 then
        lines[#lines + 1] = string.format("page %d/%d (show %d PAGE)", page, pages, agent.id)
    end
    for i = first, last do
        local node = agent.nodes[i]
        local def = node.definition
        local status = node.tick == agent.ticks and (node.status or "aborted") or "idle"
        local reason = node.tick == agent.ticks and node.blockedBy
        local marker = agent.breakpoint == node and "*" or "-"
        if graphical then
            if known ~= revision then
                node.uuid = node.uuid or uuid()
                lines[#lines + 1] = table.concat({"node", node.uuid, node.number, node.depth, label(def.name),
                    label(def.expression or def.kind or (def.test and "Condition" or "Action")),
                    label(def.condition or "-")}, "\t")
            end
            lines[#lines + 1] = table.concat({"state", status, marker, node.last or "-", label(reason or "-")}, "\t")
        else
            lines[#lines + 1] = string.format("%s%d %s%s [%s] %s %s", marker == "*" and "*" or " ", node.number,
                string.rep("  ", node.depth), label(def.name), status, label(reason or def.expression or ""), label(def.condition or ""))
        end
    end
    local keys = {}
    for key, value in pairs(agent.board) do
        local kind = type(value)
        if type(key) == "string" and (kind == "boolean" or kind == "number" or kind == "string") then
            keys[#keys + 1] = key
        end
    end
    table.sort(keys)
    for _, key in ipairs(keys) do
        local edit = agent.tuning[key]
        local value = label(agent.board[key])
        if graphical then
            lines[#lines + 1] = table.concat({"value", label(key), value, edit and edit.kind or "-",
                                              edit and edit.low or "-", edit and edit.high or "-"}, "\t")
        else
            lines[#lines + 1] = label(key) .. " = " .. value .. (edit and " (editable)" or "")
        end
    end
    for _, entry in ipairs(agent.aggro:entries()) do
        lines[#lines + 1] = table.concat({"aggro", label(entry.id), entry.value, entry.mode}, "\t")
    end
    if #agent.selection > 0 then lines[#lines + 1] = "selection\t" .. label(table.concat(agent.selection, ", ")) end
    if agent.zone then
        for id in pairs(agent.zone.groups) do
            if agent.zone:contains(id, agent) then
                lines[#lines + 1] = "group\t" .. label(id) .. "\tleader " .. agent.zone:leader(id).id
            end
        end
    end
end

local function snapshot(id, args)
    local filter, page, known = args:match("^([%w_%-]*) *@(%d+) *([%w%-:]*)$")
    if not page then filter = args end
    if filter == "" then filter = nil end
    local lines, first = {"snapshot"}
    for _, agent in pairs(agents) do
        if not filter or filter == zone(agent) then
            local board = agent.board
            local pos = type(board.actor) == "userdata" and board.actor:worldPosition() or board.position
            if type(pos) ~= "userdata" and type(pos) ~= "table" then pos = nil end
            lines[#lines + 1] = table.concat({"agent", agent.id, label(agent.name), label(zone(agent)),
                agent.paused and "paused" or "active", agent.ticks, agent.root.status or "idle",
                pos and pos.x or "-", pos and pos.y or "-", pos and pos.z or "-", tonumber(board.orientation) or 0}, "\t")
            if not first or agent.id < first.id then first = agent end
        end
    end
    local selected = agents[id]
    if not selected or filter and zone(selected) ~= filter then selected = first end
    if selected then
        describe(selected, lines, true, tonumber(page) or 1, known)
    end
    return table.concat(lines, "\n")
end

local function tune(agent, args)
    local key, value = args:match("^([%w_]+) (.*)$")
    local spec = agent.tuning[key]
    if not spec or spec.kind ~= type(agent.board[key]) then return "error: value is not editable" end
    if spec.kind == "number" then
        value = tonumber(value)
        if not value or not (value >= spec.low and value <= spec.high) then return "error: out of range" end
    elseif spec.kind == "boolean" then
        if value ~= "true" and value ~= "false" then return "error: expected boolean" end
        value = value == "true"
    elseif #value > 256 then
        return "error: string too long"
    end
    agent.board[key] = value
    return key .. " = " .. tostring(value)
end

local function findNode(agent, id)
    if not id then return end
    local number = tonumber(id)
    for _, node in ipairs(agent.nodes) do
        if node.number == number or node.uuid == id then return node end
    end
end

local function edit(agent, op, args)
    local id, text, condition, name = args:match("^(%S+) (%S+) (%S+) (.+)$")
    if not id then id, text, condition = args:match("^(%S+) (%S+) (%S+)$") end
    if not id then id, text = args:match("^(%S+) (%S+)$") end
    if op == "delete" then id = args:match("^(%S+)$") end
    local target = findNode(agent, id)
    if not target then return "error: unknown node" end
    if op == "delete" and target == agent.root then return "error: cannot delete root" end
    if op == "add" and not target.children then return "error: expected parent" end
    local loader = g_scenegraph.module("ai.loader")
    -- Each occurrence gets its own copy even if the script reused a definition.
    local previous = {}
    local function change(node)
        if node == target and op == "delete" then return nil end
        local def, copy = node.definition, {}
        for k, v in pairs(def) do copy[k] = v end
        if node.children then
            copy.children = {}
            for _, child in ipairs(node.children) do
                copy.children[#copy.children + 1] = change(child)
            end
        end
        if node == target then
            if op == "add" then
                copy.children[#copy.children + 1] = loader.node(text, condition, name)
            else
                if text ~= "Keep" then copy = loader.node(text, nil, nil, copy.children) end
                copy.name = name or def.name
                if condition == "Keep" then
                    copy.guard, copy.condition = def.guard, def.condition
                elseif condition == "-" then
                    copy.guard, copy.condition = nil, nil
                elseif condition then
                    copy.guard, copy.condition = loader.condition(condition), condition
                end
            end
        end
        previous[copy] = node
        return copy
    end
    agent:setTree(change(agent.root), previous)
    return "tree updated"
end

local function control(agent, op, args)
    if op == "step" then
        if agent.step then return "error: step already queued" end
        local ms = tonumber(args)
        if args ~= "" and (not ms or ms <= 0 or ms > 60000) then return "error: expected 1..60000 ms" end
        agent.paused, agent.step = true, ms and ms / 1000 or true
        return "step queued"
    end
    if args ~= "" then return "error: unexpected arguments" end
    if op == "pause" or op == "resume" then
        agent.paused, agent.step = op == "pause", false
    elseif op == "reset" then
        agent:reset()
    elseif op == "clear" then
        agent.breakpoint = nil
    else
        return "error: unknown command"
    end
    return summary(agent)
end

return function(request)
    if request:find("%c") then return "error: invalid command" end
    if request == "ping" then return "pong" end
    if request == "list" or request == "zones" then
        local lines, seen = {}, {}
        for _, agent in pairs(agents) do
            local entry = request == "list" and summary(agent) or zone(agent)
            if not seen[entry] then lines[#lines + 1], seen[entry] = entry, true end
        end
        table.sort(lines)
        return #lines > 0 and table.concat(lines, "\n") or "No agents"
    end
    local op, id, args = request:match("^(%a+) ([%w_%-]+) (.*)$")
    if not op then
        op, id = request:match("^(%a+) ([%w_%-]+)$")
        args = ""
    end
    if op == "snapshot" then return snapshot(tonumber(id), args) end
    if op == "zone" then
        local action, delta = args:match("^(%a+) *(%d*)$")
        if action == "step" then
            for _, agent in pairs(agents) do
                if zone(agent) == id and agent.step then return "error: step already queued" end
            end
        end
        local count = 0
        for _, agent in pairs(agents) do
            if zone(agent) == id then
                local reply = control(agent, action, delta)
                if reply:match("^error:") then return reply end
                count = count + 1
            end
        end
        return count > 0 and "agents " .. count or "error: unknown zone"
    end
    local agent = agents[tonumber(id)]
    if not agent then return "error: unknown agent" end
    if op == "show" then
        local lines = {summary(agent)}
        local page = args == "" and 1 or math.tointeger(args)
        if not page or page < 1 then return "error: expected page number" end
        describe(agent, lines, false, page)
        return table.concat(lines, "\n")
    elseif op == "break" then
        local node = findNode(agent, args)
        if not node then return "error: unknown node" end
        agent.breakpoint = node
        return "breakpoint set"
    elseif op == "set" then
        return tune(agent, args)
    elseif op == "add" or op == "update" or op == "delete" then
        return edit(agent, op, args)
    end
    return control(agent, op, args)
end
