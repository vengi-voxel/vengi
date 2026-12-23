# Scene behaviour trees

## Try a patrol

From a native build, run these commands from the repository root.

```sh
build/voxconvert/vengi-voxconvert --script "ai_patrol 8" --output patrol.vengi
build/scenegame/vengi-scenegame --scene patrol.vengi --ai-view --ai-debug 7100
```

Use **F8** or **Behaviour tree** to toggle the inspector. The local view
works without a network listener. Pick an agent in the dropdown or on the
world map. Blue means running, green success, red failure or abort, amber
blocked and grey idle. Hover over a node to see its condition and last visit.
Right-click for breakpoints and tree edits. Check **Zone** to apply pause,
step, resume and reset to the entire zone.

| Agent | Behaviour | Try changing |
| --- | --- | --- |
| 1 Guard (orange) | Patrols two posts. Hold Space to interrupt. | Set `speed` to 0 and watch `clip` switch to idle. Adjust `delay` at each post. |
| 2 Scout (blue) | Follows the group leader in the next lane. | Toggle `follow` and compare the selected branch and animation. |
| 3 Mechanic (green) | Works at the bench and waves. | Turn off `onDuty` to interrupt the task. |
| 4 Courier (purple) | Picks up cargo, carries it across the track and counts deliveries. | Change `speed` and watch `loaded` and `deliveries`. |

For a second graphical view run `build/scenegame/vengi-scenegame --ai-connect 7100`.
For a terminal session run `python3 contrib/network/ai_debug.py 7100`.
Try the following commands one at a time.

```text
list
show 1
break 1 6
watch 1
```

Node 6 is the turn action. After the guard changes direction, the debugger
shows the new destination and the visited nodes. Press Ctrl+C to exit the
watch. Reconnect and use `clear 1`, `step 1`, `show 1` and `resume 1`.

## Write a scene script

