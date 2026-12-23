local bt = g_scenegraph.module("ai.tree")
local c = g_scenegraph.module("ai.condition")
local f = g_scenegraph.module("ai.filter")
local m = g_scenegraph.module("ai.movement")
local loader = {}
local trees = {}

local function single(items)
    assert(#items == 1, "expected one child")
    return items[1]
end

local factories = {
    node = {
        PrioritySelector = function(_, children) return bt.selector(children) end,
        ReactiveSelector = function(_, children) return bt.reactiveSelector(children) end,
        Sequence = function(_, children) return bt.sequence(children) end,
        ReactiveSequence = function(_, children) return bt.reactiveSequence(children) end,
        Parallel = function(p, children) return bt.parallel(children, p[1]) end,
        RandomSelector = function(_, children) return bt.randomSelector(children) end,
        ProbabilitySelector = bt.probabilitySelector,
        Invert = function(_, children) return bt.invert(single(children)) end,
        Succeed = function(_, children) return bt.succeed(single(children)) end,
        Fail = function(_, children) return bt.fail(single(children)) end,
        Limit = function(p, children) return bt.limit(p[1] or 1, single(children)) end,
        Cooldown = function(p, children) return bt.cooldown((p[1] or 1000) / 1000, single(children)) end,
        Idle = function(p) return bt.wait((p[1] or 1000) / 1000) end,
        Subtree = function(p) return assert(trees[p[1]], "unknown subtree") end
    },
    condition = {
        True = function() return c.always end,
        False = function() return c.never end,
        Property = function(p) return c.property(p[1], p[2], p[3]) end,
        HasEnemies = function(p) return c.hasEnemies(p[1]) end,
        IsInGroup = function(p) return c.inGroup(p[1]) end,
        IsGroupLeader = function(p) return c.isLeader(single(p)) end,
        IsCloseToGroup = function(p) return c.closeToGroup(p[1], p[2]) end
    },
    filter = {
        SelectZone = function() return f.zone end,
        SelectHighestAggro = function() return f.highestAggro end,
        SelectGroupLeader = function(p) return f.leader(single(p)) end,
        SelectGroupMembers = function(p) return f.members(single(p)) end,
        Nearby = function(p) return f.nearby(single(p)) end
    },
    steering = {
        Wander = function(p) return m.wander(p[1]) end,
        GroupSeek = function(p) return m.group(single(p)) end,
        GroupFlee = function(p) return m.group(single(p), true) end,
        SelectionSeek = function() return m.selection() end,
        SelectionFlee = function() return m.selection(true) end
    }
}

function loader.register(kind, name, factory)
    local registry = assert(factories[kind], "unknown factory type")
    assert(factory == nil or type(factory) == "function", "invalid factory")
    registry[name] = factory
end

-- Debug commands construct one node or guard. Compose trees and predicates in Lua.
local function parse(text)
    local name, rest = text:match("^([%a_][%w_]*)(.*)$")
    assert(name, "expected type")
    local params = {}
    if rest ~= "" then
        local values = assert(rest:match("^{([%w_%.:+%-,]+)}$"), "invalid parameters")
        for value in (values .. ","):gmatch("([^,]*),") do
            local number = tonumber(value)
            assert(value ~= "" and (not number or math.abs(number) < math.huge), "invalid parameter")
            params[#params + 1] = number or value
        end
    end
    return name, params
end

function loader.condition(text)
    local kind, params = parse(text)
    local factory = factories.condition[kind]
    if factory then return factory(params) end
    local select = assert(factories.filter[kind], "unknown condition " .. kind)
    return c.filter(select(params))
end

function loader.node(text, condition, name, children)
    local kind, params = parse(text)
    local factory = factories.node[kind]
    local def
    if factory then
        def = factory(params, children or {})
    else
        local steering = assert(factories.steering[kind], "unknown node " .. kind)
        def = m.steer(steering(params))
    end
    if children then
        assert(def.children and #def.children == #children, "cannot discard children")
        for i, child in ipairs(children) do assert(def.children[i] == child, "cannot replace children") end
    end
    if condition and condition ~= "-" then def = bt.guard(loader.condition(condition), def, condition) end
    local copy = {}
    for key, value in pairs(def) do copy[key] = value end
    copy.name, copy.expression = name or def.name, text
    return copy
end

function loader.add(name, definition)
    assert(not trees[name] and definition, "invalid or duplicate tree")
    trees[name] = definition
end

function loader.load(name) return trees[name] end

function loader.names()
    local names = {}
    for name in pairs(trees) do names[#names + 1] = name end
    table.sort(names)
    return names
end

return loader
