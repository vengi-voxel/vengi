-- Weak values keep debugger references from extending an agent's lifetime.
local agents, debugger, uuid = ...
local aggro = g_scenegraph.module("ai.aggro")
local nextId = 0
local tree = { SUCCESS = "success", FAILURE = "failure", RUNNING = "running", BLOCKED = "blocked" }

function tree.action(name, run, hooks)
    assert(type(name) == "string" and type(run) == "function", "expected action name and function")
    hooks = hooks or {}
    if hooks.resources ~= nil then
        local names = hooks.resources
        assert(type(names) == "table", "expected resource list")
        local count = 0
        for i, key in pairs(names) do
            assert(math.tointeger(i) == i and i >= 1 and i <= #names and
                   type(key) == "string" and key ~= "", "expected resource names")
            count = count + 1
        end
        assert(count == #names, "missing resource name")
    end
    local priority = hooks.priority == nil and 0 or hooks.priority
    assert(type(priority) == "number" and priority > -math.huge and priority < math.huge, "invalid priority")
    return { name = name, run = run, hooks = hooks }
end

function tree.condition(name, test)
    assert(type(test) == "function", "expected condition function")
    return { name = name, test = test }
end

function tree.wait(seconds)
    assert(type(seconds) == "string" or seconds >= 0, "expected non-negative wait time")
    return tree.action("wait " .. seconds, function(board, dt, memory)
        local delay = type(seconds) == "string" and board[seconds] or seconds
        memory.elapsed = (memory.elapsed or 0) + dt
        return memory.elapsed >= delay and tree.SUCCESS or tree.RUNNING
    end)
end

local function composite(kind)
    return function(children)
        assert(type(children) == "table" and #children > 0, "expected at least one child")
        return { name = kind, kind = kind, children = children }
    end
end

tree.sequence = composite("sequence")
tree.selector = composite("selector")
tree.reactiveSequence = composite("reactiveSequence")
tree.reactiveSelector = composite("reactiveSelector")
tree.randomSelector = composite("randomSelector")

function tree.probabilitySelector(weights, children)
    local def = composite("probabilitySelector")(children)
    assert(#weights == #children, "expected one weight per child")
    local sum = 0.0
    for _, weight in ipairs(weights) do
        assert(weight >= 0, "negative weight")
        sum = sum + weight
    end
    assert(sum > 0 and sum < math.huge, "expected positive finite weight sum")
    def.weights, def.sum = weights, sum
    return def
end

function tree.parallel(children, required)
    local def = composite("parallel")(children)
    if required then
        assert(math.tointeger(required) and required >= 1 and required <= #children, "invalid success threshold")
        def.required = required
    end
    return def
end

local function decorator(kind, child)
    assert(child, "expected child")
    return { name = kind, kind = kind, children = { child }, unary = true }
end

function tree.invert(child) return decorator("invert", child) end
function tree.fail(child) return decorator("fail", child) end
function tree.succeed(child) return decorator("succeed", child) end

function tree.limit(amount, child)
    assert(math.tointeger(amount) and amount >= 0, "invalid limit")
    local def = decorator("limit", child)
    def.limit = amount
    return def
end

function tree.cooldown(seconds, child)
    assert(seconds >= 0, "invalid cooldown")
    local def = decorator("cooldown", child)
    def.cooldown = seconds
    return def
end

function tree.guard(test, child, name)
    assert(type(test) == "function", "expected predicate")
    local def = {}
    for k, v in pairs(child) do def[k] = v end
    def.condition = name or "guard"
    local inner = child.guard
    if inner then
        def.guard = function(board, agent) return test(board, agent) and inner(board, agent) end
        def.condition = def.condition .. " and " .. child.condition
    else
        def.guard = test
    end
    return def
end

local function higherPriority(a, b)
    if a.priority == b.priority then return a.index < b.index end
    return a.priority > b.priority
end

local function instantiate(def, nodes, depth, parent)
    assert(depth <= 64 and #nodes < 2048, "tree exceeds depth or node budget")
    assert(type(def) == "table" and (def.run or def.test or def.children), "expected tree node")
    local node = { definition = def, depth = depth, parent = parent, index = #nodes + 1,
                   priority = def.hooks and def.hooks.priority or 0 }
    nodes[#nodes + 1] = node
    if def.children then
        local n = #def.children
        assert(n > 0 and (not def.unary or n == 1) and (not def.weights or n == #def.weights)
               and (not def.required or n >= def.required), "invalid child count")
        node.children = {}
        for i = 1, n do
            local child = instantiate(def.children[i], nodes, depth + 1, node)
            node.children[i] = child
            if i == 1 or child.priority > node.priority then node.priority = child.priority end
        end
        if def.kind == "parallel" or def.kind == "randomSelector" then
            -- Keep the original child order for the debugger and live edits.
            node.order = {table.unpack(node.children)}
            table.sort(node.order, higherPriority)
        end
    end
    return node
end

local function abort(node, agent)
    if node.status ~= tree.RUNNING and not node.blockedBy then return end
    node.status, node.blockedBy = nil, nil
    if node.children then
        for _, child in ipairs(node.children) do abort(child, agent) end
    elseif node.memory then
        local hooks = node.definition.hooks
        if hooks.onAbort then hooks.onAbort(agent.board, node.memory, agent) end
        if hooks.resources and node.claimedTick ~= agent.ticks then
            for _, key in ipairs(hooks.resources) do
                if agent.owners[key] == node then agent.owners[key] = nil end
            end
        end
        node.memory = nil
    end
end

local visit

-- Sequential actions can hand a resource to their successor in the same tick.
local function concurrent(a, b)
    while a.depth > b.depth do a = a.parent end
    while b.depth > a.depth do b = b.parent end
    while a ~= b do a, b = a.parent, b.parent end
    return a.order ~= nil
end

local function acquire(node, agent, resources)
    -- Check the entire request before interrupting any previous owner.
    for _, key in ipairs(resources) do
        local owner = agent.owners[key]
        if owner and owner.claimedTick == agent.ticks and concurrent(owner, node) then
            abort(node, agent)
            node.blockedBy = key .. " held by #" .. owner.number .. " " .. owner.definition.name
            return false
        end
    end
    for _, key in ipairs(resources) do
        local owner = agent.owners[key]
        if owner and owner ~= node then abort(owner, agent) end
        agent.owners[key] = node
    end
    node.claimedTick = agent.ticks
    return true
end

local function action(node, agent, dt)
    local def = node.definition
    if def.hooks.resources and not acquire(node, agent, def.hooks.resources) then
        return tree.BLOCKED
    end
    -- A replacement action must see the previous branch's cleanup before onEnter.
    local branch = node
    while branch.parent do
        local parent = branch.parent
        if parent.definition.kind == "reactiveSelector" and parent.cursor then
            local old = parent.children[parent.cursor]
            if old ~= branch and old.tick ~= agent.ticks then abort(old, agent) end
        end
        branch = parent
    end
    if not node.memory then
        node.memory = {}
        if def.hooks.onEnter then def.hooks.onEnter(agent.board, node.memory, agent) end
    end
    local status = def.run(agent.board, dt, node.memory, agent)
    if status ~= tree.RUNNING then
        if status ~= tree.SUCCESS and status ~= tree.FAILURE then
            error("invalid action result for " .. def.name)
        end
        if def.hooks.onExit then def.hooks.onExit(agent.board, node.memory, status, agent) end
        node.memory = nil
    end
    return status
end

local function parallel(node, agent, dt)
    local required = node.definition.required
    local running, successes = 0, 0
    for _, child in ipairs(node.order) do
        local status = child.status
        if not required or node.status ~= tree.RUNNING or not status or status == tree.RUNNING or child.blockedBy then
            status = visit(child, agent, dt)
        end
        if status == tree.RUNNING or (required and child.blockedBy) then running = running + 1 end
        if status == tree.SUCCESS then successes = successes + 1 end
    end
    if not required then return running > 0 and tree.RUNNING or tree.SUCCESS end
    if successes < required and successes + running >= required then return tree.RUNNING end
    for _, child in ipairs(node.children) do abort(child, agent) end
    return successes >= required and tree.SUCCESS or tree.FAILURE
end

local function evaluate(node, agent, dt, resume)
    local def = node.definition
    if def.guard and not def.guard(agent.board, agent) then
        abort(node, agent)
        return tree.BLOCKED
    end
    if def.test then return def.test(agent.board, agent) and tree.SUCCESS or tree.FAILURE end
    if def.run then return action(node, agent, dt) end
    local children, kind = node.children, def.kind
    if def.unary then
        if def.limit and (node.count or 0) >= def.limit then return tree.SUCCESS end
        if node.ready and agent.time < node.ready then return tree.BLOCKED end
        local status = visit(children[1], agent, dt)
        node.blockedBy = children[1].blockedBy
        if status == tree.RUNNING or status == tree.BLOCKED then return status end
        if kind == "invert" then return status == tree.SUCCESS and tree.FAILURE or tree.SUCCESS end
        if kind == "succeed" then return tree.SUCCESS end
        if kind == "fail" then return tree.FAILURE end
        if def.limit then node.count = (node.count or 0) + 1 end
        if def.cooldown then node.ready = agent.time + def.cooldown end
        return status
    end
    if kind == "parallel" then return parallel(node, agent, dt) end
    if def.weights then
        if not resume then
            node.cursor = #children
            local sample = math.random() * def.sum
            for i, weight in ipairs(def.weights) do
                sample = sample - weight
                if sample < 0 then
                    node.cursor = i
                    break
                end
            end
        end
        local status = visit(children[node.cursor], agent, dt)
        node.blockedBy = children[node.cursor].blockedBy
        return status
    end
    if kind == "randomSelector" then
        local order = node.order
        local result, last = tree.FAILURE, 0
        for i = 1, #order do
            if i > last then
                last = i
                while last < #order and order[last + 1].priority == order[i].priority do last = last + 1 end
            end
            local j = math.random(i, last)
            order[i], order[j] = order[j], order[i]
            local status = visit(order[i], agent, dt)
            if status == tree.RUNNING or status == tree.SUCCESS and result ~= tree.RUNNING then
                result = status
            end
        end
        return result
    end
    local sequence = kind == "sequence" or kind == "reactiveSequence"
    local reactive = kind == "reactiveSelector" or kind == "reactiveSequence"
    local first = resume and not reactive and node.cursor or 1
    for i = first, #children do
        local status = visit(children[i], agent, dt)
        if status == tree.RUNNING or (sequence and status ~= tree.SUCCESS) or (not sequence and status == tree.SUCCESS) then
            if reactive and node.cursor and node.cursor > i then abort(children[node.cursor], agent) end
            node.cursor = i
            node.blockedBy = children[i].blockedBy
            return status
        end
    end
    return sequence and tree.SUCCESS or tree.FAILURE
end

visit = function(node, agent, dt)
    local resume = node.status == tree.RUNNING or node.blockedBy ~= nil
    node.tick, node.last = agent.ticks, agent.time
    node.status = evaluate(node, agent, dt, resume)
    if node.status ~= tree.BLOCKED then node.blockedBy = nil end
    return node.status
end

local function reset(agent)
    abort(agent.root, agent)
    for _, node in ipairs(agent.nodes) do
        node.claimedTick, node.blockedBy = nil, nil
        node.tick, node.status, node.last, node.cursor, node.count, node.ready = nil, nil, nil, nil, nil, nil
    end
    agent.ticks, agent.time, agent.step, agent.owners = 0, 0, false, {}
end

local function setTree(agent, definition, previous)
    local nodes = {}
    local root = instantiate(definition, nodes, 0)
    local breakpoint
    for _, node in ipairs(nodes) do
        local old = previous and previous[node.definition]
        if old then
            node.number, node.uuid = old.number, old.uuid
            if old == agent.breakpoint then breakpoint = node end
        else
            agent.nextNumber = agent.nextNumber + 1
            node.number = agent.nextNumber
        end
    end
    if agent.root then abort(agent.root, agent) end
    agent.root, agent.nodes, agent.breakpoint, agent.owners = root, nodes, breakpoint, {}
    agent.revision = nil
end

local function tick(agent, dt)
    if agent.paused and not agent.step then return agent.root.status end
    if type(agent.step) == "number" then dt = agent.step end
    assert(dt >= 0 and dt < math.huge, "expected finite non-negative time step")
    agent.step = false
    agent.ticks, agent.time = agent.ticks + 1, agent.time + dt
    agent.aggro:update(dt)
    local result = visit(agent.root, agent, dt)
    -- Completed actions still exclude concurrent writers until this tick ends.
    for key, owner in pairs(agent.owners) do
        if owner.status ~= tree.RUNNING then agent.owners[key] = nil end
    end
    if agent.breakpoint and agent.breakpoint.tick == agent.ticks then agent.paused = true end
    return result
end

local function expose(agent, key, low, high)
    assert(key:match("^[%a_][%w_]*$"), "expected identifier")
    local value = agent.board[key]
    local kind = type(value)
    if kind == "number" then
        assert(low <= value and value <= high and low > -math.huge and high < math.huge, "invalid tuning range")
    else
        assert(kind == "boolean" or kind == "string", "expected scalar")
    end
    agent.tuning[key] = {kind = kind, low = low, high = high}
end

function tree.agent(name, root, board)
    assert(type(name) == "string" and (board == nil or type(board) == "table"), "expected name and blackboard")
    nextId = nextId + 1
    local agent = { id = nextId, nextNumber = 0, name = name, board = board or {}, ticks = 0, time = 0, tick = tick,
                    reset = reset, setTree = setTree, aggro = aggro.new(), selection = {}, tuning = {}, expose = expose }
    setTree(agent, root)
    agents[nextId] = agent
    return agent
end

return tree, debugger(agents, uuid)
