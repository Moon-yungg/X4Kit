
-- X4Kit test: the radar at another place and size. Appended to the game's own ui/core/lua/monitors.lua
do
	local places = { radar = { x = 600, y = 120, scale = 0.7 } }  -- in the radar's own units, its width is 740
	local original = initScale
	function initScale(anchor, scale, useUIScale, child, direction, width, extents, maxuiscale)
		local p = child and places[child]
		if not p then
			return original(anchor, scale, useUIScale, child, direction, width, extents, maxuiscale)
		end
		-- (the area the mouse finds moves along)
		local moved = { id = extents.id, x = extents.x + p.x, y = extents.y + p.y, width = extents.width, height = extents.height }
		original(anchor, scale * p.scale, useUIScale, child, direction, width, moved, maxuiscale)
		local e = getElement(child, anchor)
		setAttribute(e, "position.x", getAttribute(e, "position.x") + p.x)
		setAttribute(e, "position.y", getAttribute(e, "position.y") + p.y)
		DebugError("X4Kit UI-Test: " .. child .. " moved")
	end
end
