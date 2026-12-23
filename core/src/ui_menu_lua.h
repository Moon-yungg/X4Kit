#pragma once
// The Lua a mod's own menus run on in the game: X4Kit writes it behind the table `menus` (ui_menu.cpp). Only functions
// of the game's own interface are used, so Protected UI Mode lets it run (docs/formats/ui.md, "Own menus").
// scripts/re/ui runs it against the game's helper.lua outside the game.

namespace x4 {

inline constexpr const char* kMenuRuntime = R"~(
local ffi = require("ffi")
local C = ffi.C
ffi.cdef[[
	typedef uint64_t UniverseID;
	const char* GetComponentName(UniverseID componentid);
	UniverseID GetContextByClass(UniverseID componentid, const char* classname, bool includeself);
	UniverseID GetPlayerID(void);
	const char* GetPlayerName(void);
]]

-- the bar at the top of the screen has room for one entry more than the game fills: every mod made with X4Kit shares it
local maxTopLevelMenus = 12

local function text(t)
	if type(t) == "table" then
		return ReadText(t[1], t[2])
	end
	return t or ""
end

local function money(amount)
	return ConvertMoneyString(amount, false, true, 0, true) .. " " .. ReadText(1001, 101)
end

local function stored(key)
	return GetNPCBlackboard(ConvertStringTo64Bit(tostring(C.GetPlayerID())), key)
end

local values = {
	money = function () return money(GetPlayerMoney()) end,
	name = function () return ffi.string(C.GetPlayerName()) end,
	sector = function ()
		local sector = C.GetContextByClass(C.GetPlayerID(), "sector", false)
		return (sector ~= 0) and ffi.string(C.GetComponentName(sector)) or "-"
	end,
	relation = function (row) return string.format("%+d", GetUIRelation(row.faction)) end,
}

local function leave(menu, dueToClose)
	Helper.closeMenu(menu, dueToClose)
	menu.cleanup()
end

local function go(menu, name, param)
	Helper.closeMenuAndOpenNewMenu(menu, name, param)
	menu.cleanup()
end

local function click(menu, row)
	if row.action == "close" then
		leave(menu, "close")
	elseif row.action == "open" then
		go(menu, row.menu, row.param)
	else
		-- the mission script md/x4kit_menus.xml waits for this
		AddUITriggeredEvent(menu.name, row.id)
	end
end

local function usable(row)
	if row.once and (stored(row.once) ~= nil) then
		return false
	end
	return (not row.cost) or (GetPlayerMoney() >= row.cost)
end

local function addRow(menu, ftable, row, width)
	if row.type == "heading" then
		local r = ftable:addRow(false, { bgColor = Color["row_title_background"] })
		r[1]:setColSpan(2):createText(text(row.text), Helper.headerRowCenteredProperties)
	elseif row.type == "text" then
		local r = ftable:addRow(false, {})
		r[1]:setColSpan(2):createText(text(row.text), { wordwrap = true, color = row.color and Color[row.color] or nil })
	elseif row.type == "space" then
		ftable:addEmptyRow(row.size)
	elseif row.type == "picture" then
		local size = math.min(Helper.scaleY(row.size), width)
		local r = ftable:addRow(false, {})
		r[1]:setColSpan(2):createIcon(row.icon, { width = size, height = size, x = (width - size) / 2, scaling = false })
	elseif row.type == "value" then
		local r = ftable:addRow(false, {})
		r[1]:createText(text(row.text))
		r[2]:createText(function () return values[row.value](row) end, { halign = "right" })
	elseif row.type == "button" then
		local r = ftable:addRow(true, {})
		local active = true
		if row.once or row.cost then
			active = function () return usable(row) end
		end
		local button = r[1]:setColSpan(2):createButton({ active = active })
		button:setText(text(row.text), { halign = "center" })
		if row.icon then
			button:setIcon(row.icon, { width = Helper.standardButtonHeight, height = Helper.standardButtonHeight })
		end
		if row.cost then
			button:setText2(money(row.cost), { halign = "right" })
		end
		r[1].handlers.onClick = function () return click(menu, row) end
	end
end

local function show(menu)
	local def = menu.x4kit
	local full = Helper.viewWidth - 2 * Helper.frameBorder
	local width = math.min(Helper.scaleX(def.width), full)

	menu.frame = Helper.createFrameHandle(menu, { width = Helper.viewWidth, height = Helper.viewHeight, layer = 4, standardButtons = { back = true, close = true } })
	menu.frame:setBackground("solid", { color = Color["frame_background_semitransparent"] })

	local y = Helper.frameBorder
	if def.bar and Helper.x4kitMenus.shown then
		y = (Helper.createTopLevelTab(menu, "x4kit_menus", menu.frame, text(def.title), nil, true) or 0) + Helper.borderSize
	end

	local ftable = menu.frame:addTable(2, { tabOrder = 1, width = width, x = (Helper.viewWidth - width) / 2, y = y, maxVisibleHeight = Helper.viewHeight - y - Helper.frameBorder, defaultInteractiveObject = true })
	ftable:setColWidthPercent(2, 40)
	local title = ftable:addRow(false, { fixed = true, bgColor = Color["row_title_background"] })
	title[1]:setColSpan(2):createText(text(def.title), Helper.titleTextProperties)
	for _, row in ipairs(def.rows) do
		addRow(menu, ftable, row, width)
	end
	menu.frame:display()
end

local function register(def)
	local menu = { name = def.name, x4kit = def, updateInterval = 0.5 }
	function menu.cleanup()
		menu.frame = nil
	end
	function menu.onShowMenu()
		show(menu)
	end
	function menu.viewCreated()
	end
	function menu.onUpdate()
		if menu.frame then
			menu.frame:update()
		end
	end
	function menu.onCloseElement(dueToClose)
		leave(menu, dueToClose)
	end
	Menus = Menus or {}
	table.insert(Menus, menu)
	if Helper then
		Helper.registerMenu(menu)
	end
end

-- the one entry in the bar: a single menu opens at once, several are listed on a page of their own
local function addToBar(def)
	local shared = Helper.x4kitMenus
	if not shared then
		shared = { list = {}, shown = false }
		Helper.x4kitMenus = shared
		if #Helper.topLevelMenus < maxTopLevelMenus then
			shared.entry = { id = "x4kit_menus", name = "", icon = "", shortcut = "", menu = "", helpOverlayID = "toplevel_x4kit_menus", helpOverlayText = "", param = { 0, 0 } }
			table.insert(Helper.topLevelMenus, shared.entry)
			shared.shown = true
		else
			DebugError("X4Kit: the bar at the top of the screen has no room for '" .. def.name .. "'.")
		end
		register({ name = "X4KitMenuList", title = { 1001, 2697 }, width = 600, bar = true, rows = shared.list })
	end
	table.insert(shared.list, { type = "button", id = def.name, text = def.title, icon = def.icon, action = "open", menu = def.name, param = { 0, 0 } })
	if shared.entry then
		local only = #shared.list == 1
		shared.entry.name = only and text(def.title) or ReadText(1001, 2697)
		shared.entry.icon = only and (def.icon or "mapst_plotmanagement") or "mapst_plotmanagement"
		shared.entry.menu = only and def.name or "X4KitMenuList"
	end
end

for _, def in ipairs(menus) do
	register(def)
	if def.bar then
		addToBar(def)
	end
end
)~";

}  // namespace x4
