#pragma once
// The Lua a mod's own panels run on in the game: X4Kit writes it behind the table `design` (ui_panel.cpp). How it draws and
// what the running game showed: docs/formats/ui.md, "Free layout". scripts/re/ui/run_panels.py runs it outside the game.

namespace x4 {

inline constexpr const char* kPanelRuntime = R"~(
local ffi = require("ffi")
local C = ffi.C
ffi.cdef[[
	typedef uint64_t UniverseID;
	const char* GetComponentName(UniverseID componentid);
	UniverseID GetContextByClass(UniverseID componentid, const char* classname, bool includeself);
	double GetCurrentGameTime(void);
	UniverseID GetPlayerID(void);
	const char* GetPlayerName(void);
	UniverseID GetPlayerOccupiedShipID(void);
	bool IsMiniWidgetSystemUsed(void);
	bool IsPlayerValid(void);
]]

local interval, look = 0.5, 0.1  -- seconds between two drawings, and between two looks at which scene is on

local function text(t)
	if type(t) == "table" then
		return ReadText(t[1], t[2])
	end
	return t or ""
end

local function ship()
	local id = C.GetPlayerOccupiedShipID()
	return (id ~= 0) and ConvertStringTo64Bit(tostring(id)) or nil
end
local function target()
	local id = GetPlayerTarget()
	return id and ConvertIDTo64Bit(id) or nil
end
local function data(id, key)
	return id and (GetComponentData(id, key)) or nil
end

-- nil: there is none now, and what shows it is hidden
local values = {
	money = function () return ConvertMoneyString(GetPlayerMoney(), false, true, 0, true) .. " " .. ReadText(1001, 101) end,
	name = function () return ffi.string(C.GetPlayerName()) end,
	sector = function ()
		local sector = C.GetContextByClass(C.GetPlayerID(), "sector", false)
		return (sector ~= 0) and ffi.string(C.GetComponentName(sector)) or nil
	end,
	relation = function (item) return string.format("%+d", GetUIRelation(item.faction)) end,
	time = function () return ConvertTimeString(C.GetCurrentGameTime(), "%h:%M:%S") end,
	ship = function () return data(ship(), "name") end,
	hull = function () return tonumber(data(ship(), "hullpercent")) end,
	shield = function () return tonumber(data(ship(), "shieldpercent")) end,
	speed = function ()
		if not (GetPlayerSpeed and ship()) then
			return nil
		end
		local _, _, speed = GetPlayerSpeed()
		return speed and string.format("%d %s", speed, ReadText(1001, 113)) or nil
	end,
	target = function () return data(target(), "name") end,
	target_hull = function () return tonumber(data(target(), "hullpercent")) end,
	target_shield = function () return tonumber(data(target(), "shieldpercent")) end,
}
local function valueOf(name, item)
	local ok, value = pcall(values[name], item)
	if ok then
		return value
	end
end

-- The game shows its small widget scene while no menu is open, else the full one: an element stands in each it needs
local scenes = { full = "widgetsystem", small = "miniwidgetsystem" }

local function connect()
	local env = getfenv(GetWidgetSystemSize)  -- the widget script's functions
	for _, name in ipairs({ "getElement", "clone", "getAttribute", "setAttribute", "goToSlide", "SetDiffuseColor", "SetIcon", "getScreenInfo" }) do
		assert(type(env[name]) == "function", "not reachable: " .. name)
	end
	return env, assert(env.getElement("Scene.Layer.ui_anchor"), "no ui_anchor")
end

local function part(env, scene, root, item, panel, index, step)
	local picture = item.type == "picture"
	local master = assert(env.getElement(picture and "backgroundTexture" or "table_cell", root), "no element for " .. item.type)
	local e = assert(env.clone(master, "x4kit_" .. design.mod .. "_" .. design.version .. "_" .. scene .. index), "no clone")
	-- behind the game's own menus; a smaller z is nearer, so later items cover earlier ones
	local made = { root = e, scene = scene, panel = panel, item = item, now = {}, z = env.getAttribute(env.getElement("table_cell", root), "position.z") + 5 * env.config.frame.layerOffset - index * step }
	if item.type == "text" then
		made.text = assert(env.getElement("Text", e), "no text")
		made.slide = "text"
	elseif picture then
		made.texture = assert(env.getElement("backgroundTexture.Material642.backgroundtexture", e), "no texture")
		made.material = assert(env.getElement("parent", made.texture), "no material")
		made.slide = "active"
	else
		made.box = assert(env.getElement("middle", e), "no box")
		made.material = assert(env.getElement("middle.material", e), "no material")
		made.slide = "background"
	end
	return made
end

local function build(env, anchor)
	local made, index, count = {}, 0, 0
	for _, panel in ipairs(design.panels) do
		count = count + #panel.items
	end
	local step = math.min(0.01, 0.9 / math.max(1, count))
	for p, panel in ipairs(design.panels) do
		for _, item in ipairs(panel.items) do
			index = index + 1
			if panel.flight or panel.foot then
				made[#made + 1] = part(env, "small", assert(env.getElement(scenes.small, anchor), "no small scene"), item, p, index, step)
			end
			if panel.menus then
				made[#made + 1] = part(env, "full", assert(env.getElement(scenes.full, anchor), "no full scene"), item, p, index, step)
			end
		end
	end
	return made
end

local function set(env, made, element, key, value)
	local name = tostring(element) .. key
	if made.now[name] ~= value then
		env.setAttribute(element, key, value)
		made.now[name] = value
	end
end

local function draw(env, made, shown)
	local width, height = env.getScreenInfo()
	local s = height / 1080  -- (one factor for both: a circle stays round on a wide screen)
	local read = {}
	for _, m in ipairs(made) do
		if shown(m) then
			local item, side, c = m.item, design.panels[m.panel].side, m.item.colour
			local left = item.x * s
			if side == "centre" then
				left = width / 2 + (item.x - 960) * s
			elseif side == "right" then
				left = width - (1920 - item.x) * s
			end
			local w, h = item.w * s, item.h * s
			local needs, value, there = item.value or item.needs, nil, true
			if needs then
				local key = needs .. (item.faction or "")
				if read[key] == nil then
					read[key] = valueOf(needs, item) or false
				end
				value, there = read[key], read[key] ~= false
			end
			set(env, m, m.root, "position.z", m.z)
			if m.text then
				local at = (item.align == "right") and 2 or (item.align == "centre") and 1 or 0
				local words = text(item.text)
				if value then
					words = words .. ((words ~= "") and " " or "") .. ((type(value) == "number") and string.format("%d%%", value) or tostring(value))
				end
				set(env, m, m.root, "position.x", math.floor(left + at * w / 2 - width / 2))
				set(env, m, m.root, "position.y", math.floor(height / 2 - item.y * s))
				set(env, m, m.text, "position.x", 0)
				set(env, m, m.text, "position.y", 0)
				set(env, m, m.text, "horzalign", at)
				set(env, m, m.text, "wordwrap", false)
				set(env, m, m.text, "font", "Zekton")
				set(env, m, m.text, "size", item.size * s)
				set(env, m, m.text, "boxwidth", w / env.config.nativePresentationWidth)
				set(env, m, m.text, "textcolor.r", c[1])
				set(env, m, m.text, "textcolor.g", c[2])
				set(env, m, m.text, "textcolor.b", c[3])
				set(env, m, m.text, "opacity", there and item.opacity or 0)
				set(env, m, m.text, "textstring", there and words or "")
			else
				local part = w
				if item.type == "bar" then
					part = math.max(0, math.min(100, tonumber(value) or 0)) * w / 100
				end
				-- a bar grows from its left end, along its turn
				local turn, off = math.rad(item.angle), (part - w) / 2
				set(env, m, m.root, "position.x", left + w / 2 + off * math.cos(turn) - width / 2)
				set(env, m, m.root, "position.y", height / 2 - (item.y * s + h / 2) + off * math.sin(turn))
				set(env, m, m.root, "rotation.z", turn)
				if m.texture then
					if m.now.picture ~= w .. "x" .. h then
						env.SetIcon(m.texture, item.icon, c[1], c[2], c[3], false, w, h)
						m.now.picture = w .. "x" .. h
					end
				else
					set(env, m, m.box, "position.x", 0)
					set(env, m, m.box, "position.y", 0)
					set(env, m, m.box, "scale.x", math.max(1, part) / 100)
					set(env, m, m.box, "scale.y", h / 100)
					if not m.now.colour then
						env.SetDiffuseColor(m.material, c[1], c[2], c[3])
						m.now.colour = true
					end
				end
				set(env, m, m.material, "opacity", (there and part > 0) and item.opacity or 0)
			end
		end
	end
end

local place, since, changes = nil, 0, 0
local nextDraw = 0
-- The game drops a slide change of an element whose scene is off, and of a clone made in the same frame: so only the scene
-- that is on, a moment after it came on, and again a little later
local delays = { 0.15, 0.6, 2 }

local function update(now)
	if not C.IsPlayerValid() then
		place = nil
		return
	end
	local env, anchor = connect()
	-- kept in the game's own environment: a reload of the interface finds the elements again instead of making more
	local key = "__x4kit_panels_" .. design.mod
	local kept = env[key]
	if (not kept) or (kept.version ~= design.version) or (kept.anchor ~= anchor) then
		if kept and kept.anchor == anchor then
			for _, m in ipairs(kept.made) do
				pcall(env.goToSlide, m.root, "inactive")
			end
		end
		kept = { version = design.version, anchor = anchor, made = build(env, anchor) }
		env[key] = kept
		place = nil
	end
	local frame = GetActiveFrame()
	local small = C.IsMiniWidgetSystemUsed()
	local open = (not small) and (frame ~= nil) and (frame ~= 0)
	local flying = ship() ~= nil
	local scene = open and "full" or "small"
	local function shown(m)
		local panel = design.panels[m.panel]
		if m.scene ~= scene then
			return false
		elseif open then
			return panel.menus
		end
		return (flying and panel.flight) or ((not flying) and panel.foot)
	end
	local current = scene .. tostring(small) .. tostring(flying) .. tostring((frame ~= nil) and (frame ~= 0))  -- (a window came or went: the scene may have, too)
	if current ~= place then
		place, since, changes, nextDraw = current, now, 0, 0
		if (not open) and (not small) then
			-- no window at all: the scene is off, unless one of ours switches it on
			for _, m in ipairs(kept.made) do
				if shown(m) then
					env.goToSlide(env.getElement("Scene"), "miniwidgets")
					break
				end
			end
		end
	end
	if now >= nextDraw or nextDraw - now > interval then
		nextDraw = now + interval
		draw(env, kept.made, shown)
	end
	if delays[changes + 1] and now - since >= delays[changes + 1] then
		changes = changes + 1
		for _, m in ipairs(kept.made) do
			if m.scene == scene then
				env.goToSlide(m.root, shown(m) and m.slide or "inactive")
			end
		end
	end
end

local nextLook, stopped = 0, false
SetScript("onUpdate", function ()
	local now = getElapsedTime()
	if stopped or (now < nextLook and nextLook - now <= look) then
		return
	end
	if now < since then  -- (a loaded game starts its clock anew)
		place = nil
	end
	nextLook = now + look
	local ok, message = pcall(update, now)
	if not ok then
		stopped = true
		DebugError("X4Kit: the panels of " .. design.mod .. " stopped: " .. tostring(message))
	end
end)
)~";

// Behind the game's ui/core/lua/monitors.lua and the table `x4kitPlaces`: `initScale` is what puts the monitors in place
inline constexpr const char* kHudRuntime = R"~(	local original = initScale
	function initScale(anchor, scale, useUIScale, child, direction, width, extents, maxuiscale)
		original(anchor, scale, useUIScale, child, direction, width, extents, maxuiscale)
		local p = child and x4kitPlaces[child]
		if not p then
			return
		end
		local e = getElement(child, anchor)
		local x, y = getAttribute(e, "position.x"), getAttribute(e, "position.y")
		-- the middle of what one sees stays where it was before it is moved
		local newx = (x + extents.x + p.x) / p.scale - extents.x
		local newy = (y + extents.y + p.y) / p.scale - extents.y
		local applied = getAttribute(anchor, "scale.x") * p.scale
		for _, axis in ipairs({ "x", "y", "z" }) do
			setAttribute(anchor, "scale." .. axis, applied)
		end
		setAttribute(e, "position.x", newx)
		setAttribute(e, "position.y", newy)
		if extents.id then  -- where the mouse finds it
			local area = { x = applied * (newx + extents.x), y = applied * (newy + extents.y), width = applied * extents.width, height = applied * extents.height }
			private.monitorExtents[extents.id] = area
			C.SetMonitorExtents(extents.id, area.x, area.y, area.width, area.height)
		end
	end
end
)~";

}  // namespace x4
