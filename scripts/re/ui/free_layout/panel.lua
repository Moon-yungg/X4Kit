-- X4Kit test: a freely designed panel in flight, drawn from clones of the game's own scene elements (no game file is
-- replaced). `items` is what a designer would write: pixels of a 1920x1080 screen, from the upper left corner.
local ffi = require("ffi")
local C = ffi.C
ffi.cdef[[
	typedef uint64_t UniverseID;
	const char* GetComponentName(UniverseID componentid);
	UniverseID GetContextByClass(UniverseID componentid, const char* classname, bool includeself);
	UniverseID GetPlayerID(void);
	UniverseID GetPlayerOccupiedShipID(void);
	bool IsMiniWidgetSystemUsed(void);
	bool IsPlayerValid(void);
]]

local version = "3"
local interval, look = 0.5, 0.1  -- seconds between two drawings, and between two looks at which scene is on
local drawings = 0
-- the scene that is on: "A" the small one, "B" the full one, "C" none, the small one switched on by us
local mode, since, shows = nil, 0, 0
local flying = false  -- the panel belongs to the flight: not over menus and the map, not on foot

local function ship()
	local id = C.GetPlayerOccupiedShipID()
	return (id ~= 0) and ConvertStringTo64Bit(tostring(id)) or nil
end

local function percent(key)
	local id = ship()
	return id and tonumber((GetComponentData(id, key))) or 0
end

local function sector()
	local id = C.GetContextByClass(C.GetPlayerID(), "sector", false)
	return (id ~= 0) and ffi.string(C.GetComponentName(id)) or "-"
end

local function state()
	return string.format("Test %s  |  Weg %s  |  Schutz %s  |  %d", version, mode, GetUISafeModeOption() and "an" or "aus", drawings)
end

local items = {
	{ x = 60, y = 300, w = 420, h = 270, colour = { 8, 24, 40, 80 } },
	{ x = 60, y = 300, w = 420, h = 4, colour = { 90, 200, 255, 100 } },
	{ x = 80, y = 314, w = 380, size = 24, text = "X4KIT TESTFENSTER", colour = { 210, 240, 255, 100 } },
	{ x = 80, y = 358, w = 380, size = 18, text = function () return "Sektor: " .. sector() end, colour = { 255, 255, 255, 100 } },
	{ x = 80, y = 388, w = 380, size = 18, text = function () return "Geld: " .. ConvertMoneyString(GetPlayerMoney(), false, true, 0, true) .. " Cr" end, colour = { 255, 205, 90, 100 } },
	{ x = 80, y = 424, w = 90, size = 16, text = "Hülle", colour = { 160, 190, 210, 100 } },
	{ x = 180, y = 428, w = 270, h = 14, colour = { 40, 60, 80, 100 } },
	{ x = 180, y = 428, w = 270, h = 14, colour = { 120, 255, 170, 100 }, value = function () return percent("hullpercent") end },
	{ x = 80, y = 450, w = 90, size = 16, text = "Schild", colour = { 160, 190, 210, 100 } },
	{ x = 180, y = 454, w = 270, h = 14, colour = { 40, 60, 80, 100 } },
	{ x = 180, y = 454, w = 270, h = 14, colour = { 90, 200, 255, 100 }, value = function () return percent("shieldpercent") end },
	{ x = 90, y = 500, w = 60, h = 8, angle = 30, colour = { 255, 150, 40, 100 } },  -- (which way a turn goes)
	{ x = 160, y = 492, w = 300, size = 14, text = "Gedreht um 30 Grad", colour = { 255, 150, 40, 100 } },
	{ x = 80, y = 536, w = 380, size = 14, text = state, colour = { 160, 190, 210, 100 } },
}

-- In flight the game shows only its small widget scene, with a menu open the full one, so the panel stands in both
local places = { "widgetsystem", "miniwidgetsystem" }

local function connect()
	local env = getfenv(GetWidgetSystemSize)  -- the widget script's functions
	for _, name in ipairs({ "getElement", "clone", "getAttribute", "setAttribute", "goToSlide", "SetDiffuseColor", "getScreenInfo" }) do
		assert(type(env[name]) == "function", "not reachable: " .. name)
	end
	local anchor = assert(env.getElement("Scene.Layer.ui_anchor"), "no ui_anchor")
	return env, anchor
end

local function build(env, anchor)
	local layer = env.config.frame.layerOffset
	local made = {}
	for _, place in ipairs(places) do
		local root = assert(env.getElement(place, anchor), "no " .. place)
		local master = assert(env.getElement("table_cell", root), "no table_cell in " .. place)
		for i, item in ipairs(items) do
			local e = assert(env.clone(master, "x4kit_uitest" .. version .. "_" .. place .. i), "no clone")
			made[#made + 1] = {
				root = e, place = place, index = i, now = {},  -- (the index: a reload brings new `items`, the clones stay)
				text = item.text and assert(env.getElement("Text", e), "no Text"),
				box = item.h and assert(env.getElement("middle", e), "no middle"),
				material = item.h and assert(env.getElement("middle.material", e), "no material"),
				-- behind the game's menus; a smaller z is nearer, so later items cover earlier ones
				z = env.getAttribute(e, "position.z") + 5 * layer - i * 0.01,
			}
		end
	end
	return made