Load the Lua modules with [g_scenegraph.module](lua/scenegraph.md#module).
They are built into the scene runtime and cached for the life of the script.
A unique, approved scene module of the same name takes precedence.
Keep the agent in a local variable captured by a callback. For example, give
two sibling models the names Guard and Target and add this scene script.

```lua
local bt = g_scenegraph.module("ai.tree")
local scene = g_scenegraph.module("ai.scene")
local follow = bt.reactiveSequence {
    scene.within(30),
    scene.moveTo(5)
}
local guard = bt.agent("Guard", follow, {
    actor = assert(g_scenegraph.getByName("Guard")),
    target = assert(g_scenegraph.getByName("Target"))
})

function tick(dt)
    guard:tick(dt)
end
```

The guard moves while the target is within 30 world units. The condition is
rechecked every tick. Use `fixedTick(dt)` for actions tied to the
[physics step](LUAScript.md#scene-simulation). Tick an agent from one callback.
A scene script reset also resets the agents and debugger IDs.

### ai.tree

Use `bt.agent(name, root, board)` for each actor. A tree definition can be
shared. Each agent has its own action memory and cursor at each node.
The optional blackboard table is available as `agent.board`. Use a separate
table per agent unless they should share values.

| Operation | Behaviour |
| --- | --- |
| `agent:tick(dt)` | Advance once, in seconds. Return `bt.SUCCESS`, `bt.FAILURE`, `bt.RUNNING` or `bt.BLOCKED`. A terminal result starts a fresh traversal on the next tick. A paused agent returns its last result or nil before its first tick. |
| `agent:reset()` | Abort running actions and clear node state, time, tick count and pending step. Keep the board, pause state and breakpoint. |
| `bt.action(name, run, hooks)` | Call `run(board, dt, memory, agent)`. Return success, failure or running. The memory table survives consecutive running ticks. |
| `bt.condition(name, test)` | Map the truth value of `test(board, agent)` to success or failure. |
| `bt.wait(seconds)` | Return running until the accumulated time reaches the duration. A string reads the duration from the board. |
| `bt.sequence { ... }` | Visit children until one fails, blocks or runs. Succeed when all succeed. |
| `bt.selector { ... }` | Visit children until one succeeds or runs. Fail if every child fails or blocks. |
| `bt.reactiveSequence { ... }`, `bt.reactiveSelector { ... }` | Start at the first child on every tick. A skipped running branch restarts when selected again. |
| `bt.guard(test, child, name)` | Test guards from the outside in. The first false result aborts the child and returns blocked. |
| `bt.randomSelector(children)` | Visit all children in shuffled order. Running takes precedence over success, then failure. |
| `bt.probabilitySelector(weights, children)` | Pick one child with non-negative relative weights. Keep it while running. |
| `bt.parallel(children)` | Tick every child. Succeed when none are running. |
| `bt.parallel(children, required)` | Retain terminal results until the success threshold is reached or impossible. Abort remaining tasks then. |
| `bt.invert(child)`, `bt.succeed(child)`, `bt.fail(child)` | Swap or override terminal results. Pass running and blocked through. |
| `bt.limit(n, child)` | Allow n completed runs per reset, then succeed without ticking the child. |
| `bt.cooldown(seconds, child)` | Block re-entry for the interval after completion. |
| `agent:setTree(root)` | Validate a new tree, abort the current traversal and clear the breakpoint. Keep time and board. |
| `agent:expose(key, low, high)` | Make an existing number editable within finite bounds. Omit bounds for a boolean or string. |

The ordinary sequence and selector resume at the running child. Every child
visited during a tick receives the same `dt`. Keep persistent decisions in the
board and action-local progress in memory.

A reactive selector checks higher-priority guards and conditions first. When
a replacement action can start, the running branch receives `onAbort` before
the replacement enters. This also applies if the replacement then fails.
Use a guard to check whether an action is eligible before starting it.

For example, a running action can own a temporary pose. Clean up when the
action finishes and when a higher priority branch preempts it.

```lua
local function release(board)
    board.pose = nil
end
local wave = bt.action("greet", function(board, dt, memory, agent)
    memory.elapsed = (memory.elapsed or 0) + dt
    return memory.elapsed >= 2 and bt.SUCCESS or bt.RUNNING
end, {
    onEnter = function(board, memory, agent) board.pose = "wave" end,
    onExit = release,  -- receives board, memory, status, agent
    onAbort = release  -- receives board, memory, agent
})
```

### Sharing resources between actions

Declare the resources each action writes in its options table. Names are
local to an agent. Choose any nonempty strings that make sense for your rig.
For example, reloading can interrupt aiming while the actor keeps walking.

```lua
local aim = bt.action("aim", function(board)
    board.pose = "aim"
    return bt.RUNNING
end, {resources = {"arms", "weapon"}})

local reload = bt.action("reload", function(board, dt, memory)
    board.pose = "reload"
    memory.time = (memory.time or 0) + dt
    if memory.time < 1 then return bt.RUNNING end
    board.ammo = 10
    return bt.SUCCESS
end, {resources = {"arms", "weapon"}, priority = 10})

local root = bt.parallel {
    aim,
    bt.guard(function(board) return board.ammo == 0 end, reload, "empty"),
    scene.moveTo(5)
}
```

- Concurrent branches run on the scene thread, highest priority first.
  A branch uses the highest priority among its descendants. Priority defaults
  to zero. Ties follow child order in `parallel` and shuffle in `randomSelector`.
- An action acquires all its resources together before `onEnter`. If a
  concurrent branch already used one this tick, the action is `BLOCKED`.
  Hover over it in the inspector to see the resource and the owning node.
- If a running action loses a resource, its `onAbort` runs before the new
  owner starts. Its next entry gets fresh memory. Once an action runs, other
  branches must wait until the next tick even if the action finishes or is
  aborted. Consecutive actions in a sequence can reuse resources immediately.
- A threshold parallel retries resource conflicts and remembers completed
  branches. A sequence resumes at the blocked step, so earlier effects such
  as spending ammunition happen once. A plain parallel visits every child
  each tick, so a continuously eligible high-priority action can keep another
  action blocked.
- `scene.moveTo(speed, priority)` and `movement.steer(fn, priority)` both use
  `movement`. The priority argument is optional. Custom actions without
  `resources` run without any claims.

### ai.scene

Both nodes use `board.actor` and `board.target` from the scene graph and fail
when either is missing. `scene.within(radius)` checks world-space distance.
`scene.moveTo(speed)` moves an unlocked actor towards a sibling in local units
per second, stopping at its position. Pass a number or a board key for speed. It follows a straight line and fails for
different parents. Use an actor without a physics body. For a simulated body,
implement an action using [applyImpulse](lua/scene-script-node.md#applyimpulse).

Use `local animate = scene.animator(actor)` once per character rig. Call
`animate("walk", frame)` after moving the root. The helper caches descendants,
[samples their local transforms](lua/scene-script-node.md#samplelocaltransform)
and writes translation, rotation and scale to the active pose. Keep each
source clip separate from the active pose. Use unlocked joints with matching
tracks and no physics bodies. Visibility and events are controlled separately.
The demo builds 24-frame clips and advances each gait by distance travelled.
Stationary actions use the agent clock so pausing and stepping also control
animation. The scene's active animation stays the same for all agents.

### ai.zone and ai.aggro

Create a zone with `g_scenegraph.module("ai.zone").new("Patrol")`. Use a
unique identifier per zone. Call `zone:add(agent)`, `zone:get(id)`,
`zone:remove(agent)` or `zone:destroy(id)` to manage members. Destroy also
resets running tasks. Removal clears references in other members' aggro and
selection lists. `zone:tick(dt)` advances members in insertion order.
`zone:each(callback)` stops on false and defers new members to the next pass.
Use one of these loops per update.

- `join(group, agent)`, `leave(group, agent)` and `leaveAll(agent)` manage
  membership. The earliest remaining member leads the group.
- `contains(group, agent)`, `leader(group)`, `center(group)` and
  `zone.groups[group]` give membership, leader, average world position and members.
- Store character attributes in `agent.board`. Use a scene node in `actor`
  or a vector in `position`, with speed in units per second and orientation in radians.
- Every agent owns an `ai.aggro` list. Use `agent.aggro:add(id, amount)`,
  `:highest()` (ID and value), `:entries()` (descending) and `:clear(id)`
  (omit ID for all). `:decay(mode, rate, minimum, id)` changes an entry or
  the defaults for new entries. Modes are `none`, `value` (units lost per
  second) and `ratio` (fraction lost per second). Each tick removes entries
  below the minimum or at zero.

### ai.condition, ai.filter and ai.movement

Pass predicates to `bt.condition` or `bt.guard`. Use `always`, `never`,
`all(tests)`, `any(tests)`, `negate(test)`, `hasEnemies(minimum)`,
`inGroup(id)` (omit ID for any group), `isLeader(id)` and `closeToGroup(id, radius)`.
`filter(source)` replaces `agent.selection` with the returned IDs and tests for a nonempty result.

Use `condition.property(key, expected, field)` to read a
[node property](lua/scene-script-node.md#property) on each visit. The field
defaults to `actor`. Omit the expected value to test for presence. A missing
node or property returns false. Property values are strings, so use a Lua
predicate for numeric comparisons.

```lua
local c = g_scenegraph.module("ai.condition")
local ready = bt.condition("ready", c.property("ready", true))
local visible = bt.condition("visible", c.property("visible", "yes", "target"))
local weak = bt.condition("low health", function(board)
    local hp = board.target and tonumber(board.target:property("hp"))
    return hp ~= nil and hp < 20
end)
```

For example, `Property{visible,yes,target}` is the equivalent guard expression
for the debugger. The property is a custom scene property. Use
`board.target:isVisible()` to check the node's visibility flag.

Filter sources include `zone`, `all` (current selection), `empty`, `highestAggro`,
`nearby(radius)` (excluding self), `members(group)` and `leader(group)`.
Reduce results with `first(source)`, `last(source)` and `random(count, source)`.
Combine lists of sources with `union`, `intersection`, `difference` or
`chain` (ordered append, with `empty` clearing prior results). Use
`complement(source)` for the rest of the zone.

Wrap a steering function in `movement.steer(fn)` for one movement step per
visit. Use `target(point, flee)`, `group(id, flee)`, `selection(flee, index, offset)`
or `wander(rotation)`. Set `flee` to true to move away. Selection defaults to
the first ID. `weighted(parts, weights)` blends available velocities.
Use top-level actors for world-space steering. Movement is straight-line
and does not perform pathfinding.

### ai.loader

Build trees, compound conditions and steering blends in Lua. Register a tree
with `loader.add(name, root)` to reuse it from Lua or insert it from the
debugger. `loader.load(name)` returns the definition and `loader.names()`
lists registered names.

```lua
local bt = g_scenegraph.module("ai.tree")
local loader = g_scenegraph.module("ai.loader")
local c = g_scenegraph.module("ai.condition")
local movement = g_scenegraph.module("ai.movement")
local filter = g_scenegraph.module("ai.filter")

local chase = bt.guard(c.filter(filter.highestAggro),
    movement.steer(movement.selection()), "has target")
loader.add("chase", chase)
local root = bt.selector {loader.load("chase"), bt.wait(0.5)}
```

Debug commands accept one factory name with optional comma-separated
parameters in braces. For example, `add 1 1 Subtree{chase}` appends the
registered branch. `loader.node("Idle{500}", "Property{ready,true}", "rest")`
creates the same node as `add 1 1 Idle{500} Property{ready,true} rest`.
`Idle` and `Cooldown` take milliseconds. Use `loader.condition("HasEnemies")`
to obtain a predicate.

Use `loader.register(kind, name, factory)` to add or replace a factory.
Factories receive a parameter array. A `node` factory also receives the
existing children when replacing a node. Return a definition for `node`,
a predicate for `condition`, a selection function for `filter` or a steering
function for `steering`. Filters act as guards and steering functions become
actions. Passing nil unregisters the name. Only register trusted, side-effect-free
constructors as remote users can instantiate any registered factory.

## Remote debugging

Native Scene Player opens a separate loopback TCP listener only with
`--ai-debug PORT`. The game network's `--bind` has no effect on this listener.
Anyone with access to the port can read scalar blackboard values and control
agents. Use a trusted host and keep secrets out of the board. To debug a
player on another machine, forward the port from your workstation.

```sh
ssh -N -L 7100:127.0.0.1:7100 user@game-host
```

Run `python3 contrib/network/ai_debug.py 7100` locally. Append a command for a
single request, for example `python3 contrib/network/ai_debug.py 7100 show 1`.
The client uses only the Python standard library.

| Command | Effect |
| --- | --- |
| `list` | List live agents, IDs, tick counts and root results. |
| `zones`, `zone NAME CONTROL [MS]` | List zones or pause, step, resume or reset a zone. |
| `show ID [PAGE]` | Show the last traversal, node numbers and scalar board entries. Pages start at 1. |
| `watch ID [PAGE]` | Refresh the view five times per second. Ctrl+C exits. |
| `break ID NODE` | Pause after a tick visits the selected node. One breakpoint per agent, marked with an asterisk. |
| `clear ID` | Remove the breakpoint. |
| `pause ID` | Freeze this agent. The scene, physics and other agents continue. |
| `step ID [MS]` | Allow one tick and remain paused. Optionally supply a duration of 1 to 60000 ms. |
| `resume ID` | Continue until paused or the breakpoint is hit again. |
| `reset ID` | Call the agent's reset operation. |
| `snapshot ID [ZONE] [@PAGE [REVISION]]` | Read the inspector view. ID 0 selects the first agent. Return the revision from the tree row to skip unchanged definitions. |
| `set ID KEY VALUE` | Change an exposed number, boolean or string. For example, `set 3 onDuty false`. |
| `add ID PARENT TYPE [GUARD [NAME]]` | Append a child, e.g. `add 1 3 Idle{500} True rest`. |
| `update ID NODE TYPE [GUARD [NAME]]` | Replace a node while retaining its children. Use `Keep` for the original type or guard and `-` to remove the guard. Omitting the guard uses the chosen definition's guard. |
| `delete ID NODE` | Remove a subtree below the root. |

Click a node to prepare an update in the command field. Press Enter to apply.
For example, `update 1 4 Keep False disabled` blocks movement, and
`update 1 4 Keep - moveTo` restores it. Tree edits restart traversal for the
selected agent and last for this script session.

Use either the number from `show` or the UUID from `snapshot` for `NODE` and
`PARENT`. The player uses UUIDs. Each occurrence of a shared definition has
its own identity. Tree edits keep surviving nodes' numbers, UUIDs and
breakpoints. Deleted numbers stay unused for the lifetime of the agent.
Calling `agent:setTree` from Lua creates a fresh set of identities.
Use the arrows above the tree to browse pages of 48 nodes.

The player processes at most one network command and one local request per scene update. Pauses and
breakpoints survive a client disconnect. The debugger accepts fixed commands
and exposes no Lua evaluator. Replies use Vengi's message transport with a
64 KiB frame limit. Displayed labels and string values are limited to 256 bytes.
