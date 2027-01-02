-- Each model pivots at its upper face. Its child starts one link length below it.
function description()
	return "Create an articulated voxel rope. Move Rope Target in scene mode to pose it."
end

function arguments()
	return {
		{ name="segments", type="int", default="12", min="2", max="64", desc="Number of links" },
		{ name="length", type="int", default="3", min="1", max="24", desc="Voxels per link" },
		{ name="width", type="int", default="2", min="1", max="12", desc="Rope width in voxels" },
		{ name="bend", type="float", default="35", min="1", max="120", desc="Maximum joint bend in degrees" },
		{ name="frames", type="int", default="0", min="0", max="500", desc="Optional swing duration (0 for a static pose)" }
	}
end

function main(node, region, color, segments, length, width, bend, frames)
	local rope = g_scenegraph.new("Rope", "Group", true, 0)
	local center = region:center()
	rope:keyFrame(0):setLocalTranslation(center.x, region:maxs().y + 1, center.z)
	local bounds = g_region.new(0, 0, 0, width - 1, length - 1, width - 1)
	local limit = math.rad(bend)
	local step = math.min(limit * 0.5, math.rad(65) / (segments - 1))
	local parent = rope
	local x, y = 0, 0
	for i = 1, segments do
		local link = g_scenegraph.new("Rope Link " .. i, bounds, true, parent:id())
		link:setPalette(node:palette())
		link:setPivot(0.5, 1, 0.5, false)
		local volume = link:volume()
		for a = 0, width - 1 do
			for b = 0, length - 1 do
				for c = 0, width - 1 do
					volume:setVoxel(a, b, c, color)
				end
			end
		end
		local key = link:keyFrame(0)
		key:setLocalTranslation(0, i == 1 and 0 or -length, 0)
		key:setLocalOrientation(g_quat.rotateZ(i == 1 and 0 or step))
		link:setIKConstraint({anchor=i == 1, rollMin=0, rollMax=0, swingLimits={{radius=limit}}})
		local angle = (i - 1) * step
		x = x + length * math.sin(angle)
		y = y - length * math.cos(angle)
		parent = link
	end
	local tip = g_scenegraph.new("Rope Tip", "Point", true, parent:id())
	tip:keyFrame(0):setLocalTranslation(0, -length, 0)
	local target = g_scenegraph.new("Rope Target", "Point", true, rope:id())
	target:keyFrame(0):setLocalTranslation(x, y, 0)
	if frames >= 2 then
		target:addKeyFrame(math.floor(frames / 2)):setLocalTranslation(x * 0.7, y, x * 0.5)
		target:addKeyFrame(frames):setLocalTranslation(x, y, 0)
	end
	tip:setIKConstraint({effector=target:id()})
	g_scenegraph.updateTransforms()
end