end

local function set(env, part, element, key, value)
	local name = tostring(element) .. key
	if part.now[name] ~= value then
		env.setAttribute(element, key, value)
		part.now[name] = value
	end
end

local function draw(env, made)
	local width, height = env.getScreenInfo()
	local s = height / 1080  -- (one factor for both: a circle stays round on a wide screen)
	local values = {}
	for i, item in ipairs(items) do
		values[i] = type(item.text) == "function" and item.text() or item.text or (item.value and math.max(0, math.min(100, item.value())) or 100)
	end
	for _, part in ipairs(made) do
		local item, value, c = items[part.index], values[part.index], items[part.index].colour
		local w = item.w * s
		set(env, part, part.root, "position.z", part.z)
		if part.text then
			set(env, part, part.root, "position.x", math.floor(item.x * s - width / 2))
			set(env, part, part.root, "position.y", math.floor(height / 2 - item.y * s))
			set(env, part, part.text, "position.x", 0)
			set(env, part, part.text, "position.y", 0)
			set(env, part, part.text, "horzalign", 0)
			set(env, part, part.text, "wordwrap", false)
			set(env, part, part.text, "font", "Zekton")
			set(env, part, part.text, "size", item.size * s)
			set(env, part, part.text, "boxwidth", w / env.config.nativePresentationWidth)
			set(env, part, part.text, "textcolor.r", c[1])
			set(env, part, part.text, "textcolor.g", c[2])
			set(env, part, part.text, "textcolor.b", c[3])
			set(env, part, part.text, "opacity", c[4])
			set(env, part, part.text, "textstring", value)
		else
			local shown = math.max(1, w * value / 100)
			set(env, part, part.root, "position.x", item.x * s + shown / 2 - width / 2)
			set(env, part, part.root, "position.y", height / 2 - (item.y + item.h / 2) * s)
			set(env, part, part.root, "rotation.z", math.rad(item.angle or 0))
			set(env, part, part.box, "position.x", 0)
			set(env, part, part.box, "position.y", 0)
			set(env, part, part.box, "scale.x", shown / 100)
			set(env, part, part.box, "scale.y", item.h * s / 100)
			if not part.now.colour then
				env.SetDiffuseColor(part.material, c[1], c[2], c[3])
				part.now.colour = true
			end
			set(env, part, part.material, "opacity", c[4])
		end
	end
	drawings = drawings + 1
end

-- The game drops a slide change of an element whose scene is off ("queued for the inactive element ... will be skipped"),
-- and of a clone made in the same frame. So only the scene that is on, a moment after it came on, and again a little later
local delays = { 0.15, 0.6, 2 }
local function show(env, made, now)
	if (not delays[shows + 1]) or (now - since < delays[shows + 1]) then
		return
	end
	shows = shows + 1
	local place = places[mode == "B" and 1 or 2]
	local visible = flying and mode ~= "B"
	for _, part in ipairs(made) do
		if part.place == place then
			env.goToSlide(part.root, not visible and "inactive" or part.text and "text" or "background")
		end
	end
end

local reports = 0
local function report(text)  -- (the game keeps these in uidata.xml, also without a log file)
	reports = reports + 1
	if reports <= 20 then
		DebugError("X4Kit UI-Test: " .. text)
	end
end

local nextDraw = 0
local function update(now)
	if not C.IsPlayerValid() then
		mode = nil
		return
	end
	local env, anchor = connect()
	-- kept in the game's own environment: a reload of the interface finds the clones again instead of making more
	local kept = env.__x4kit_uitest
	if (not kept) or (kept.version ~= version) or (kept.anchor ~= anchor) then
		kept = { version = version, anchor = anchor, made = build(env, anchor) }
		env.__x4kit_uitest = kept
		mode = nil
		report("panel built, " .. #kept.made .. " elements, protected mode " .. tostring(GetUISafeModeOption()))
	end
	local frame = GetActiveFrame()
	local open = (frame ~= nil) and (frame ~= 0)
	local current = C.IsMiniWidgetSystemUsed() and "A" or (open and "B" or "C")
	local flies = ship() ~= nil
	if current ~= mode or flies ~= flying then
		mode, flying, since, shows = current, flies, now, 0
		report("scene " .. current .. ", frame " .. tostring(frame) .. ", flying " .. tostring(flies))
		if mode == "C" then
			env.goToSlide(env.getElement("Scene"), "miniwidgets")
		end
	end
	if now >= nextDraw or nextDraw - now > interval then
		nextDraw = now + interval
		draw(env, kept.made)
	end
	show(env, kept.made, now)
end

local nextLook, stopped = 0, false
local function onUpdate()
	local now = getElapsedTime()
	if stopped or (now < nextLook and nextLook - now <= look) then
		return
	end
	if now < since then  -- (a loaded game starts its clock anew)
		mode = nil
	end
	nextLook = now + look
	local ok, message = pcall(update, now)
	if not ok then
		stopped = true
		report("panel stopped: " .. tostring(message))
	end
end

SetScript("onUpdate", onUpdate)
DebugError("X4Kit UI-Test: panel script loaded, version " .. version)
